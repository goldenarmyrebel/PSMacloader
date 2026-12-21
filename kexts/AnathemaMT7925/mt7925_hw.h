/* SPDX-License-Identifier: ISC */
/*
 * MediaTek MT7925 (connac3) PCIe: how BAR0 reaches the chip's bus, the WFSYS reset, and the host DMA engine's disable and
 * enable sequences, over an abstract register bus so that the host test can run them on a model. NOT RUN ON THE CARD.
 *
 * Ported from Linux v6.18.67 (commit 18432203ad73) drivers/net/wireless/mediatek/mt76: mt7925/pci.c (the register map and
 * the L1/L2 remap, Copyright (C) 2023 MediaTek Inc.), mt7925/regs.h and mt792x_regs.h (Copyright (C) 2023 MediaTek Inc.) and
 * mt792x_dma.c (prefetch, enable, WFSYS reset, Copyright (C) 2023 MediaTek Inc.); each is SPDX ISC there. Names kept so
 * the two can be compared. The 6.18 files are used because later kernels carry them as BSD-3-Clause-Clear.
 *
 * Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is hereby
 * granted, provided that the above copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING
 * ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL,
 * DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
 * WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE
 * USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#ifndef ANX_MT7925_HW_H
#define ANX_MT7925_HW_H
#include <stdint.h>
#include <stddef.h>

namespace mt7925 {

#define MT7925_BIT(n)		(1u << (n))
#define MT7925_GENMASK(h, l)	((0xffffffffu << (l)) & (0xffffffffu >> (31 - (h))))

// BAR0 offsets (below 2 MiB) and chip-bus addresses (above)
enum : uint32_t {
    MT_WFDMA0_BASE = 0xd4000,
    MT_WFDMA0_RST = MT_WFDMA0_BASE + 0x100,
    MT_WFDMA0_HOST_INT_STA = MT_WFDMA0_BASE + 0x200,
    MT_WFDMA0_HOST_INT_ENA = MT_WFDMA0_BASE + 0x204,
    MT_WFDMA0_GLO_CFG = MT_WFDMA0_BASE + 0x208,
    MT_WFDMA0_RST_DTX_PTR = MT_WFDMA0_BASE + 0x20c,
    MT_WFDMA0_RST_DRX_PTR = MT_WFDMA0_BASE + 0x280,
    MT_WFDMA0_INT_RX_PRI = MT_WFDMA0_BASE + 0x298,
    MT_WFDMA0_INT_TX_PRI = MT_WFDMA0_BASE + 0x29c,
    MT_WFDMA0_GLO_CFG_EXT0 = MT_WFDMA0_BASE + 0x2b0,
    MT_WFDMA0_PRI_DLY_INT_CFG0 = MT_WFDMA0_BASE + 0x2f0,
    MT_MCU2HOST_SW_INT_ENA = MT_WFDMA0_BASE + 0x1f4,
    MT_TX_RING_BASE = MT_WFDMA0_BASE + 0x300,
    MT_RX_EVENT_RING_BASE = MT_WFDMA0_BASE + 0x500,
    MT_HIF_REMAP_L1 = 0x155024,
    MT_HIF_REMAP_BASE_L1 = 0x130000,
    MT_HIF_REMAP_L2 = 0x0120,
    MT_HIF_REMAP_BASE_L2 = 0x18500000,
    // chip-bus addresses
    MT_WFSYS_SW_RST_B = 0x7c000140,
    MT_UWFDMA0_GLO_CFG_EXT1 = 0x7c024000 + 0x2b4,
    MT_WFDMA_DUMMY_CR = 0x54000000 + 0x120,
    MT_DMASHDL_SW_CONTROL = 0x7c026000 + 0x004,
    MT_HW_CHIPID = 0x70010200,
    MT_HW_REV = 0x70010204,
};
inline uint32_t MT_WFDMA0_TX_RING_EXT_CTRL(unsigned n) { return MT_WFDMA0_BASE + 0x600 + n * 4; }
inline uint32_t MT_WFDMA0_RX_RING_EXT_CTRL(unsigned n) { return MT_WFDMA0_BASE + 0x680 + n * 4; }

enum : uint32_t {
    WFSYS_SW_RST_B = MT7925_BIT(0),
    WFSYS_SW_INIT_DONE = MT7925_BIT(4),
    MT_WFDMA0_RST_LOGIC_RST = MT7925_BIT(4),
    MT_WFDMA0_RST_DMASHDL_ALL_RST = MT7925_BIT(5),
    GLO_TX_DMA_EN = MT7925_BIT(0), GLO_TX_DMA_BUSY = MT7925_BIT(1),
    GLO_RX_DMA_EN = MT7925_BIT(2), GLO_RX_DMA_BUSY = MT7925_BIT(3),
    GLO_DMA_SIZE = MT7925_GENMASK(5, 4),
    GLO_TX_WB_DDONE = MT7925_BIT(6), GLO_FIFO_DIS_CHECK = MT7925_BIT(11), GLO_FIFO_LITTLE_ENDIAN = MT7925_BIT(12),
    GLO_RX_WB_DDONE = MT7925_BIT(13), GLO_CSR_DISP_BASE_PTR_CHAIN_EN = MT7925_BIT(15),
    GLO_OMIT_RX_INFO_PFET2 = MT7925_BIT(21), GLO_OMIT_RX_INFO = MT7925_BIT(27), GLO_OMIT_TX_INFO = MT7925_BIT(28),
    GLO_CLK_GAT_DIS = MT7925_BIT(30),
    GLO_EXT0_CSR_TX_DMASHDL_EN = MT7925_BIT(6),
    MT_DMASHDL_DMASHDL_BYPASS = MT7925_BIT(28),
    MT_WFDMA_NEED_REINIT = MT7925_BIT(1),
    MT_MCU_CMD_WAKE_RX_PCIE = MT7925_BIT(0),
    // interrupts (mt7925_irq_map)
    INT_RX_DONE_WM = MT7925_BIT(0), INT_RX_DONE_WM2 = MT7925_BIT(1), INT_RX_DONE_DATA = MT7925_BIT(2),
    INT_TX_DONE_BAND0 = MT7925_BIT(4), INT_TX_DONE_MCU_WM = MT7925_BIT(25) | MT7925_BIT(27), INT_TX_DONE_FWDL = MT7925_BIT(26),
    INT_MCU_CMD = MT7925_BIT(29),
};
enum : uint32_t {
    INT_TX_DONE_MCU = INT_TX_DONE_MCU_WM | INT_TX_DONE_FWDL,
    INT_TX_DONE_ALL = INT_TX_DONE_MCU | INT_TX_DONE_BAND0 | MT7925_GENMASK(18, 4),
    INT_RX_DONE_ALL = INT_RX_DONE_DATA | INT_RX_DONE_WM | INT_RX_DONE_WM2,
};

struct RegMap { uint32_t phys, maps, size; };
static const RegMap kFixedMap[] = {
    { 0x830c0000, 0x000000, 0x0001000 }, { 0x54000000, 0x002000, 0x0001000 }, { 0x55000000, 0x003000, 0x0001000 },
    { 0x56000000, 0x004000, 0x0001000 }, { 0x57000000, 0x005000, 0x0001000 }, { 0x58000000, 0x006000, 0x0001000 },
    { 0x59000000, 0x007000, 0x0001000 }, { 0x820c0000, 0x008000, 0x0004000 }, { 0x820c8000, 0x00c000, 0x0002000 },
    { 0x820cc000, 0x00e000, 0x0002000 }, { 0x74030000, 0x010000, 0x0001000 }, { 0x820e0000, 0x020000, 0x0000400 },
    { 0x820e1000, 0x020400, 0x0000200 }, { 0x820e2000, 0x020800, 0x0000400 }, { 0x820e3000, 0x020c00, 0x0000400 },
    { 0x820e4000, 0x021000, 0x0000400 }, { 0x820e5000, 0x021400, 0x0000800 }, { 0x820ce000, 0x021c00, 0x0000200 },
    { 0x820e7000, 0x021e00, 0x0000200 }, { 0x820cf000, 0x022000, 0x0001000 }, { 0x820e9000, 0x023400, 0x0000200 },
    { 0x820ea000, 0x024000, 0x0000200 }, { 0x820eb000, 0x024200, 0x0000400 }, { 0x820ec000, 0x024600, 0x0000200 },
    { 0x820ed000, 0x024800, 0x0000800 }, { 0x820ca000, 0x026000, 0x0002000 }, { 0x820d0000, 0x030000, 0x0010000 },
    { 0x40000000, 0x070000, 0x0010000 }, { 0x00400000, 0x080000, 0x0010000 }, { 0x00410000, 0x090000, 0x0010000 },
    { 0x820f0000, 0x0a0000, 0x0000400 }, { 0x820f1000, 0x0a0600, 0x0000200 }, { 0x820f2000, 0x0a0800, 0x0000400 },
    { 0x820f3000, 0x0a0c00, 0x0000400 }, { 0x820f4000, 0x0a1000, 0x0000400 }, { 0x820f5000, 0x0a1400, 0x0000800 },
    { 0x820f7000, 0x0a1e00, 0x0000200 }, { 0x820f9000, 0x0a3400, 0x0000200 }, { 0x820fa000, 0x0a4000, 0x0000200 },
    { 0x820fb000, 0x0a4200, 0x0000400 }, { 0x820fc000, 0x0a4600, 0x0000200 }, { 0x820fd000, 0x0a4800, 0x0000800 },
    { 0x820c4000, 0x0a8000, 0x0004000 }, { 0x820b0000, 0x0ae000, 0x0001000 }, { 0x80020000, 0x0b0000, 0x0010000 },
    { 0x81020000, 0x0c0000, 0x0010000 }, { 0x7c020000, 0x0d0000, 0x0010000 }, { 0x7c060000, 0x0e0000, 0x0010000 },
    { 0x7c000000, 0x0f0000, 0x0010000 }, { 0x70020000, 0x1f0000, 0x0010000 }, { 0x7c500000, 0x060000, 0x2000000 },
};

// the register bus under it: BAR0 dword access by offset, and a sleep. Nothing else touches the chip.
struct Bus {
    void *ctx;
    uint32_t (*rd)(void *ctx, uint32_t bar0Offset);
    void (*wr)(void *ctx, uint32_t bar0Offset, uint32_t value);
    void (*sleepMs)(void *ctx, unsigned ms);
};

// Chip-bus access. The L1/L2 remap windows are changed for one access and put back at the start of the next, as Linux does
// (mt7925_reg_remap_restore); one thread at a time.
struct Chip {
    Bus bus;
    uint32_t backupL1 = 0, backupL2 = 0;

    uint32_t raw(uint32_t off) { return bus.rd(bus.ctx, off); }
    void rawW(uint32_t off, uint32_t v) { bus.wr(bus.ctx, off, v); }

    void remapRestore() {
        if (backupL1) { rawW(MT_HIF_REMAP_L1, backupL1); backupL1 = 0; }
        // Linux writes the saved L1 value into the L2 register here (not back into L1). Kept as it is; the L2 path is only for
        // addresses outside the fixed map and the L1 ranges, which nothing in the bring-up uses.
        if (backupL2) { rawW(MT_HIF_REMAP_L2, backupL2); backupL2 = 0; }
    }
    uint32_t mapL1(uint32_t addr) {
        const uint32_t offset = addr & 0xffff, base = addr >> 16;
        backupL1 = raw(MT_HIF_REMAP_L1);
        rawW(MT_HIF_REMAP_L1, (backupL1 & ~MT7925_GENMASK(31, 16)) | (base << 16));
        raw(MT_HIF_REMAP_L1);                                      // read to push the write
        return MT_HIF_REMAP_BASE_L1 + offset;
    }
    uint32_t mapL2(uint32_t addr) {
        const uint32_t base = MT_HIF_REMAP_BASE_L2 >> 16;
        backupL2 = raw(MT_HIF_REMAP_L1);
        rawW(MT_HIF_REMAP_L1, (backupL2 & ~MT7925_GENMASK(31, 16)) | (base << 16));
        rawW(MT_HIF_REMAP_L2, addr);
        raw(MT_HIF_REMAP_L1);
        return MT_HIF_REMAP_BASE_L1;
    }
    // BAR0 offset of a chip-bus address (writes the remap registers when the address is in neither the BAR nor the fixed map).
    // The comparison `ofs > size` (not >=) is Linux's.
    uint32_t addr(uint32_t a) {
        if (a < 0x200000) return a;
        remapRestore();
        for (size_t i = 0; i < sizeof(kFixedMap) / sizeof(kFixedMap[0]); ++i) {
            if (a < kFixedMap[i].phys) continue;
            const uint32_t ofs = a - kFixedMap[i].phys;
            if (ofs > kFixedMap[i].size) continue;
            return kFixedMap[i].maps + ofs;
        }
        if ((a >= 0x18000000 && a < 0x18c00000) || (a >= 0x70000000 && a < 0x78000000) || (a >= 0x7c000000 && a < 0x7c400000))
            return mapL1(a);
        return mapL2(a);
    }
    uint32_t rr(uint32_t a) { const uint32_t o = addr(a); return raw(o); }
    void wr(uint32_t a, uint32_t v) { const uint32_t o = addr(a); rawW(o, v); }
    void rmw(uint32_t a, uint32_t mask, uint32_t val) { const uint32_t o = addr(a); rawW(o, (raw(o) & ~mask) | val); }
    void set(uint32_t a, uint32_t bits) { rmw(a, 0, bits); }
    void clear(uint32_t a, uint32_t bits) { rmw(a, bits, 0); }
    // read until (value & mask) == val, 1 ms apart, at most timeoutMs
    bool poll(uint32_t a, uint32_t mask, uint32_t val, unsigned timeoutMs) {
        for (unsigned t = 0; t <= timeoutMs; ++t) {
            if ((rr(a) & mask) == val) return true;
            if (t < timeoutMs) bus.sleepMs(bus.ctx, 1);
        }
        return false;
    }
};

enum Result : int { kOk = 0, kTimeout = -60 };

// Whole-WFSYS reset: clear the reset bit, wait 50 ms, set it, wait up to 500 ms for init done.
static inline int wfsysReset(Chip &c) {
    c.clear(MT_WFSYS_SW_RST_B, WFSYS_SW_RST_B);
    c.bus.sleepMs(c.bus.ctx, 50);
    c.set(MT_WFSYS_SW_RST_B, WFSYS_SW_RST_B);
    return c.poll(MT_WFSYS_SW_RST_B, WFSYS_SW_INIT_DONE, WFSYS_SW_INIT_DONE, 500) ? kOk : kTimeout;
}

// Stop the DMA engine (mt792x_dma_disable): clear enables, wait for idle up to 100 ms, bypass DMASHDL; `force` also toggles
// the logic reset.
static inline int dmaDisable(Chip &c, bool force) {
    c.clear(MT_WFDMA0_GLO_CFG, GLO_TX_DMA_EN | GLO_RX_DMA_EN | GLO_CSR_DISP_BASE_PTR_CHAIN_EN | GLO_OMIT_TX_INFO |
                               GLO_OMIT_RX_INFO | GLO_OMIT_RX_INFO_PFET2);
    if (!c.poll(MT_WFDMA0_GLO_CFG, GLO_TX_DMA_BUSY | GLO_RX_DMA_BUSY, 0, 100)) return kTimeout;
    c.clear(MT_WFDMA0_GLO_CFG_EXT0, GLO_EXT0_CSR_TX_DMASHDL_EN);
    c.set(MT_DMASHDL_SW_CONTROL, MT_DMASHDL_DMASHDL_BYPASS);
    if (force) {
        c.clear(MT_WFDMA0_RST, MT_WFDMA0_RST_DMASHDL_ALL_RST | MT_WFDMA0_RST_LOGIC_RST);
        c.set(MT_WFDMA0_RST, MT_WFDMA0_RST_DMASHDL_ALL_RST | MT_WFDMA0_RST_LOGIC_RST);
    }
    return kOk;
}

static inline uint32_t prefetch(uint32_t base, uint32_t depth) { return base << 16 | depth; }

// The prefetch windows of the rings (MT7925): RX rings 0..3 and TX rings 0..3, 15, 16.
static inline void dmaPrefetch(Chip &c) {
    c.wr(MT_WFDMA0_RX_RING_EXT_CTRL(0), prefetch(0x0000, 0x4));
    c.wr(MT_WFDMA0_RX_RING_EXT_CTRL(1), prefetch(0x0040, 0x4));
    c.wr(MT_WFDMA0_RX_RING_EXT_CTRL(2), prefetch(0x0080, 0x4));
    c.wr(MT_WFDMA0_RX_RING_EXT_CTRL(3), prefetch(0x00c0, 0x4));
    c.wr(MT_WFDMA0_TX_RING_EXT_CTRL(0), prefetch(0x0100, 0x10));
    c.wr(MT_WFDMA0_TX_RING_EXT_CTRL(1), prefetch(0x0200, 0x10));
    c.wr(MT_WFDMA0_TX_RING_EXT_CTRL(2), prefetch(0x0300, 0x10));
    c.wr(MT_WFDMA0_TX_RING_EXT_CTRL(3), prefetch(0x0400, 0x10));
    c.wr(MT_WFDMA0_TX_RING_EXT_CTRL(15), prefetch(0x0500, 0x4));
    c.wr(MT_WFDMA0_TX_RING_EXT_CTRL(16), prefetch(0x0540, 0x4));
}

// mt792x_dma_enable for the MT7925: the rings themselves (descriptors, base, count) must already be programmed.
// Interrupts are enabled with the mask the caller wants (all_complete masks | MCU command); the function returns it.
static inline uint32_t dmaEnable(Chip &c) {
    dmaPrefetch(c);
    c.wr(MT_WFDMA0_RST_DTX_PTR, ~0u);
    c.wr(MT_WFDMA0_RST_DRX_PTR, ~0u);
    c.wr(MT_WFDMA0_PRI_DLY_INT_CFG0, 0);
    c.set(MT_WFDMA0_GLO_CFG, GLO_TX_WB_DDONE | GLO_FIFO_LITTLE_ENDIAN | GLO_CLK_GAT_DIS | GLO_OMIT_TX_INFO |
                             (3u << 4) | GLO_FIFO_DIS_CHECK | GLO_RX_WB_DDONE | GLO_CSR_DISP_BASE_PTR_CHAIN_EN |
                             GLO_OMIT_RX_INFO_PFET2);
    c.set(MT_WFDMA0_GLO_CFG, GLO_TX_DMA_EN | GLO_RX_DMA_EN);
    c.rmw(MT_UWFDMA0_GLO_CFG_EXT1, MT7925_BIT(28), MT7925_BIT(28));
    c.set(MT_WFDMA0_INT_RX_PRI, 0x0F00);
    c.set(MT_WFDMA0_INT_TX_PRI, 0x7F00);
    c.set(MT_WFDMA_DUMMY_CR, MT_WFDMA_NEED_REINIT);
    // the MT7925's own irq map has the data and the firmware (WM) rings only; no second WM ring (the mt7921-style
    // INT_RX_DONE_WM2 is not enabled for it)
    const uint32_t irq = INT_TX_DONE_ALL | INT_RX_DONE_DATA | INT_RX_DONE_WM | INT_MCU_CMD;
    c.wr(MT_WFDMA0_HOST_INT_ENA, irq);
    c.set(MT_MCU2HOST_SW_INT_ENA, MT_MCU_CMD_WAKE_RX_PCIE);
    return irq;
}

}  // namespace mt7925
#endif
