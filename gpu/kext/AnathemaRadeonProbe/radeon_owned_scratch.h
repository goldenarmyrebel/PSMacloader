#pragma once
#include "radeon_owned_queue_words.h"

namespace anathema_radeon {

constexpr uint64_t kScratchPageBytes = 4096;
constexpr uint64_t kGc11AddressLimit = 1ull << 48;

// Both ranges are supplied by the kernel adapter, from its private aperture
// reservation and the device-visible DMA mapping of its own pinned page.
// CPU virtual or raw host physical addresses are not inputs to this contract.
struct OwnedScratchPlan {
    OwnedQueueWindow window{};
    uint64_t pte_slot{};
    uint64_t dma_page{};
};

constexpr bool scratch_page_aligned(uint64_t value) {
    return !(value & (kScratchPageBytes - 1));
}

inline bool plan_owned_scratch(uint64_t private_base, uint64_t private_bytes,
                               uint64_t gpu_page, uint64_t mapped_dma_page,
                               uint64_t dma_bytes, OwnedScratchPlan &plan) {
    plan = {};
    if (!private_base || !scratch_page_aligned(private_base) || private_base >= kGc11AddressLimit ||
        !private_bytes || !scratch_page_aligned(private_bytes) ||
        private_bytes > kGc11AddressLimit - private_base ||
        !scratch_page_aligned(gpu_page) || gpu_page < private_base ||
        gpu_page - private_base > private_bytes - kScratchPageBytes ||
        !mapped_dma_page || !scratch_page_aligned(mapped_dma_page) ||
        mapped_dma_page > kGc11AddressLimit - kScratchPageBytes ||
        dma_bytes != kScratchPageBytes)
        return false;

    plan = {{gpu_page, kProbeBytes}, (gpu_page - private_base) / kScratchPageBytes, mapped_dma_page};
    return true;
}

enum class ScratchState { Idle, Pinned, Mapped, InFlight, Quarantined, Unmapped };

// Serialized, single-use lease. This tracks software ownership only; a kernel
// adapter must actually pin and synchronize, and supply the proofs indicated
// by these transitions. A stuck unmap/invalidation keeps the page pinned.
class ScratchLease {
    ScratchState state_ = ScratchState::Idle;
public:
    ScratchLease() = default;
    ScratchLease(const ScratchLease &) = delete;
    ScratchLease &operator=(const ScratchLease &) = delete;
    ScratchState state() const { return state_; }
    bool note_pinned() {
        if (state_ != ScratchState::Idle) return false;
        state_ = ScratchState::Pinned;
        return true;
    }
    // A page-table write or invalidation with an uncertain outcome is not a
    // rejection. Quarantine it even when no command has been submitted.
    bool note_map_result(bool visible, bool definitely_absent) {
        if (state_ != ScratchState::Pinned || (visible && definitely_absent)) return false;
        state_ = visible ? ScratchState::Mapped :
            (definitely_absent ? ScratchState::Unmapped : ScratchState::Quarantined);
        return true;
    }
    bool note_submission(bool no_work_queued) {
        if (state_ != ScratchState::Mapped) return false;
        if (!no_work_queued) state_ = ScratchState::InFlight;
        return true;
    }
    bool note_completion(bool completed_or_drained) {
        if (state_ != ScratchState::InFlight) return false;
        state_ = completed_or_drained ? ScratchState::Mapped : ScratchState::Quarantined;
        return true;
    }
    bool note_unmap_result(bool device_quiescent, bool removed_and_invalidated) {
        if (state_ != ScratchState::Mapped && state_ != ScratchState::Quarantined) return false;
        state_ = device_quiescent && removed_and_invalidated
            ? ScratchState::Unmapped : ScratchState::Quarantined;
        return state_ == ScratchState::Unmapped;
    }
    bool can_unpin() const { return state_ == ScratchState::Unmapped; }
};

} // namespace anathema_radeon
