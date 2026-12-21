#pragma once
#include "radeon_owned_scratch.h"

class IOBufferMemoryDescriptor;
class IODMACommand;
class IOMapper;
class IOService;

namespace anathema_radeon {

enum class ScratchDmaResult { Ready, InvalidInput, WrongDevice, NoDeviceMapper, Failed, Retained };

// Explicit lifetime: the owner must retain this object until close() succeeds.
// Dropping it never implicitly performs DMA teardown. No current PCI probe uses it.
class IokitScratchDma {
    friend class IokitPrivateVm;
    IOMapper *mapper_ = nullptr;
    IOBufferMemoryDescriptor *memory_ = nullptr;
    IODMACommand *command_ = nullptr;
    bool attached_ = false;
    bool prepared_ = false;
    bool ready_ = false;
    bool mapping_exposed_ = false;
    uint64_t dma_page_ = 0;
    bool clear_unpublished();
    ScratchDmaResult prepare(IOMapper *device_mapper, bool table_page = false);
public:
    IokitScratchDma() = default;
    IokitScratchDma(const IokitScratchDma &) = delete;
    IokitScratchDma &operator=(const IokitScratchDma &) = delete;
    ScratchDmaResult prepare_for_device(IOService *provider);
    bool stage_uninstalled_ring();
    bool expose_mapping_plan(uint64_t private_aperture, uint64_t aperture_bytes,
                             uint64_t gpu_page, OwnedScratchPlan &plan);
    // Invoke only using proofs from the real hardware transport (GPU drained,
    // mapping revoked, and translations invalidated), not queue timeouts.
    bool close(bool device_quiescent, bool gpu_unmapped_and_invalidated);
};

} // namespace anathema_radeon
