/* SPDX-License-Identifier: ISC */
/*
 * MT7925 firmware command frames: how a command is wrapped for the MCU ring and how its answer is read. NOT RUN ON THE CARD.
 *
 * Ported from Linux v6.18.67 (commit 18432203ad73) drivers/net/wireless/mediatek/mt76: mt7925/mcu.c (mt7925_mcu_fill_message,
 * mt7925_mcu_parse_response), mt7925/mcu.h (the event header) and mt76_connac_mcu.h (command words, the two TX descriptors),
 * Copyright (C) 2023 MediaTek Inc. and others as in those files; each is SPDX ISC there. Names kept so the two can be compared.
 * Written over plain bytes so the host test can check every offset. What differs from the MT7921 code in ../mt76: the event
 * header is 44 bytes (eight RX descriptor dwords, not six), sequence numbers wrap at 16 and skip 0, and a unified command
 * gets option bits by kind, not always the same ones.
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
#ifndef ANX_MT7925_MCU_H
#define ANX_MT7925_MCU_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace mt7925 {

// a command word: id in bits 7:0, extended id in 15:8, flags above (Linux's __MCU_CMD_FIELD_*)
enum : uint32_t {
    kCmdId = 0xff, kCmdExtShift = 8, kCmdQuery = 1u << 16, kCmdUni = 1u << 17, kCmdCe = 1u << 18, kCmdWa = 1u << 19, kCmdWm = 1u << 20,
};
static inline uint32_t cmdPlain(uint32_t id) { return id & 0xff; }
static inline uint32_t cmdUni(uint32_t id) { return kCmdUni | (id & 0xff); }
static inline uint32_t cmdUniQuery(uint32_t id) { return kCmdUni | kCmdQuery | (id & 0xff); }
static inline uint32_t cmdCe(uint32_t id) { return kCmdCe | (id & 0xff); }
static inline uint32_t cmdCeQuery(uint32_t id) { return kCmdCe | kCmdQuery | (id & 0xff); }

enum : uint32_t {
    MCU_CMD_PATCH_FINISH_REQ = 0x07, MCU_CMD_PATCH_SEM_CONTROL = 0x10, MCU_CMD_FW_SCATTER = 0xee,
    MCU_CE_CMD_GET_NIC_CAPAB = 0x8a,
    MCU_UNI_CMD_DEV_INFO_UPDATE = 0x01, MCU_UNI_CMD_BSS_INFO_UPDATE = 0x02, MCU_UNI_CMD_STA_REC_UPDATE = 0x03,
    MCU_UNI_CMD_SUSPEND = 0x05, MCU_UNI_CMD_OFFLOAD = 0x06, MCU_UNI_CMD_HIF_CTRL = 0x07, MCU_UNI_CMD_CHIP_CONFIG = 0x0e,
    MCU_UNI_CMD_TESTMODE_RX_STAT = 0x32, MCU_UNI_CMD_TESTMODE_CTRL = 0x46,
};

enum : unsigned {
    kTxdBytes = 32,
    kUniHeader = 48,                 // 8 TXD dwords + 16
    kCmdHeader = 64,                 // 8 TXD dwords + 32
    kEventHeader = 44,               // mt7925_mcu_rxd: 8 RXD dwords + 12
    kPktId = 0xa0,
    kTxTypeCmd = 2, kHdrFormatCmd = 1, kMcuPortRxQ0 = 0x20, kPortIdxMcu = 1,
    kOptAck = 1, kOptUni = 2, kOptSet = 4,
    kOptUniExtAck = kOptAck | kOptUni | kOptSet, kOptUniQueryAck = kOptAck | kOptUni,
    kQuery = 0, kSet = 1, kNa = 3,   // set_query field of a plain command
    kS2dH2N = 0, kS2dH2C = 2,
};

static inline void put16(uint8_t *p, unsigned o, uint32_t v) { p[o] = (uint8_t)v; p[o + 1] = (uint8_t)(v >> 8); }
static inline void put32(uint8_t *p, unsigned o, uint32_t v) { put16(p, o, v & 0xffff); put16(p, o + 2, v >> 16); }
static inline uint32_t get16(const uint8_t *p, unsigned o) { return (uint32_t)(p[o] | p[o + 1] << 8); }
static inline uint32_t get32(const uint8_t *p, unsigned o) { return get16(p, o) | get16(p, o + 2) << 16; }

// 4-bit message sequence: starts at 1, wraps from 15 to 1 (0 is never used)
struct Seq {
    uint8_t n = 0;
    uint8_t next() { n = (uint8_t)((n + 1) & 0xf); if (!n) n = (uint8_t)((n + 1) & 0xf); return n; }
};

// Build one command frame in out (room for header + n). Returns the frame length, or 0 if it does not fit.
// FW_SCATTER is the exception: the firmware download data goes as it is, with no header (as Linux's `goto exit`).
// *waitSeq gets the sequence the answer must carry.
static inline size_t fill(uint8_t *out, size_t cap, uint32_t cmd, const uint8_t *payload, size_t n, Seq &seq, uint8_t *waitSeq) {
    const unsigned id = cmd & kCmdId;
    const uint8_t s = seq.next();
    if (waitSeq) *waitSeq = s;
    if ((cmd & (kCmdUni | kCmdCe | kCmdWa | kCmdWm | kCmdQuery)) == 0 && id == MCU_CMD_FW_SCATTER) {
        if (n > cap) return 0;
        memmove(out, payload, n);
        return n;
    }
    const bool uni = cmd & kCmdUni;
    const unsigned hdr = uni ? kUniHeader : kCmdHeader;
    if (n > cap || hdr > cap - n || hdr + n > 0xffff) return 0;
    memmove(out + hdr, payload, n);                     // payload may be in the buffer already, behind the header room
    memset(out, 0, hdr);
    const uint32_t total = (uint32_t)(hdr + n);
    put32(out, 0, total | kTxTypeCmd << 23 | (uint32_t)kMcuPortRxQ0 << 25);   // TX_BYTES, PKT_FMT, Q_IDX
    put32(out, 4, (uint32_t)kHdrFormatCmd << 16);                              // HDR_FORMAT
    if (uni) {
        put16(out, 32, total - kTxdBytes);                                      // len
        put16(out, 34, id);                                                      // cid
        out[37] = kPktId;                                                        // pkt_type
        out[39] = s;                                                             // seq
        out[42] = kS2dH2N;                                                       // s2d_index
        uint8_t opt = (cmd & kCmdQuery) ? kOptUniQueryAck : kOptUniExtAck;
        if (id == MCU_UNI_CMD_HIF_CTRL || id == MCU_UNI_CMD_CHIP_CONFIG) opt &= ~kOptAck;
        if (id == MCU_UNI_CMD_TESTMODE_CTRL || id == MCU_UNI_CMD_TESTMODE_RX_STAT) opt = (cmd & kCmdQuery) ? 0x2 : 0x6;
        out[43] = opt;                                                           // option
        return total;
    }
    put16(out, 32, total - kTxdBytes);                                          // len
    put16(out, 34, kPortIdxMcu << 15 | (uint32_t)kMcuPortRxQ0 << 10);           // pq_id
    out[36] = (uint8_t)id;                                                       // cid
    out[37] = kPktId;                                                            // pkt_type
    const unsigned ext = (cmd >> kCmdExtShift) & 0xff;
    out[38] = (ext || (cmd & kCmdCe)) ? ((cmd & kCmdQuery) ? kQuery : kSet) : kNa;   // set_query
    out[39] = s;                                                                 // seq
    out[41] = (uint8_t)ext;                                                      // ext_cid
    out[42] = (cmd & kCmdWa) ? kS2dH2C : kS2dH2N;                                // s2d_index
    out[43] = ext ? 1 : 0;                                                       // ext_cid_ack
    return total;
}

enum Response : int { kEAgain = -11, kTooShort = -90 };

// Read an answer (f = the event as it came off the ring). Returns the firmware's status for the commands that carry one (the
// patch semaphore and patch finish: the first byte after the header minus 4; the device, BSS, station, offload and suspend
// updates: the status dword of the unified event), 0 for the rest, kEAgain when the sequence is not the one waited for or a
// unified event is for another command, kTooShort when cut off. *body and *bodyLen (optional) get the data after the header.
static inline int parseResponse(const uint8_t *f, size_t n, uint32_t cmd, uint8_t seq, const uint8_t **body, size_t *bodyLen) {
    if (body) *body = nullptr;
    if (bodyLen) *bodyLen = 0;
    if (n < kEventHeader) return kTooShort;
    if (f[37] != seq) return kEAgain;
    const unsigned id = cmd & kCmdId;
    int ret = 0;
    unsigned pull = kEventHeader;
    if (cmd == cmdPlain(MCU_CMD_PATCH_SEM_CONTROL) || cmd == cmdPlain(MCU_CMD_PATCH_FINISH_REQ)) {
        pull = kEventHeader - 4;
        if (n < pull + 1) return kTooShort;
        ret = f[pull];
    } else if (cmd == cmdUni(MCU_UNI_CMD_DEV_INFO_UPDATE) || cmd == cmdUni(MCU_UNI_CMD_BSS_INFO_UPDATE) ||
               cmd == cmdUni(MCU_UNI_CMD_STA_REC_UPDATE) || cmd == cmdUni(MCU_UNI_CMD_OFFLOAD) ||
               cmd == cmdUni(MCU_UNI_CMD_SUSPEND)) {
        if (n < kEventHeader + 8) return kTooShort;
        ret = (int)get32(f, kEventHeader + 4);
        if (id != f[kEventHeader]) ret = kEAgain;                       // not the answer to this command
    }
    if (body) *body = f + pull;
    if (bodyLen) *bodyLen = n - pull;
    return ret;
}

}  // namespace mt7925
#endif
