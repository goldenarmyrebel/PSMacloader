#pragma once
#include "radeon_iokit_scratch_dma.h"
#include "radeon_private_vm_image.h"

namespace anathema_radeon {

// Stages an uninstalled address space through the Radeon PCI device's mapper.
// The caller supplies kernel-owned staging storage, not a stack or user buffer.
// This class does not expose a root address or perform GPU register accesses.
class IokitPrivateVm {
    IokitScratchDma scratch_;
    IokitScratchDma tables_[kPrivateVmLevels];
    bool occupied_ = false;

    ScratchDmaResult rollback(ScratchDmaResult cause);
public:
    IokitPrivateVm() = default;
    IokitPrivateVm(const IokitPrivateVm &) = delete;
    IokitPrivateVm &operator=(const IokitPrivateVm &) = delete;

    ScratchDmaResult stage_for_device(IOService *provider, PrivateVmMode verified_mode,
                                     uint64_t gpu_va, PrivateVmImage &workspace);
    [[nodiscard]] bool close_uninstalled();
};

} // namespace anathema_radeon
