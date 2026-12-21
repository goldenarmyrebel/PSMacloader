// Initial native Radeon driver component: opt-in inventory only. Never claims the device,
// enables bus mastering, changes its power state, maps the BAR, or writes registers.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <pexpert/pexpert.h>
#include "radeon_zenbook_id.h"

#if defined(ANATHEMA_RADEON_DMA_DIAGNOSTIC)
#include "radeon_iokit_scratch_dma.h"
#endif

class AnathemaRadeonProbe : public IOService {
    OSDeclareDefaultStructors(AnathemaRadeonProbe)
#if defined(ANATHEMA_RADEON_DMA_DIAGNOSTIC)
    anathema_radeon::IokitScratchDma scratch_;
#endif
public:
    IOService *probe(IOService *provider, SInt32 *score) override;
#if defined(ANATHEMA_RADEON_DMA_DIAGNOSTIC)
    bool start(IOService *provider) override;
#endif
};

OSDefineMetaClassAndStructors(AnathemaRadeonProbe, IOService)

IOService *AnathemaRadeonProbe::probe(IOService *provider, SInt32 *) {
    unsigned flag=0;
#if defined(ANATHEMA_RADEON_DMA_DIAGNOSTIC)
    constexpr auto arg = "anradeondmacheck";
#else
    constexpr auto arg = "anradeonprobe";   // 1: the identity line; 2: also the config dump and link; 3: also extended config and 3 MMHUB registers (all read-only)
#endif
    if (!PE_parse_boot_argn(arg, &flag, sizeof(flag)) || (flag < 1 || flag > 3)) return nullptr;
    auto *gpu = OSDynamicCast(IOPCIDevice, provider);
    if (!gpu) return nullptr;
    const auto id=anathema_radeon::PciIdentity{
        gpu->configRead16(kIOPCIConfigVendorID), gpu->configRead16(kIOPCIConfigDeviceID),
        gpu->configRead16(0x2c), gpu->configRead16(0x2e),
        gpu->configRead8(0x08), gpu->configRead32(0x08)>>8
    };
    if (!anathema_radeon::exact_zenbook(id)) return nullptr;
    IOLog("AnathemaRadeonProbe: %04x:%04x subsystem %04x:%04x rev %02x; firmware display unchanged, no GPU queue\n",
          id.vendor,id.device,id.subsystem_vendor,id.subsystem_device,id.revision);
    if (flag >= 2) {
        // Read-only: the 256 bytes of PCI config space, the BARs as the firmware left them, the PCIe link. No write of any
        // kind, no BAR mapping, no bus mastering. Answers upstream's request for the config dump behind the exact match.
        uint32_t cfg[64];
        for (unsigned i = 0; i < 64; ++i) cfg[i] = gpu->configRead32(i * 4);
        for (unsigned i = 0; i < 64; i += 4)
            IOLog("AnathemaRadeonProbe: cfg %02x: %08x %08x %08x %08x\n", i * 4, cfg[i], cfg[i+1], cfg[i+2], cfg[i+3]);
        IOLog("AnathemaRadeonProbe: command %04x status %04x; BAR0 %08x %08x BAR2 %08x %08x BAR5 %08x\n",
              cfg[1] & 0xffff, cfg[1] >> 16, cfg[4], cfg[5], cfg[6], cfg[7], cfg[9]);
        unsigned p = cfg[13] & 0xfc, steps = 0;   // capability list, bounded
        while (p >= 0x40 && p < 0xfc && steps++ < 48) {
            const uint32_t h = cfg[p / 4];
            IOLog("AnathemaRadeonProbe: capability %02x at %02x\n", (unsigned)(h & 0xff), p);
            if ((h & 0xff) == 0x10) {
                const uint32_t lcap = cfg[(p + 0x0c) / 4], lsta = cfg[(p + 0x10) / 4] >> 16;
                IOLog("AnathemaRadeonProbe: PCIe link max speed code %u width x%u, trained speed code %u width x%u\n",
                      lcap & 15, (lcap >> 4) & 63, lsta & 15, (lsta >> 4) & 63);
            }
            const unsigned next = (h >> 8) & 0xfc;
            if (next == p) break;
            p = next;
        }
        OSObject *iommu = gpu->copyProperty("iommu-parent");
        IOLog("AnathemaRadeonProbe: iommu-parent %s\n", iommu ? "present" : "absent");
        if (iommu) iommu->release();
    }
    if (flag == 3) {
        // Still read-only. The extended config space (0x100..0x3ff: AER, ATS, PASID, resizable BAR...) and, mapped from BAR5, the
        // three MMHUB registers the third-party driver reads first, which say where VRAM sits and how big it is (the BIOS UMA
        // size). 0xffffffff would mean the register block does not answer there. Nothing is written. mode 3 maps BAR5 only.
        for (unsigned o = 0x100; o < 0x400; o += 16)
            IOLog("AnathemaRadeonProbe: ecfg %03x: %08x %08x %08x %08x\n", o, gpu->configRead32(o), gpu->configRead32(o + 4),
                  gpu->configRead32(o + 8), gpu->configRead32(o + 12));
        IOMemoryMap *regs = gpu->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress5);
        if (!regs) {
            IOLog("AnathemaRadeonProbe: BAR5 could not be mapped\n");
        } else {
            const uint64_t bytes = regs->getLength();
            volatile uint32_t *r = (volatile uint32_t *)regs->getVirtualAddress();
            static const struct { uint32_t dword; const char *name; } k[] = {
                {0x1A000 + 0x9ec, "MMHUB FB_LOCATION_BASE"}, {0x1A000 + 0x9ed, "MMHUB FB_LOCATION_TOP"},
                {0x1A000 + 0x9d7, "MMHUB FB_OFFSET"},
            };
            IOLog("AnathemaRadeonProbe: BAR5 mapped, %llu bytes\n", (unsigned long long)bytes);
            for (const auto &e : k) {
                if ((uint64_t)e.dword * 4 + 4 > bytes) { IOLog("AnathemaRadeonProbe: %s outside the mapping\n", e.name); continue; }
                IOLog("AnathemaRadeonProbe: %s (dword %05x) = %08x\n", e.name, e.dword, r[e.dword]);
            }
            regs->release();
        }
    }
#if defined(ANATHEMA_RADEON_DMA_DIAGNOSTIC)
    return this; // Separate match category in the diagnostic bundle only.
#else
    return nullptr;
#endif
}

#if defined(ANATHEMA_RADEON_DMA_DIAGNOSTIC)
bool AnathemaRadeonProbe::start(IOService *provider) {
    // One shot, even if IOKit rematches. Run in the matching thread, not
    // in probe, an interrupt routine, or a workloop gate.
    static unsigned tried = 0;
    if (__atomic_exchange_n(&tried, 1u, __ATOMIC_RELAXED)) return false;
    using anathema_radeon::ScratchDmaResult;
    const auto result = scratch_.prepare_for_device(provider);
    const bool staged = result == ScratchDmaResult::Ready && scratch_.stage_uninstalled_ring();
    const bool cleaned = scratch_.close(false, false); // never exposed a GPU VA
    if (!cleaned) {
        // Quarantine a single retained diagnostic instance until reboot.
        retain();
        IOLog("AnathemaRadeonProbe: DMA diagnostic cleanup incomplete; backing retained; no GPU command\n");
        return false;
    }
    const char *status = "allocation-failed";
    if (result == ScratchDmaResult::Ready)
        status = staged ? "idle-ring-sync-and-cleanup-ok" : "idle-ring-stage-or-sync-failed";
    else if (result == ScratchDmaResult::NoDeviceMapper) status = "no-device-mapper";
    else if (result == ScratchDmaResult::WrongDevice) status = "wrong-device";
    else if (result == ScratchDmaResult::InvalidInput) status = "invalid-state";
    IOLog("AnathemaRadeonProbe: DMA diagnostic %s; no GPU command\n", status);
    return false; // no lasting service attachment and no display takeover
}
#endif
