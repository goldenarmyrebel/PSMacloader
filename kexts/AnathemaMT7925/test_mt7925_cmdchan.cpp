#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include "mt7925_cmdchan.h"
#include "mt7925_fwmcu.h"
using namespace mt7925;

// a card that takes what is posted on the TX rings when the cpu index is written, and answers the way the firmware does
struct Card {
    std::vector<uint8_t> arena = std::vector<uint8_t>(1 << 20, 0);
    std::map<uint32_t, uint32_t> reg;
    Ring *rxEvent = nullptr; std::vector<Desc> *txMcuMem = nullptr, *txFwdlMem = nullptr, *rxMem = nullptr;
    unsigned mcuBase = 0, fwdlBase = 0, evBase = 0;
    std::vector<std::vector<uint8_t>> sent;           // each frame the card took, and from which ring
    std::vector<int> ring;
    int semAnswer = kPatchNotDownloadedSemOk, staleBefore = 0;
    bool dropAnswers = false, stuckTx = false;
    unsigned rxPut = 0;
    uint8_t *at(uint32_t dma) { return arena.data() + dma; }

    void event(uint8_t seq, uint8_t statusByte) {
        std::vector<uint8_t> e(60, 0);
        e[37] = seq; e[40] = statusByte;
        Desc &d = (*rxMem)[rxPut % rxMem->size()];
        memcpy(at(d.buf0), e.data(), e.size());
        d.ctrl = DMA_CTL_DMA_DONE | ((uint32_t)e.size() << 16);
        ++rxPut;
    }
    void take(std::vector<Desc> &mem, unsigned base, int which) {
        const unsigned cpu = reg[base + 8], n = (unsigned)mem.size();
        unsigned dma = reg[base + 0xc];
        while (dma != cpu % n && !stuckTx) {
            const Desc &d = mem[dma];
            const unsigned len = (d.ctrl & DMA_CTL_SD_LEN0) >> 16;
            sent.emplace_back(at(d.buf0), at(d.buf0) + len); ring.push_back(which);
            dma = (dma + 1) % n;
            if (which == 15 && !dropAnswers) {
                const uint8_t *f = sent.back().data();
                for (int i = 0; i < staleBefore; ++i) event((uint8_t)(f[39] + 1), 0);
                const unsigned cid = f[36];
                event(f[39], cid == 0x10 ? (f[64] == 1 ? semAnswer : kPatchReleased) : 0);
            }
        }
        reg[base + 0xc] = dma;
    }
};
static uint32_t rd(void *c, uint32_t o) { Card *k = (Card *)c; return k->reg[o]; }
static void wr(void *c, uint32_t o, uint32_t v) {
    Card *k = (Card *)c; k->reg[o] = v;
    if (o == k->mcuBase + 8) k->take(*k->txMcuMem, k->mcuBase, 15);
    if (o == k->fwdlBase + 8) k->take(*k->txFwdlMem, k->fwdlBase, 16);
}
static unsigned slept = 0;
static void sl(void *, unsigned ms) { slept += ms; }

struct Rig {
    Card card; Chip chip; std::vector<Desc> txm, txf, rxm; Ring tm, tf, re; CmdChan ch;
    Rig() : txm(16), txf(16), rxm(8) {
        card.txMcuMem = &txm; card.txFwdlMem = &txf; card.rxMem = &rxm;
        chip.bus = {&card, rd, wr, sl};
        card.mcuBase = ringRegs(MT_TX_RING_BASE, kTxqMcuWm); card.fwdlBase = ringRegs(MT_TX_RING_BASE, kTxqFwdl);
        ringInit(chip, tm, MT_TX_RING_BASE, kTxqMcuWm, txm.data(), 0x1000, 16, false);
        ringInit(chip, tf, MT_TX_RING_BASE, kTxqFwdl, txf.data(), 0x2000, 16, false);
        ringInit(chip, re, MT_RX_EVENT_RING_BASE, kRxqMcuWm, rxm.data(), 0x3000, 8, true);
        ch.chip = &chip; ch.txMcu = &tm; ch.txFwdl = &tf; ch.rxEvent = &re;
        ch.mem.tx = card.at(0x10000); ch.mem.txDma = 0x10000; ch.mem.txCap = 2048;
        ch.mem.fwdl = card.at(0x20000); ch.mem.fwdlDma = 0x20000; ch.mem.fwdlCap = 4096;
        for (unsigned i = 0; i < 4; ++i) { ch.mem.rx[i] = card.at(0x30000 + i * kRxBufSize); ch.mem.rxDma[i] = 0x30000 + i * kRxBufSize; }
        ch.mem.rxCount = 4;
        // the card's view of the event ring: where the buffers are, once armed (descriptors carry the dma address)
        assert(ch.armEvents());
        slept = 0;
    }
};

int main() {
    {   // semaphore: header 64 bytes, id 0x10 at byte 36, the answer matched by sequence
        Rig r;
        uint8_t b[4]; const size_t n = patchSemPayload(b, true);
        assert(r.ch.send(cmdPlain(0x10), b, n, true) == kPatchNotDownloadedSemOk);
        assert(r.card.sent.size() == 1 && r.card.ring[0] == 15 && r.card.sent[0].size() == 64 + 4 && r.card.sent[0][36] == 0x10 && r.card.sent[0][39] == 1 && r.card.sent[0][64] == 1);
        r.card.semAnswer = kPatchIsDownloaded;
        assert(r.ch.send(cmdPlain(0x10), b, n, true) == kPatchIsDownloaded && r.card.sent[1][39] == 2);
    }
    {   // a stale event ahead of the answer is dropped
        Rig r; r.card.staleBefore = 2;
        uint8_t b[4]; assert(r.ch.send(cmdPlain(0x10), b, patchSemPayload(b, true), true) == kPatchNotDownloadedSemOk);
    }
    {   // firmware chunks go on the download ring, as they are, and wait for no answer
        Rig r; uint8_t d[300]; for (int i = 0; i < 300; ++i) d[i] = (uint8_t)i;
        assert(r.ch.send(cmdPlain(0xee), d, 300, false) == 0);
        assert(r.card.sent.size() == 1 && r.card.ring[0] == 16 && r.card.sent[0].size() == 300 && r.card.sent[0][299] == (uint8_t)299);
        assert(r.ch.send(cmdPlain(0xee), d, 4097, false) == kEInval && r.ch.send(cmdPlain(0xee), d, 0, false) == kEInval);
    }
    {   // the card never answers: 3 s, then a timeout; and the next command still works
        Rig r; r.card.dropAnswers = true;
        uint8_t b[4]; assert(r.ch.send(cmdPlain(0x10), b, patchSemPayload(b, true), true) == kETimeout && slept >= 3000);
        r.card.dropAnswers = false;
        assert(r.ch.send(cmdPlain(0x10), b, patchSemPayload(b, true), true) == kPatchNotDownloadedSemOk);
    }
    {   // the card never takes the frame
        Rig r; r.card.stuckTx = true; uint8_t b[4];
        assert(r.ch.send(cmdPlain(0x10), b, patchSemPayload(b, true), true) == kETimeout);
    }
    {   // many commands in a row: the event buffers are given back each time (4 buffers, 40 commands)
        Rig r; uint8_t b[4];
        for (int i = 0; i < 40; ++i) assert(r.ch.send(cmdPlain(0x10), b, patchSemPayload(b, i & 1), true) >= 0);
        assert(r.card.sent.size() == 40);
    }
    {   // the whole firmware download over the card model
        Rig r;
        std::vector<uint8_t> patch(kPatchHeader + kPatchSection + 9000, 0x33), ram(5000 + kRamRegion + kRamTrailer, 0x44);
        memset(patch.data(), 0, kPatchHeader + kPatchSection);
        auto be = [&](size_t o, uint32_t x) { for (int i = 0; i < 4; ++i) patch[o + i] = (uint8_t)(x >> (24 - 8 * i)); };
        be(44, 1); be(kPatchHeader, 2); be(kPatchHeader + 4, kPatchHeader + kPatchSection); be(kPatchHeader + 8, 9000);
        be(kPatchHeader + 12, 0x200000); be(kPatchHeader + 16, 9000); be(kPatchHeader + 20, 0xffffffffu);
        memset(&ram[5000], 0, kRamRegion + kRamTrailer);
        ram[5000 + 16 + 1] = 0x00; ram[5000 + 18] = 0x90; ram[5000 + 19] = 0; ram[5000 + 16] = 0;      // addr 0x00900000
        ram[5000 + 20] = 5000 & 0xff; ram[5000 + 21] = 5000 >> 8;
        ram[ram.size() - kRamTrailer + 2] = 1;
        ParsedImage pp, rp;
        assert(parsePatch(patch.data(), patch.size(), pp) && parseRam(ram.data(), ram.size(), rp));
        Image pi{patch.data(), (unsigned)patch.size(), pp.regions, pp.count}, ri{ram.data(), (unsigned)ram.size(), rp.regions, rp.count};
        FwMcu<CmdChan> mcu(r.ch);
        auto res = startup(pi, ri, mcu);
        assert(res.transfer.step == DownloadStep::Complete && !res.releaseFailed);
        unsigned onCmd = 0, onFwdl = 0, bytes = 0;
        for (size_t i = 0; i < r.card.sent.size(); ++i) { if (r.card.ring[i] == 15) ++onCmd; else { ++onFwdl; bytes += (unsigned)r.card.sent[i].size(); } }
        assert(bytes == 9000 + 5000 && onFwdl == 3 + 2);          // 9000 = 4096 + 4096 + 808; 5000 = 4096 + 904
        assert(onCmd == 1 + 1 + 1 + 1 + 1 + 1);                    // sem get, init, finish, sem release, init, start
        assert(r.card.sent.back()[36] == 0x02 && r.card.sent.back().size() == 64 + 8);
    }
    puts("test_mt7925_cmdchan passed");
}
