#pragma once
#include "radeon_owned_scratch.h"

namespace anathema_radeon {

constexpr unsigned kPrivateVmLevels = 4;
constexpr unsigned kPrivateVmEntries = 512;
static_assert(kPrivateVmEntries * sizeof(uint64_t) == kScratchPageBytes);

struct PrivateVmImage {
    // CPU staging only; do not put 16 KiB on a kernel stack.
    uint64_t page[kPrivateVmLevels][kPrivateVmEntries];
    uint64_t encoded_root;
    unsigned leaf_index;
};

// CPU backing only. A correct copy says nothing about GPU visibility.
inline bool vm_page_matches(const PrivateVmImage &image, unsigned level, const void *storage, uint64_t bytes) {
    if (!storage || bytes != kScratchPageBytes || level >= kPrivateVmLevels) return false;
    const auto *actual = static_cast<const unsigned char *>(storage);
    const auto *expected = reinterpret_cast<const unsigned char *>(image.page[level]);
    for (unsigned i = 0; i < kScratchPageBytes; ++i)
        if (actual[i] != expected[i]) return false;
    return true;
}

inline void clear_private_vm_image(PrivateVmImage &out) {
    out.encoded_root = 0;
    out.leaf_index = 0;
    for (auto &page : out.page)
        for (auto &entry : page) entry = 0;
}

enum class PrivateVmMode { Unknown, Gc11FourLevelNoTranslateFurther };

constexpr unsigned vm_index(uint64_t gpu_va, unsigned level_from_root) {
    return level_from_root < kPrivateVmLevels
        ? static_cast<unsigned>((gpu_va >> (39 - 9 * level_from_root)) & 511u) : 0;
}

// Initial CPU image for one reserved page in a private context. The four
// addresses must be distinct device DMA pages obtained by the kernel adapter.
// This function neither performs DMA nor installs/changes a VM context.
// Only a backend that has verified the GC11 mode may select it. The scratch
// leaf starts invalid and is installed separately through the fenced leaf path.
inline bool stage_private_vm(PrivateVmMode mode, uint64_t gpu_va,
                             const uint64_t (&table_dma)[kPrivateVmLevels],
                             uint64_t scratch_dma, PrivateVmImage &out) {
    clear_private_vm_image(out);

    OwnedScratchPlan plan;
    if (mode != PrivateVmMode::Gc11FourLevelNoTranslateFurther ||
        !plan_owned_scratch(gpu_va, kScratchPageBytes, gpu_va, scratch_dma,
                            kScratchPageBytes, plan))
        return false;
    for (unsigned level = 0; level < kPrivateVmLevels; ++level) {
        const auto address = table_dma[level];
        if (!address || address > kGc11AddressLimit - kScratchPageBytes ||
            (address & (kScratchPageBytes - 1)) || address == plan.dma_page)
            return false;
        for (unsigned prev = 0; prev < level; ++prev)
            if (table_dma[prev] == address) return false;
    }

    // GC11 SYSTEM | VALID directory entries, no PRT or direct-to-leaf bit.
    // No snoop flag: the future backend must explicitly synchronize writes.
    // Derived from the system-memory PDE case in amdgpu_ttm_tt_pde_flags
    // and gmc_v11_0_get_vm_pde with translate_further disabled.
    constexpr uint64_t system_directory = 3;
    for (unsigned level = 0; level + 1 < kPrivateVmLevels; ++level)
        out.page[level][vm_index(gpu_va, level)] = table_dma[level + 1] | system_directory;
    out.leaf_index = vm_index(gpu_va, 3);
    out.encoded_root = table_dma[0] | system_directory;
    return true;
}

} // namespace anathema_radeon
