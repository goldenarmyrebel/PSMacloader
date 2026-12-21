#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODMACommand.h>
#include <IOKit/IOMapper.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSIterator.h>
#include "radeon_iokit_scratch_dma.h"
#include "radeon_zenbook_id.h"
#include "radeon_idle_ring.h"

namespace anathema_radeon {

// Inspect only the device's explicit relationship. Do not poll for a mapper,
// use the global mapper as a fallback, or select by PCI vendor alone.
static IOMapper *copy_published_device_mapper(IOPCIDevice &gpu) {
    auto *parent = gpu.copyProperty("iommu-parent");
    if (!parent) return nullptr;
    if (auto *direct = OSDynamicCast(IOMapper, parent))
        return direct; // transfer the copyProperty retain to the caller

    // This experimental path handles only a single unambiguous parent ID.
    const auto *data = OSDynamicCast(OSData, parent);
    const auto *number = OSDynamicCast(OSNumber, parent);
    IOMapper *result = nullptr;
    if ((data && data->getLength() == sizeof(uint32_t)) || number) {
        const auto *key = OSSymbol::withCString("IOMapperID");
        if (key) {
            auto *query = IOService::propertyMatching(key, parent);
            key->release();
            if (query) {
                auto *matches = IOService::getMatchingServices(query);
                query->release();
                if (matches) {
                    auto *first = OSDynamicCast(IOMapper, matches->getNextObject());
                    if (first && !matches->getNextObject()) {
                        first->retain();
                        result = first;
                    }
                    matches->release();
                }
            }
        }
    }
    parent->release();
    return result;
}

ScratchDmaResult IokitScratchDma::prepare_for_device(IOService *provider) {
    if (!provider || memory_ || command_ || mapper_ || mapping_exposed_)
        return ScratchDmaResult::InvalidInput;
    auto *gpu = OSDynamicCast(IOPCIDevice, provider);
    if (!gpu) return ScratchDmaResult::WrongDevice;
    const PciIdentity id{
        gpu->configRead16(kIOPCIConfigVendorID), gpu->configRead16(kIOPCIConfigDeviceID),
        gpu->configRead16(0x2c), gpu->configRead16(0x2e),
        gpu->configRead8(0x08), gpu->configRead32(0x08) >> 8
    };
    if (!exact_zenbook(id)) return ScratchDmaResult::WrongDevice;
    mapper_ = copy_published_device_mapper(*gpu);
    if (!mapper_) return ScratchDmaResult::NoDeviceMapper;
    return prepare(mapper_);
}

bool IokitScratchDma::stage_uninstalled_ring() {
    return ready_ && prepared_ && !mapping_exposed_ && memory_ && command_ &&
        stage_idle_ring(memory_->getBytesNoCopy(),memory_->getLength()) &&
        command_->synchronize(kIODirectionOut)==kIOReturnSuccess;
}

bool IokitScratchDma::clear_unpublished() {
    ready_ = false;
    if (prepared_) {
        if (command_->complete() != kIOReturnSuccess) return false;
        prepared_ = false;
    }
    if (attached_) {
        if (command_->clearMemoryDescriptor(false) != kIOReturnSuccess) return false;
        attached_ = false;
    }
    if (command_) { command_->release(); command_ = nullptr; }
    if (memory_) { memory_->release(); memory_ = nullptr; }
    if (mapper_) { mapper_->release(); mapper_ = nullptr; }
    dma_page_ = 0;
    return true;
}

ScratchDmaResult IokitScratchDma::prepare(IOMapper *device_mapper, bool table_page) {
    // Do not substitute a CPU physical address or guess at a default mapper.
    if (!device_mapper || memory_ || command_ || mapping_exposed_)
        return ScratchDmaResult::InvalidInput;
    auto fail = [&] {
        return clear_unpublished() ? ScratchDmaResult::Failed : ScratchDmaResult::Retained;
    };
    const auto direction = table_page ? kIODirectionOut : kIODirectionInOut;
    memory_ = IOBufferMemoryDescriptor::withOptions(direction, kScratchPageBytes,
                                                     kScratchPageBytes);
    if (!memory_) return fail();
    auto *cpu = static_cast<unsigned char *>(memory_->getBytesNoCopy());
    if (!cpu) return fail();
    for (uint64_t i = 0; i < kScratchPageBytes; ++i) cpu[i] = 0;
    if (!table_page && memory_->writeBytes(0, &kProbeSentinel, sizeof(kProbeSentinel)) != sizeof(kProbeSentinel))
        return fail();

    command_ = IODMACommand::withSpecification(kIODMACommandOutputHost64, 48,
        kScratchPageBytes, IODMACommand::kMapped, kScratchPageBytes, kScratchPageBytes,
        device_mapper);
    if (!command_ || command_->setMemoryDescriptor(memory_, false) != kIOReturnSuccess) return fail();
    attached_ = true;
    if (command_->prepare(0, kScratchPageBytes) != kIOReturnSuccess) return fail();
    prepared_ = true;

    IODMACommand::Segment64 segment{};
    UInt64 offset = 0;
    UInt32 count = 1;
    if (command_->gen64IOVMSegments(&offset, &segment, &count) != kIOReturnSuccess ||
        count != 1 || offset != kScratchPageBytes || segment.fLength != kScratchPageBytes ||
        !segment.fIOVMAddr || (segment.fIOVMAddr & (kScratchPageBytes - 1)) ||
        segment.fIOVMAddr > kGc11AddressLimit - kScratchPageBytes) return fail();

    dma_page_ = segment.fIOVMAddr;
    ready_ = true;
    return ScratchDmaResult::Ready;
}

bool IokitScratchDma::expose_mapping_plan(uint64_t private_aperture, uint64_t aperture_bytes,
                                          uint64_t gpu_page, OwnedScratchPlan &plan) {
    plan = {};
    if (!ready_ || mapping_exposed_ ||
        !plan_owned_scratch(private_aperture, aperture_bytes, gpu_page, dma_page_, kScratchPageBytes, plan))
        return false;
    // From here on, absent explicit hardware proof, assume the GPU can reach it.
    mapping_exposed_ = true;
    return true;
}

bool IokitScratchDma::close(bool device_quiescent, bool gpu_unmapped_and_invalidated) {
    if (mapping_exposed_ && (!device_quiescent || !gpu_unmapped_and_invalidated)) return false;
    mapping_exposed_ = false;
    return clear_unpublished();
}

} // namespace anathema_radeon
