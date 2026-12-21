/* SPDX-License-Identifier: ISC */
/*
 * MT7925 firmware images and the download commands. NOT RUN ON THE CARD.
 *
 * Ported from Linux v6.18.67 (commit 18432203ad73) drivers/net/wireless/mediatek/mt76: mt76_connac_mcu.c (mt76_connac2_load_patch,
 * mt76_connac_mcu_send_ram_firmware, mt76_connac_mcu_init_download, _patch_sem_ctrl, _start_patch, _start_firmware) and
 * mt76_connac_mcu.h (the patch header, section and RAM trailer and region layouts), Copyright (C) 2020 MediaTek Inc.; each is
 * SPDX ISC there. It turns the two firmware files, as they come off the disk, into the Region lists that
 * ../AnathemaWiFi/mt7925_download.h walks, and builds the payloads of the five commands that walk uses. The encryption mode of
 * a region is not decided here: it stays in `flags` (the feature byte of a RAM region, the key/encryption word of a patch
 * section) for downloadMode() to turn into the mode word, as Linux's gen_dl_mode and get_data_mode do.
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
#ifndef ANX_MT7925_FWIMAGE_H
#define ANX_MT7925_FWIMAGE_H
#include <stdint.h>
#include <stddef.h>
#include "../AnathemaWiFi/mt7925_download.h"

namespace mt7925 {

enum : unsigned {
    kPatchHeader = 96,           // build date 16, platform 4, hw/sw ver 4, patch ver 4, checksum 2, rsv 2, desc 64 (n_region at 12)
    kPatchSection = 64,          // type, offs, size (big endian) then addr, len, sec_key_idx, align_len ... (info at 12)
    kRamTrailer = 36,            // chip, eco, n_region, format ver, format flag, rsv 2, fw ver 10, build date 15, crc 4
    kRamRegion = 40,             // decomp crc, len, blk size, rsv 4, addr, len (little endian), feature set, type, rsv 14
    kMaxRegions = 32,
    kPatchSecTypeMask = 0xffff, kPatchSecTypeInfo = 2,
    kFwStartOverride = 1, kFwStartWorkingPdaCr4 = 4,
    kMcuPatchAddress = 0x200000,
};
enum : uint32_t {
    kCmdTargetAddressLen = 0x01, kCmdFwStart = 0x02, kCmdPatchStart = 0x05, kCmdPatchFinish = 0x07, kCmdPatchSem = 0x10,
    kCmdFwScatter = 0xee,
    kPatchSemRelease = 0, kPatchSemGet = 1,
};
// the semaphore answers (Linux's PATCH_NOT_DL_SEM_FAIL..PATCH_REL_SEM_SUCCESS)
enum : int { kPatchSemFail = 0, kPatchIsDownloaded = 1, kPatchNotDownloadedSemOk = 2, kPatchReleased = 3 };

static inline uint32_t be32(const uint8_t *p, unsigned o) { return (uint32_t)p[o] << 24 | (uint32_t)p[o + 1] << 16 | (uint32_t)p[o + 2] << 8 | p[o + 3]; }
static inline uint32_t le32(const uint8_t *p, unsigned o) { return (uint32_t)p[o] | (uint32_t)p[o + 1] << 8 | (uint32_t)p[o + 2] << 16 | (uint32_t)p[o + 3] << 24; }

struct ParsedImage {
    Region regions[kMaxRegions];
    unsigned count = 0;
    unsigned entry = 0;               // RAM: the override address, 0 if none
    char version[16] = {};            // RAM: fw_ver (10 chars) ; patch: first 16 of the build date
};

/* The patch file: a 96-byte header, n_region 64-byte sections, then the data each section points to. flags = sec_key_idx. */
static inline bool parsePatch(const uint8_t *d, size_t n, ParsedImage &out) {
    out = ParsedImage{};
    if (!d || n < kPatchHeader) return false;
    const uint32_t count = be32(d, 32 + 12);                // desc.n_region
    if (!count || count > kMaxRegions) return false;
    if ((size_t)count * kPatchSection > n - kPatchHeader) return false;
    for (unsigned i = 0; i < 16; ++i) out.version[i] = (char)d[i];
    for (unsigned i = 0; i < count; ++i) {
        const unsigned s = kPatchHeader + i * kPatchSection;
        if ((be32(d, s) & kPatchSecTypeMask) != kPatchSecTypeInfo) return false;
        const uint32_t offs = be32(d, s + 4), addr = be32(d, s + 12), len = be32(d, s + 16), key = be32(d, s + 20);
        if (!len || offs > n || len > n - offs) return false;
        out.regions[i] = Region{offs, len, addr, key};
    }
    out.count = count;
    return true;
}

/* The RAM file: data of every region back to back, then the region table, then the 36-byte trailer at the very end. A region
 * flagged NON_DL (64) is in the file and its length counts for the next offset, but is not sent. */
static inline bool parseRam(const uint8_t *d, size_t n, ParsedImage &out) {
    out = ParsedImage{};
    if (!d || n < kRamTrailer) return false;
    const uint8_t *t = d + n - kRamTrailer;
    const unsigned count = t[2];
    if (!count || count > kMaxRegions) return false;
    if ((size_t)count * kRamRegion > n - kRamTrailer) return false;
    const size_t table = n - kRamTrailer - (size_t)count * kRamRegion;
    size_t offset = 0;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *r = d + table + (size_t)i * kRamRegion;
        const uint32_t addr = le32(r, 16), len = le32(r, 20), feature = r[24];
        if (!len || len > table - offset) return false;      // data must lie before the table
        out.regions[i] = Region{(unsigned)offset, len, addr, feature};
        if (feature & 32) { if (out.entry) return false; out.entry = addr; }
        offset += len;
    }
    for (unsigned i = 0; i < 10; ++i) out.version[i] = (char)t[7 + i];
    out.count = count;
    return true;
}

/* ---- command payloads ---------------------------------------------------------------------------------------------------- */
static inline size_t patchSemPayload(uint8_t *out, bool get) { out[0] = out[1] = out[2] = out[3] = 0; out[0] = (uint8_t)(get ? kPatchSemGet : kPatchSemRelease); return 4; }
static inline size_t patchFinishPayload(uint8_t *out) { for (int i = 0; i < 4; ++i) out[i] = 0; return 4; }   // check_crc 0
static inline size_t fwStartPayload(uint8_t *out, uint32_t addr, uint32_t option) {
    for (int i = 0; i < 4; ++i) { out[i] = (uint8_t)(option >> (8 * i)); out[4 + i] = (uint8_t)(addr >> (8 * i)); }
    return 8;
}
/* PATCH_START_REQ for the patch regions, TARGET_ADDRESS_LEN_REQ for the RAM ones (is_mt7925: 0x200000, 0x900000, 0xe0002800) */
static inline uint32_t initDownloadCmd(uint32_t addr) {
    return (addr == kMcuPatchAddress || addr == 0x900000 || addr == 0xe0002800) ? kCmdPatchStart : kCmdTargetAddressLen;
}
static inline size_t initDownloadPayload(uint8_t *out, uint32_t addr, uint32_t len, uint32_t mode) {
    for (int i = 0; i < 4; ++i) { out[i] = (uint8_t)(addr >> (8 * i)); out[4 + i] = (uint8_t)(len >> (8 * i)); out[8 + i] = (uint8_t)(mode >> (8 * i)); }
    return 12;
}
/* the option word for FW_START_REQ after a RAM image: override bit when an entry address was named */
static inline uint32_t fwStartOption(unsigned entry, bool isWa) { return (entry ? kFwStartOverride : 0) | (isWa ? kFwStartWorkingPdaCr4 : 0); }

}  // namespace mt7925
#endif
