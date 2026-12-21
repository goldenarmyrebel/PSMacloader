#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include "mt7925_rings.h"
using namespace mt7925;

struct Model { std::map<uint32_t, uint32_t> reg; std::vector<std::pair<uint32_t, uint32_t>> writes; };
static uint32_t mrd(void *c, uint32_t o) { Model *m = (Model *)c; auto i = m->reg.find(o); return i == m->reg.end() ? 0 : i->second; }
static void mwr(void *c, uint32_t o, uint32_t v) { Model *m = (Model *)c; m->writes.push_back({o, v}); m->reg[o] = v; }
static void msl(void *, unsigned) {}

struct Done { std::vector<uint32_t> got; };
static void onDone(void *ctx, uint32_t dma) { ((Done *)ctx)->got.push_back(dma); }

int main() {
    assert(sizeof(Desc) == 16);
    assert(ringRegs(MT_TX_RING_BASE, kTxqMcuWm) == 0xd4000 + 0x300 + 15 * 0x10 && ringRegs(MT_TX_RING_BASE, kTxqFwdl) == 0xd4000 + 0x300 + 16 * 0x10);
    assert(ringRegs(kRxDataRingBase, kRxqBand0) == 0xd4000 + 0x500 + 2 * 0x10 && ringRegs(MT_RX_EVENT_RING_BASE, kRxqMcuWm) == 0xd4000 + 0x500);

    Model m; Chip c; c.bus = {&m, mrd, mwr, msl};
    // TX ring of 8, the card's dma index already at 3 (left from before): we start there
    std::vector<Desc> mem(8);
    const uint32_t base = ringRegs(MT_TX_RING_BASE, kTxqMcuWm);
    m.reg[base + 0xc] = 3;
    Ring tx; ringInit(c, tx, MT_TX_RING_BASE, kTxqMcuWm, mem.data(), 0x10000000, 8, false);
    assert(m.reg[base + 0x0] == 0x10000000 && m.reg[base + 0x4] == 8 && m.reg[base + 0x8] == 3 && tx.head == 3 && tx.tail == 3);
    // post three: descriptors carry address, length and the last-segment bit; the card hears about it only at the kick
    assert(ringPost(tx, 0x20000000, 100) && ringPost(tx, 0x20001000, 200) && ringPost(tx, 0x20002000, 7));
    assert(mem[3].buf0 == 0x20000000 && (mem[3].ctrl & DMA_CTL_SD_LEN0) >> 16 == 100 && (mem[3].ctrl & DMA_CTL_LAST_SEC0) && !(mem[3].ctrl & DMA_CTL_DMA_DONE));
    assert(mem[5].buf0 == 0x20002000 && (mem[5].ctrl >> 16 & 0x3fff) == 7);
    assert(m.reg[base + 0x8] == 3 && tx.head == 6 && tx.queued == 3);
    ringKick(c, tx); assert(m.reg[base + 0x8] == 6);
    // the card has taken two
    m.reg[base + 0xc] = 5;
    Done d; assert(txReclaim(c, tx, onDone, &d) == 2 && d.got.size() == 2 && d.got[0] == 0x20000000 && d.got[1] == 0x20001000 && tx.queued == 1 && tx.tail == 5);
    assert(txReclaim(c, tx, onDone, &d) == 0);
    // wrap-around and full: 7 slots usable of 8
    unsigned posted = 0; while (ringPost(tx, 0x30000000 + posted * 16, 16)) ++posted;
    assert(posted == 6 && tx.queued == 7 && tx.head == (6 + 6) % 8);
    m.reg[base + 0xc] = tx.head;                           // the card catches up with everything
    assert(txReclaim(c, tx, nullptr, nullptr) == 7 && tx.queued == 0 && tx.tail == tx.head);

    // RX: the card fills buffers and sets done and the length
    std::vector<Desc> rmem(4);
    Ring rx; ringInit(c, rx, MT_RX_EVENT_RING_BASE, kRxqMcuWm, rmem.data(), 0x11000000, 4, true);
    assert(m.reg[ringRegs(MT_RX_EVENT_RING_BASE, 0) + 0x4] == 4 && rx.head == 0);
    assert(ringPost(rx, 0x40000000, kRxBufSize) && ringPost(rx, 0x40000800, kRxBufSize));
    assert((rmem[0].ctrl & DMA_CTL_SD_LEN0) >> 16 == kRxBufSize && !(rmem[0].ctrl & DMA_CTL_DMA_DONE) && !(rmem[0].ctrl & DMA_CTL_LAST_SEC0));
    uint32_t a; unsigned len;
    assert(!rxNext(rx, &a, &len));                          // nothing yet
    rmem[0].ctrl = DMA_CTL_DMA_DONE | (300u << 16);         // the card writes the length of what arrived
    assert(rxNext(rx, &a, &len) && a == 0x40000000 && len == 300 && rx.queued == 1);
    assert(!rxNext(rx, &a, &len));                          // the second is not done
    rmem[1].ctrl = DMA_CTL_DMA_DONE | (60u << 16);
    assert(rxNext(rx, &a, &len) && a == 0x40000800 && len == 60 && rx.queued == 0 && !rxNext(rx, &a, &len));
    // an index the card reports beyond the ring is taken modulo
    Model m2; Chip c2; c2.bus = {&m2, mrd, mwr, msl}; m2.reg[base + 0xc] = 0xffffffffu;
    std::vector<Desc> mem2(8); Ring r2; ringInit(c2, r2, MT_TX_RING_BASE, kTxqMcuWm, mem2.data(), 0x12000000, 8, false);
    assert(r2.head < 8 && r2.tail == r2.head);
    puts("ok");
    return 0;
}
