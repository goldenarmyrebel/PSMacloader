// MT7925 Wi-Fi bring-up, in stages, opt in with a boot-arg. Never joins a network, never loads firmware. NOT RUN ON THE CARD.
//   anmt7925bringup=1  memory space on, then: firmware own, driver own, chip id and revision, EMI sleep protection, WFSYS
//                      reset, interrupts off. Logs each step. Writes registers of the chip (the reset is the big one).
//   anmt7925bringup=2  and bus mastering on, the five rings made in memory below 4 GiB, the DMA engine enabled, and then
//                      stopped and the memory given back. No buffers are posted and nothing is sent.
// Each line is "AnathemaMT7925: ...". The read-only inventory is AnathemaMT7925Probe; run that first.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <pexpert/pexpert.h>
#include "mt7925_bringup.h"

class AnathemaMT7925 : public IOService {
    OSDeclareDefaultStructors(AnathemaMT7925)
public:
    bool start(IOService *provider) override;
};
OSDefineMetaClassAndStructors(AnathemaMT7925, IOService)

namespace {
struct Map { volatile uint8_t *base; uint64_t size; };
uint32_t rd(void *c, uint32_t o) { Map *m = (Map *)c; return o + 4 <= m->size ? *(volatile uint32_t *)(m->base + o) : 0xffffffffu; }
void wr(void *c, uint32_t o, uint32_t v) { Map *m = (Map *)c; if (o + 4 <= m->size) *(volatile uint32_t *)(m->base + o) = v; }
void sl(void *, unsigned ms) { IOSleep(ms); }
void say(void *, const char *step, int r) { IOLog("AnathemaMT7925: %s: %d\n", step, r); }

// one ring's memory: below 4 GiB, contiguous
struct RingMem {
    IOBufferMemoryDescriptor *d = nullptr;
    mt7925::Desc *virt = nullptr;
    uint32_t dma = 0;
    bool make(unsigned n) {
        d = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, kIODirectionInOut | kIOMemoryPhysicallyContiguous,
                                                              n * sizeof(mt7925::Desc), 0x00000000fffff000ULL);
        if (!d) return false;
        virt = (mt7925::Desc *)d->getBytesNoCopy();
        dma = (uint32_t)d->getPhysicalAddress();
        return virt && dma;
    }
    void free() { if (d) d->release(); d = nullptr; }
};
}  // namespace

bool AnathemaMT7925::start(IOService *provider) {
    unsigned stage = 0;
    if (!PE_parse_boot_argn("anmt7925bringup", &stage, sizeof(stage)) || (stage != 1 && stage != 2)) return false;
    auto *card = OSDynamicCast(IOPCIDevice, provider);
    if (!card || card->configRead16(kIOPCIConfigVendorID) != 0x14c3 || card->configRead16(kIOPCIConfigDeviceID) != 0x7925)
        return false;
    // one shot, even if IOKit rematches
    static unsigned tried = 0;
    if (__atomic_exchange_n(&tried, 1u, __ATOMIC_RELAXED)) return false;
    card->setMemoryEnable(true);
    IOMemoryMap *map = card->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0);
    if (!map) { IOLog("AnathemaMT7925: BAR0 could not be mapped\n"); return false; }
    Map m{(volatile uint8_t *)map->getVirtualAddress(), map->getLength()};
    mt7925::Chip chip;
    chip.bus = {&m, rd, wr, sl};
    mt7925::Log log; log.fn = say;
    IOLog("AnathemaMT7925: stage %u, BAR0 %llu bytes\n", stage, (unsigned long long)m.size);

    mt7925::Identity id{};
    int r = mt7925::prepare(chip, log, &id);
    IOLog("AnathemaMT7925: prepare: %d, chip %08x rev %08x\n", r, id.chipId, id.rev);
    if (r == mt7925::kOk && stage == 2) {
        card->setBusMasterEnable(true);
        r = mt7925::dmaDisable(chip, true);
        IOLog("AnathemaMT7925: dma disable (forced): %d\n", r);
        RingMem mem[5];
        const unsigned sizes[5] = {mt7925::kTxRingSize, mt7925::kTxMcuRingSize, mt7925::kTxFwdlRingSize,
                                   mt7925::kRxMcuRingSize, mt7925::kRxRingSize};
        bool ok = r == mt7925::kOk;
        for (unsigned i = 0; ok && i < 5; ++i) ok = mem[i].make(sizes[i]);
        if (!ok) IOLog("AnathemaMT7925: ring memory below 4 GiB could not be had\n");
        if (ok) {
            mt7925::Rings rings;
            mt7925::ringInit(chip, rings.txBand0, mt7925::MT_TX_RING_BASE, mt7925::kTxqBand0, mem[0].virt, mem[0].dma, sizes[0], false);
            chip.wr(mt7925::MT_WFDMA0_TX_RING_EXT_CTRL(0), 0x4);              // as mt7925_dma_init, before the others
            mt7925::ringInit(chip, rings.txMcu, mt7925::MT_TX_RING_BASE, mt7925::kTxqMcuWm, mem[1].virt, mem[1].dma, sizes[1], false);
            mt7925::ringInit(chip, rings.txFwdl, mt7925::MT_TX_RING_BASE, mt7925::kTxqFwdl, mem[2].virt, mem[2].dma, sizes[2], false);
            mt7925::ringInit(chip, rings.rxEvent, mt7925::MT_RX_EVENT_RING_BASE, mt7925::kRxqMcuWm, mem[3].virt, mem[3].dma, sizes[3], true);
            mt7925::ringInit(chip, rings.rxData, mt7925::kRxDataRingBase, mt7925::kRxqBand0, mem[4].virt, mem[4].dma, sizes[4], true);
            const uint32_t irq = mt7925::dmaEnable(chip);
            IOSleep(10);
            IOLog("AnathemaMT7925: dma enabled: glo_cfg %08x, interrupt enable %08x (asked %08x), tx0 dma_idx %u, mcu dma_idx %u\n",
                  chip.rr(mt7925::MT_WFDMA0_GLO_CFG), chip.rr(mt7925::MT_WFDMA0_HOST_INT_ENA), irq,
                  chip.rr(rings.txBand0.regs + 0xc), chip.rr(rings.txMcu.regs + 0xc));
            chip.wr(mt7925::MT_WFDMA0_HOST_INT_ENA, 0);
            r = mt7925::dmaDisable(chip, false);
            IOLog("AnathemaMT7925: dma stopped: %d, glo_cfg %08x\n", r, chip.rr(mt7925::MT_WFDMA0_GLO_CFG));
        }
        // the card must not point at memory that is about to go away
        chip.wr(mt7925::MT_WFDMA0_HOST_INT_ENA, 0);
        if (ok) {
            r = mt7925::dmaDisable(chip, true);
            for (unsigned i = 0; i < 5; ++i) {
                const uint32_t base = i < 3 ? mt7925::MT_TX_RING_BASE : (i == 3 ? mt7925::MT_RX_EVENT_RING_BASE : mt7925::kRxDataRingBase);
                const unsigned idx = i == 0 ? mt7925::kTxqBand0 : i == 1 ? mt7925::kTxqMcuWm : i == 2 ? mt7925::kTxqFwdl : i == 3 ? mt7925::kRxqMcuWm : mt7925::kRxqBand0;
                chip.wr(mt7925::ringRegs(base, idx) + 0x0, 0);
                chip.wr(mt7925::ringRegs(base, idx) + 0x4, 0);
            }
        }
        for (unsigned i = 0; i < 5; ++i) mem[i].free();
        card->setBusMasterEnable(false);
    }
    map->release();
    return false;       // never stays attached
}
