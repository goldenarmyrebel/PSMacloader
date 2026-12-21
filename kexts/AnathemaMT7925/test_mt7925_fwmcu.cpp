#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "mt7925_fwmcu.h"
using namespace mt7925;

struct Sent { uint32_t cmd; std::vector<uint8_t> payload; bool wait; };
struct Fake {
    std::vector<Sent> log;
    int semGet = kPatchNotDownloadedSemOk, semRel = kPatchReleased, finish = 0, failAtScatter = -1, scatters = 0;
    bool failInit = false, failStart = false;
    int send(uint32_t cmd, const uint8_t *p, size_t n, bool wait) {
        log.push_back({cmd, std::vector<uint8_t>(p, p + n), wait});
        switch (cmd) {
        case 0x10: return p[0] == 1 ? semGet : semRel;
        case 0x07: return finish;
        case 0x01: case 0x05: return failInit ? 5 : 0;
        case 0xee: return scatters++ == failAtScatter ? -110 : 0;
        case 0x02: return failStart ? 3 : 0;
        }
        return -1;
    }
};
static void be(std::vector<uint8_t> &v, size_t o, uint32_t x) { for (int i = 0; i < 4; ++i) v[o + i] = (uint8_t)(x >> (24 - 8 * i)); }
static void le(std::vector<uint8_t> &v, size_t o, uint32_t x) { for (int i = 0; i < 4; ++i) v[o + i] = (uint8_t)(x >> (8 * i)); }
static std::vector<uint8_t> makePatch() {   // two sections: 5000 bytes plain, 100 bytes scrambled
    const size_t at = kPatchHeader + 2 * kPatchSection;
    std::vector<uint8_t> v(at + 5100, 0x11);
    memset(v.data(), 0, at);
    be(v, 44, 2);
    const uint32_t len[2] = {5000, 100}, key[2] = {0xffffffffu, 2u << 24}, off[2] = {(uint32_t)at, (uint32_t)at + 5000};
    for (int i = 0; i < 2; ++i) {
        const size_t s = kPatchHeader + i * kPatchSection;
        be(v, s, 2); be(v, s + 4, off[i]); be(v, s + 8, len[i]); be(v, s + 12, 0x200000 + i * 0x2000); be(v, s + 16, len[i]); be(v, s + 20, key[i]);
    }
    return v;
}
static std::vector<uint8_t> makeRam() {     // 4097 bytes at 0x900000, 10 bytes not downloaded, 8192 at 0xe0002800 as the entry
    const uint32_t len[3] = {4097, 10, 8192}, addr[3] = {0x900000, 0x1000, 0xe0002800}, feat[3] = {0, 64, 32};
    std::vector<uint8_t> v(4097 + 10 + 8192 + 3 * kRamRegion + kRamTrailer, 0x22);
    const size_t table = 4097 + 10 + 8192;
    memset(&v[table], 0, v.size() - table);
    for (int i = 0; i < 3; ++i) { le(v, table + i * kRamRegion + 16, addr[i]); le(v, table + i * kRamRegion + 20, len[i]); v[table + i * kRamRegion + 24] = (uint8_t)feat[i]; }
    v[v.size() - kRamTrailer + 2] = 3;
    return v;
}

int main() {
    auto patchBytes = makePatch(), ramBytes = makeRam();
    ParsedImage pp, rp;
    assert(parsePatch(patchBytes.data(), patchBytes.size(), pp) && parseRam(ramBytes.data(), ramBytes.size(), rp));
    const Image patch{patchBytes.data(), (unsigned)patchBytes.size(), pp.regions, pp.count};
    const Image ram{ramBytes.data(), (unsigned)ramBytes.size(), rp.regions, rp.count};

    {   // the whole download, in order
        Fake f; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::Complete && !r.releaseFailed);
        // cmd 0x10 get, [0x05 init, 0xee x2] (5000 = 4096 + 904), [0x01 init (not the first patch address), 0xee], 0x07, 0x10 release,
        // RAM: [0x05 init (0x900000), 0xee x2 (4097 = 4096 + 1)], [0x05 init (0xe0002800), 0xee x2 (8192)], 0x02 start
        std::vector<uint32_t> cmds; for (auto &s : f.log) cmds.push_back(s.cmd);
        const std::vector<uint32_t> want = {0x10, 0x05, 0xee, 0xee, 0x01, 0xee, 0x07, 0x10, 0x05, 0xee, 0xee, 0x05, 0xee, 0xee, 0x02};
        if (cmds != want) { for (auto c : cmds) fprintf(stderr, "%02x ", (unsigned)c); fprintf(stderr, "\n"); }
        assert(cmds == want);
        assert(f.log[0].payload[0] == 1 && f.log[7].payload[0] == 0);
        // init download payloads: addr, len, mode (little endian)
        auto word = [](const Sent &s, unsigned o) { return le32(s.payload.data(), o); };
        assert(word(f.log[1], 0) == 0x200000 && word(f.log[1], 4) == 5000 && word(f.log[1], 8) == 0x80000000u);
        assert(word(f.log[4], 0) == 0x202000 && word(f.log[4], 4) == 100 && word(f.log[4], 8) == (0x80000000u | 0x49));
        assert(word(f.log[8], 0) == 0x900000 && word(f.log[8], 4) == 4097 && word(f.log[8], 8) == 0x80000000u);
        assert(word(f.log[11], 0) == 0xe0002800 && word(f.log[11], 4) == 8192 && word(f.log[11], 8) == 0x80000000u);
        // chunk sizes, no answer awaited, and the bytes are the file's
        assert(f.log[2].payload.size() == 4096 && f.log[3].payload.size() == 904 && !f.log[2].wait && f.log[2].payload[0] == 0x11);
        assert(f.log[9].payload.size() == 4096 && f.log[10].payload.size() == 1 && f.log[12].payload.size() == 4096);
        // start: override (bit 0) and the entry address
        assert(word(f.log[14], 0) == 1 && word(f.log[14], 4) == 0xe0002800);
    }
    {   // patch already in the chip: no patch download, RAM still goes
        Fake f; f.semGet = kPatchIsDownloaded; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::Complete);
        assert(f.log.size() == 1 + 7 && f.log[0].cmd == 0x10 && f.log[1].cmd == 0x05 && f.log.back().cmd == 0x02);
    }
    {   // semaphore refused: nothing is sent after it
        Fake f; f.semGet = kPatchSemFail; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::AcquirePatch && f.log.size() == 1);
    }
    {   // a chunk fails: the semaphore is still given back, RAM never starts
        Fake f; f.failAtScatter = 1; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::Scatter && r.transfer.region == 0 && r.transfer.offset == 4096 && !r.releaseFailed);
        assert(f.log.back().cmd == 0x10 && f.log.back().payload[0] == 0);
        for (auto &s : f.log) assert(s.cmd != 0x02);
    }
    {   // the patch is refused to finish
        Fake f; f.finish = 1; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::FinishPatch && f.log.back().cmd == 0x10);
    }
    {   // the semaphore cannot be released: RAM start is blocked
        Fake f; f.semRel = 0; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::ReleasePatch && r.releaseFailed);
        for (auto &s : f.log) assert(s.cmd != 0x02);
    }
    {   // the firmware does not start
        Fake f; f.failStart = true; FwMcu<Fake> mcu(f);
        assert(startup(patch, ram, mcu).transfer.step == DownloadStep::Start);
    }
    {   // a refused init stops at the first region
        Fake f; f.failInit = true; FwMcu<Fake> mcu(f);
        auto r = startup(patch, ram, mcu);
        assert(r.transfer.step == DownloadStep::Begin && f.log.size() == 3);
    }
    puts("test_mt7925_fwmcu passed");
}
