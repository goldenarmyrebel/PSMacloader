/* SPDX-License-Identifier: ISC */
/*
 * MT7925 DMA rings: which queue is which, the descriptor, and posting and reclaiming buffers. NOT RUN ON THE CARD.
 *
 * Ported from Linux v6.18.67 (commit 18432203ad73) drivers/net/wireless/mediatek/mt76: mt7925/mt7925.h (queue numbers
 * and sizes), mt7925/pci.c (mt7925_dma_init), dma.c and dma.h (descriptor, ring registers, add and reclaim), Copyright
 * (C) 2016 Felix Fietkau <nbd@nbd.name>, (C) 2023 MediaTek Inc.; each is SPDX ISC there. Descriptor addresses are 32 bits
 * here: the memory for rings and buffers has to be allocated below 4 GiB (the high address bits Linux puts in the
 * descriptor are not written).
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
#ifndef ANX_MT7925_RINGS_H
#define ANX_MT7925_RINGS_H
#include "mt7925_hw.h"

namespace mt7925 {

// queue numbers on the card
enum : unsigned {
    kTxqBand0 = 0, kTxqMcuWm = 15, kTxqFwdl = 16,       // TX rings (MT7925_TXQ_*)
    kRxqMcuWm = 0, kRxqBand0 = 2,                        // RX rings (MT7925_RXQ_*)
};
enum : unsigned {
    kTxRingSize = 2048, kTxMcuRingSize = 256, kTxFwdlRingSize = 128, kRxRingSize = 1536, kRxMcuRingSize = 512,
    kRxBufSize = 2048,
    kRingRegsSize = 0x10,                                // one ring's registers: desc_base, ring_size, cpu_idx, dma_idx
    kRxDataRingBase = MT_WFDMA0_BASE + 0x500,
};

// control word of a descriptor (mt76 dma.h)
enum : uint32_t {
    DMA_CTL_SD_LEN0_SHIFT = 16, DMA_CTL_SD_LEN0 = MT7925_GENMASK(29, 16), DMA_CTL_LAST_SEC0 = MT7925_BIT(30), DMA_CTL_DMA_DONE = MT7925_BIT(31),
};

struct Desc { uint32_t buf0, ctrl, buf1, info; };         // 16 bytes, little endian

struct Ring {
    uint32_t regs = 0;                  // BAR0 offset of this ring's four registers
    Desc *desc = nullptr;               // the ring memory (below 4 GiB)
    uint32_t descDma = 0;               // and where the card sees it
    unsigned ndesc = 0, head = 0, tail = 0, queued = 0;
    bool rx = false;
};

static inline uint32_t ringRegs(uint32_t base, unsigned idx) { return base + idx * kRingRegsSize; }

// mt76_dma_alloc_queue + queue_reset: tell the card where the ring is and how long, and take its current index as ours
static inline void ringInit(Chip &c, Ring &r, uint32_t base, unsigned idx, Desc *mem, uint32_t memDma, unsigned n, bool rx) {
    r.regs = ringRegs(base, idx); r.desc = mem; r.descDma = memDma; r.ndesc = n; r.rx = rx; r.queued = 0;
    for (unsigned i = 0; i < n; ++i) mem[i] = Desc{0, DMA_CTL_DMA_DONE, 0, 0};          // empty: done, nothing in it
    c.wr(r.regs + 0x0, memDma);
    c.wr(r.regs + 0x4, n);
    r.head = c.rr(r.regs + 0xc) % n;                      // dma_idx
    r.tail = r.head;
    c.wr(r.regs + 0x8, r.head);                           // cpu_idx
}

// put one buffer on the ring (mt76_dma_add_buf, one segment); false when full. TX: len bytes at dma, last segment; RX: an
// empty buffer of len bytes. The card is told with the cpu index (kick).
static inline bool ringPost(Ring &r, uint32_t dma, unsigned len) {
    if (r.queued + 1 >= r.ndesc) return false;            // one slot stays free, as Linux
    Desc &d = r.desc[r.head];
    d.buf0 = dma; d.buf1 = 0; d.info = 0;
    d.ctrl = ((uint32_t)len << DMA_CTL_SD_LEN0_SHIFT & DMA_CTL_SD_LEN0) | DMA_CTL_LAST_SEC0;
    if (r.rx) d.ctrl &= ~DMA_CTL_LAST_SEC0;               // an RX buffer is only a length
    r.head = (r.head + 1) % r.ndesc;
    ++r.queued;
    return true;
}
static inline void ringKick(Chip &c, const Ring &r) { c.wr(r.regs + 0x8, r.head); }

// TX reclaim: buffers the card has finished are those behind its dma index. Returns how many were taken back; calls
// done(dma, ctx) for each, oldest first.
typedef void (*DoneFn)(void *ctx, uint32_t dma);
static inline unsigned txReclaim(Chip &c, Ring &r, DoneFn done, void *ctx) {
    const unsigned dmaIdx = c.rr(r.regs + 0xc) % r.ndesc;
    unsigned n = 0;
    while (r.tail != dmaIdx && r.queued) {
        if (done) done(ctx, r.desc[r.tail].buf0);
        r.tail = (r.tail + 1) % r.ndesc; --r.queued; ++n;
    }
    return n;
}

// RX: the next received buffer, if the card marked it done. Returns its length and dma address, and leaves the slot to be
// reposted with ringPost (the caller gives a fresh buffer).
static inline bool rxNext(Ring &r, uint32_t *dma, unsigned *len) {
    if (!r.queued) return false;
    Desc &d = r.desc[r.tail];
    if (!(d.ctrl & DMA_CTL_DMA_DONE)) return false;
    *dma = d.buf0;
    *len = (d.ctrl & DMA_CTL_SD_LEN0) >> DMA_CTL_SD_LEN0_SHIFT;
    r.tail = (r.tail + 1) % r.ndesc; --r.queued;
    return true;
}

// the whole set, as mt7925_dma_init does it, after dmaDisable(force): the rings the bring-up needs.
struct Rings { Ring txBand0, txMcu, txFwdl, rxEvent, rxData; };

}  // namespace mt7925
#endif
