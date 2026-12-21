// Cross-check: our firmware parsers (mt7925_fwimage.h) against PR 344's (AnathemaWiFi/src/mt76/mt76_fw.c) on MediaTek's real
// MT7925 files. Run with the two files: test_mt7925_realfw WIFI_MT7925_PATCH_MCU_1_1_hdr.bin WIFI_RAM_CODE_MT7925_1_1.bin
// Build:  clang++ -std=gnu++17 -g -fsanitize=address,undefined -IAnathemaMT7925 -c ...; clang -c ../AnathemaWiFi/src/mt76/mt76_fw.c
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "mt7925_fwimage.h"
extern "C" {
#include "../AnathemaWiFi/src/mt76/mt76_fw.h"
}
static std::vector<uint8_t> slurp(const char *p) {
    std::vector<uint8_t> v; FILE *f = fopen(p, "rb"); if (!f) return v;
    uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n); fclose(f); return v;
}
static int bad = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); ++bad; } } while (0)
int main(int argc, char **argv) {
    if (argc < 3) { printf("usage: %s patch.bin ram.bin\n", argv[0]); return 2; }
    auto pf = slurp(argv[1]), rf = slurp(argv[2]);
    CHECK(!pf.empty() && !rf.empty(), "cannot read the files");
    if (bad) return 1;
    // patch
    mt7925::ParsedImage op; mt76_fw_image tp;
    bool okO = mt7925::parsePatch(pf.data(), pf.size(), op);
    int okT = mt76_fw_parse_patch(pf.data(), pf.size(), &tp);
    CHECK(okO, "ours: patch parse"); CHECK(okT == MT76_FW_OK, "theirs: patch parse %d", okT);
    printf("patch: ours %u sections, theirs %u chunks\n", op.count, tp.n);
    for (unsigned i = 0; i < op.count; ++i) printf("  ours   [%u] addr %08x len %u key %u\n", i, op.regions[i].target, op.regions[i].length, op.regions[i].flags);
    for (unsigned i = 0; i < tp.n; ++i) printf("  theirs [%u] addr %08x len %u mode %08x patch_start %d\n", i, tp.c[i].addr, tp.c[i].len, tp.c[i].mode, tp.c[i].patch_start);
    CHECK(op.count == tp.n, "patch: section counts differ");
    for (unsigned i = 0; i < op.count && i < tp.n; ++i) {
        CHECK(op.regions[i].target == tp.c[i].addr && op.regions[i].length == tp.c[i].len, "patch section %u addr/len", i);
        CHECK(pf.data() + op.regions[i].offset == tp.c[i].data, "patch section %u data pointer", i);
        // mt76_fw.c flags only the first section; Mt76Backend.cpp adds 0x200000, 0x900000 and MT7925_PATCH_ADDRESS2 (0xe0002800) for
        // the MT7925, which is Linux's rule (v6.18 mt76_connac_mcu_init_download: is_mt7925 && (0x900000 || 0xe0002800)).
        const uint32_t a = tp.c[i].addr;
        const bool theirs = tp.c[i].patch_start || a == 0x200000 || a == 0x900000 || a == 0xe0002800;
        CHECK(mt7925::initDownloadCmd(op.regions[i].target) == (theirs ? mt7925::kCmdPatchStart : mt7925::kCmdTargetAddressLen), "patch section %u announce command", i);
    }
    // ram
    mt7925::ParsedImage orr; mt76_fw_image tr;
    okO = mt7925::parseRam(rf.data(), rf.size(), orr);
    okT = mt76_fw_parse_ram(rf.data(), rf.size(), &tr);
    CHECK(okO, "ours: ram parse"); CHECK(okT == MT76_FW_OK, "theirs: ram parse %d", okT);
    printf("ram: ours %u regions (entry %08x, version '%s'), theirs %u chunks (start %08x opt %u, clc %u bytes)\n", orr.count, orr.entry, orr.version, tr.n, tr.start_addr, tr.start_option, tr.clc_len);
    for (unsigned i = 0; i < orr.count; ++i) printf("  ours   [%u] off %u addr %08x len %u feature %02x\n", i, orr.regions[i].offset, orr.regions[i].target, orr.regions[i].length, orr.regions[i].flags);
    for (unsigned i = 0; i < tr.n; ++i) printf("  theirs [%u] addr %08x len %u mode %08x\n", i, tr.c[i].addr, tr.c[i].len, tr.c[i].mode);
    // every chunk they download must be one of our regions with the same bytes; ours may list more (non-download) regions
    for (unsigned j = 0; j < tr.n; ++j) {
        bool found = false;
        for (unsigned i = 0; i < orr.count; ++i)
            if (orr.regions[i].target == tr.c[j].addr && orr.regions[i].length == tr.c[j].len) { found = true; CHECK(rf.data() + orr.regions[i].offset == tr.c[j].data, "ram chunk %u data pointer", j); }
        CHECK(found, "ram chunk %u (addr %08x) not among our regions", j, tr.c[j].addr);
    }
    CHECK(orr.entry == tr.start_addr || tr.start_addr == 0, "ram entry address ours %08x theirs %08x", orr.entry, tr.start_addr);
    printf(bad ? "FAILED (%d)\n" : "mt7925 real firmware cross-check: ok\n", bad);
    return bad ? 1 : 0;
}
