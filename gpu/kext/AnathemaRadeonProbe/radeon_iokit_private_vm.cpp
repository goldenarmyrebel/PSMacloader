#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODMACommand.h>
#include <IOKit/IOMapper.h>
#include "radeon_iokit_private_vm.h"

namespace anathema_radeon {

bool IokitPrivateVm::close_uninstalled() {
    bool ok = true;
    for (unsigned level = kPrivateVmLevels; level > 0; --level) {
        if (!tables_[level - 1].close(false, false)) ok = false;
    }
    if (!scratch_.close(false, false)) ok = false;
    occupied_ = !ok;
    return ok;
}

ScratchDmaResult IokitPrivateVm::rollback(ScratchDmaResult cause) {
    // No root has been handed to hardware. Still retain any mapping whose
    // IOKit cleanup did not report success.
    if (!close_uninstalled()) return ScratchDmaResult::Retained;
    return cause == ScratchDmaResult::Retained ? ScratchDmaResult::Failed : cause;
}

ScratchDmaResult IokitPrivateVm::stage_for_device(IOService *provider,
    PrivateVmMode verified_mode, uint64_t gpu_va, PrivateVmImage &workspace) {
    if (occupied_ || verified_mode != PrivateVmMode::Gc11FourLevelNoTranslateFurther ||
        !gpu_va || gpu_va >= kGc11AddressLimit || (gpu_va & (kScratchPageBytes - 1)))
        return ScratchDmaResult::InvalidInput;

    // Discard the root after staging: until an explicit hardware backend
    // exists, the caller receives no publishable table image or root.
    clear_private_vm_image(workspace);
    occupied_ = true;
    auto result = scratch_.prepare_for_device(provider);
    if (result != ScratchDmaResult::Ready) return rollback(result);
    uint64_t dma[kPrivateVmLevels]{};
    for (unsigned level = 0; level < kPrivateVmLevels; ++level) {
        auto &page = tables_[level];
        scratch_.mapper_->retain();
        page.mapper_ = scratch_.mapper_;
        result = page.prepare(page.mapper_, true);
        if (result != ScratchDmaResult::Ready) return rollback(result);
        dma[level] = page.dma_page_;
    }

    if (!stage_private_vm(verified_mode, gpu_va, dma, scratch_.dma_page_, workspace))
        return rollback(ScratchDmaResult::Failed);

    bool ok = true;
    for (unsigned level = kPrivateVmLevels; level > 0; --level) {
        auto &page = tables_[level - 1];
        // Copy leaf-to-root. IODMACommand synchronization covers DMA bounce
        // storage; this does not replace GPU-hub/cache visibility barriers.
        if (page.memory_->writeBytes(0, workspace.page[level - 1], kScratchPageBytes) !=
                kScratchPageBytes ||
            !vm_page_matches(workspace, level - 1, page.memory_->getBytesNoCopy(), page.memory_->getLength()) ||
            page.command_->synchronize(kIODirectionOut) != kIOReturnSuccess) {
            ok = false;
            break;
        }
    }
    clear_private_vm_image(workspace);
    if (!ok) return rollback(ScratchDmaResult::Failed);
    return ScratchDmaResult::Ready;
}

} // namespace anathema_radeon
