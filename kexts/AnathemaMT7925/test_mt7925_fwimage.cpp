#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "mt7925_fwimage.h"
using namespace mt7925;
static void be(std::vector<uint8_t> &v, size_t o, uint32_t x) { for (int i = 0; i < 4; ++i) v[o + i] = (uint8_t)(x >> (24 - 8 * i)); }
static void le(std::vector<uint8_t> &v, size_t o, uint32_t x) { for (int i = 0; i < 4; ++i) v[o + i] = (uint8_t)(x >> (8 * i)); }

static std::vector<uint8_t> makePatch(unsigned sections, uint32_t keyword) {
    const size_t dataAt = kPatchHeader + sections * kPatchSection;
    std::vector<uint8_t> v(dataAt + sections * 100, 0xab);
    memcpy(v.data(), "20260101000000a", 16);
    be(v, 32 + 12, sections);
    for (unsigned i = 0; i < sections; ++i) {
        const size_t s = kPatchHeader + i * kPatchSection;
        be(v, s, kPatchSecTypeInfo); be(v, s + 4, (uint32_t)(dataAt + i * 100)); be(v, s + 8, 100);
        be(v, s + 12, 0x200000 + i * 0x1000); be(v, s + 16, 100); be(v, s + 20, keyword);
    }
    return v;
}
static std::vector<uint8_t> makeRam(const std::vector<std::pair<uint32_t, unsigned>> &regs /* len, feature */, const std::vector<uint32_t> &addrs) {
    size_t data = 0; for (auto &r : regs) data += r.first;
    std::vector<uint8_t> v(data + regs.size() * kRamRegion + kRamTrailer, 0);
    const size_t table = data;
    for (size_t i = 0; i < regs.size(); ++i) {
        le(v, table + i * kRamRegion + 16, addrs[i]); le(v, table + i * kRamRegion + 20, regs[i].first);
        v[table + i * kRamRegion + 24] = (uint8_t)regs[i].second;
    }
    const size_t t = v.size() - kRamTrailer;
    v[t + 2] = (uint8_t)regs.size();
    memcpy(&v[t + 7], "20260101a", 9);
    return v;
}

int main() {
    ParsedImage p;
    // patch: plain sections
    auto patch = makePatch(3, 0xffffffffu);
    assert(parsePatch(patch.data(), patch.size(), p) && p.count == 3);
    assert(p.regions[0].target == 0x200000 && p.regions[1].target == 0x201000 && p.regions[2].length == 100);
    assert(p.regions[1].offset == kPatchHeader + 3 * kPatchSection + 100 && p.regions[1].flags == 0xffffffffu);
    // the parsed list passes the download checker and gets the mode Linux would
    Image img{patch.data(), (unsigned)patch.size(), p.regions, p.count};
    unsigned entry = 0, mode = 0;
    assert(validate(img, true, entry) && entry == 0);
    assert(downloadMode(true, 0xffffffffu, mode) && mode == 0x80000000u);
    assert(downloadMode(true, 1u << 24 | 2, mode) && mode == (0x80000000u | 9 | 4));     // AES, key 2
    assert(downloadMode(true, 2u << 24, mode) && mode == (0x80000000u | 0x49));            // scramble
    // patch: broken ones
    auto bad = patch; be(bad, kPatchHeader, 1); assert(!parsePatch(bad.data(), bad.size(), p));     // wrong section type
    bad = patch; be(bad, 32 + 12, 0); assert(!parsePatch(bad.data(), bad.size(), p));
    bad = patch; be(bad, 32 + 12, 33); assert(!parsePatch(bad.data(), bad.size(), p));
    bad = patch; be(bad, kPatchHeader + 4, (uint32_t)bad.size() - 10); assert(!parsePatch(bad.data(), bad.size(), p));   // data past the end
    bad = patch; be(bad, kPatchHeader + 4, 0xfffffff0u); assert(!parsePatch(bad.data(), bad.size(), p));
    bad = patch; be(bad, kPatchHeader + 16, 0); assert(!parsePatch(bad.data(), bad.size(), p));
    assert(!parsePatch(patch.data(), kPatchHeader - 1, p) && !parsePatch(patch.data(), kPatchHeader + 10, p) && !parsePatch(nullptr, 0, p));

    // RAM: three regions, the middle one not downloaded, the last one the entry
    auto ram = makeRam({{1000, 0}, {500, 64}, {2000, 32 | 1}}, {0x900000, 0x1000, 0xe0002800});
    assert(parseRam(ram.data(), ram.size(), p) && p.count == 3);
    assert(p.regions[0].offset == 0 && p.regions[1].offset == 1000 && p.regions[2].offset == 1500);   // NON_DL still counts
    assert(p.entry == 0xe0002800 && p.regions[2].flags == 33 && p.regions[1].flags == 64);
    assert(!memcmp(p.version, "20260101a", 9));
    Image rimg{ram.data(), (unsigned)ram.size(), p.regions, p.count};
    unsigned e2 = 0;
    assert(validate(rimg, false, e2) && e2 == 0xe0002800);
    assert(downloadMode(false, 33, mode) && mode == (0x80000000u | 9));
    assert(initDownloadCmd(0x900000) == kCmdPatchStart && initDownloadCmd(0xe0002800) == kCmdPatchStart && initDownloadCmd(0x200000) == kCmdPatchStart);
    assert(initDownloadCmd(0x1000) == kCmdTargetAddressLen);
    // RAM: broken ones
    auto rbad = ram; rbad[rbad.size() - kRamTrailer + 2] = 0; assert(!parseRam(rbad.data(), rbad.size(), p));
    rbad = ram; rbad[rbad.size() - kRamTrailer + 2] = 200; assert(!parseRam(rbad.data(), rbad.size(), p));
    rbad = ram; le(rbad, 3500 + 20, 4000); assert(!parseRam(rbad.data(), rbad.size(), p));              // data longer than the file
    rbad = ram; le(rbad, 3500 + 20, 0); assert(!parseRam(rbad.data(), rbad.size(), p));
    rbad = ram; rbad[3500 + kRamRegion + 24] = 32; assert(!parseRam(rbad.data(), rbad.size(), p));        // two entry addresses
    assert(!parseRam(ram.data(), kRamTrailer - 1, p) && !parseRam(nullptr, 0, p));
    // every prefix and every one-byte change of the headers is rejected or accepted without reading outside the buffer (ASan)
    for (size_t cut = 0; cut < ram.size(); cut += 7) { std::vector<uint8_t> c(ram.begin(), ram.begin() + cut); parseRam(c.data(), c.size(), p); }
    for (size_t cut = 0; cut < patch.size(); cut += 5) { std::vector<uint8_t> c(patch.begin(), patch.begin() + cut); parsePatch(c.data(), c.size(), p); }
    for (size_t i = 0; i < 256; ++i) { auto m = ram; m[m.size() - 1 - (i % 36 + (i / 36) * 40)] ^= (uint8_t)(i | 1); parseRam(m.data(), m.size(), p); }

    // payloads
    uint8_t b[16];
    assert(patchSemPayload(b, true) == 4 && b[0] == 1 && !b[1] && !b[2] && !b[3]);
    assert(patchSemPayload(b, false) == 4 && b[0] == 0);
    assert(patchFinishPayload(b) == 4 && !b[0]);
    assert(fwStartPayload(b, 0xe0002800, 1) == 8 && b[0] == 1 && !b[1] && b[4] == 0x00 && b[5] == 0x28 && b[6] == 0x00 && b[7] == 0xe0);
    assert(initDownloadPayload(b, 0x200000, 0x12345678, 0x80000009u) == 12 && b[2] == 0x20 && b[4] == 0x78 && b[7] == 0x12 && b[8] == 9 && b[11] == 0x80);
    assert(fwStartOption(0, false) == 0 && fwStartOption(5, false) == 1 && fwStartOption(5, true) == 5);
    puts("test_mt7925_fwimage passed");
}
