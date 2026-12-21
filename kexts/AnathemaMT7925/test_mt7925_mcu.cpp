#include <cassert>
#include <cstdio>
#include <vector>
#include "mt7925_mcu.h"
using namespace mt7925;

static uint8_t pay[300];
int main() {
    for (unsigned i = 0; i < sizeof(pay); ++i) pay[i] = (uint8_t)(i * 7 + 1);
    assert(kUniHeader == 48 && kCmdHeader == 64 && kEventHeader == 44);

    { // sequence: 1..15, then 1 again (never 0)
        Seq s; for (unsigned i = 1; i <= 15; ++i) assert(s.next() == i);
        assert(s.next() == 1 && s.next() == 2);
    }
    { // unified set: header, length, option 7
        uint8_t f[512]; Seq s; uint8_t w;
        size_t n = fill(f, sizeof f, cmdUni(MCU_UNI_CMD_BSS_INFO_UPDATE), pay, 20, s, &w);
        assert(n == 48 + 20 && w == 1);
        assert(get32(f, 0) == (uint32_t)(68 | 2u << 23 | 0x20u << 25));      // TX_BYTES 68, PKT_FMT 2 (cmd), Q_IDX 0x20
        assert(get32(f, 4) == 1u << 16);                                      // HDR_FORMAT cmd
        assert(get16(f, 32) == 68 - 32 && get16(f, 34) == 0x02 && f[37] == 0xa0 && f[39] == 1 && f[42] == 0 && f[43] == 7);
        assert(memcmp(f + 48, pay, 20) == 0);
        for (unsigned i = 8; i < 32; ++i) assert(f[i] == 0);                  // the rest of the TXD is zero
    }
    { // unified query: option 3; HIF_CTRL and CHIP_CONFIG lose the ack bit; test mode has its own
        uint8_t f[256]; Seq s;
        fill(f, sizeof f, cmdUniQuery(0x22), pay, 4, s, nullptr); assert(f[43] == 3);
        fill(f, sizeof f, cmdUni(MCU_UNI_CMD_HIF_CTRL), pay, 4, s, nullptr); assert(f[43] == 6);
        fill(f, sizeof f, cmdUni(MCU_UNI_CMD_CHIP_CONFIG), pay, 4, s, nullptr); assert(f[43] == 6);
        fill(f, sizeof f, cmdUniQuery(MCU_UNI_CMD_HIF_CTRL), pay, 4, s, nullptr); assert(f[43] == 2);
        fill(f, sizeof f, cmdUni(MCU_UNI_CMD_TESTMODE_CTRL), pay, 4, s, nullptr); assert(f[43] == 6);
        fill(f, sizeof f, cmdUniQuery(MCU_UNI_CMD_TESTMODE_RX_STAT), pay, 4, s, nullptr); assert(f[43] == 2);
    }
    { // plain command: patch semaphore, no ext id, no CE: set_query "n/a"
        uint8_t f[512]; Seq s; uint8_t w;
        size_t n = fill(f, sizeof f, cmdPlain(MCU_CMD_PATCH_SEM_CONTROL), pay, 4, s, &w);
        assert(n == 64 + 4 && get16(f, 32) == 36 && get16(f, 34) == (1u << 15 | 0x20u << 10) && f[36] == 0x10 && f[37] == 0xa0);
        assert(f[38] == kNa && f[39] == w && f[41] == 0 && f[42] == 0 && f[43] == 0 && f[44] == 0);
        assert(memcmp(f + 64, pay, 4) == 0);
        // a CE query: set_query 0; a CE set: 1
        fill(f, sizeof f, cmdCeQuery(MCU_CE_CMD_GET_NIC_CAPAB), pay, 4, s, nullptr); assert(f[38] == kQuery && f[36] == 0x8a);
        fill(f, sizeof f, cmdCe(0x0f), pay, 4, s, nullptr); assert(f[38] == kSet);
        // extended: ext id and its ack
        fill(f, sizeof f, (0x56u << 8) | 0xed, pay, 4, s, nullptr); assert(f[36] == 0xed && f[41] == 0x56 && f[43] == 1 && f[38] == kSet);
        // to the WA processor
        fill(f, sizeof f, cmdCe(0x10) | kCmdWa, pay, 4, s, nullptr); assert(f[42] == kS2dH2C);
    }
    { // firmware scatter: the data as it is
        uint8_t f[512]; Seq s; uint8_t w;
        size_t n = fill(f, sizeof f, cmdPlain(MCU_CMD_FW_SCATTER), pay, 100, s, &w);
        assert(n == 100 && memcmp(f, pay, 100) == 0 && w == 1);
    }
    { // does not fit
        uint8_t f[60]; Seq s;
        assert(fill(f, sizeof f, cmdUni(1), pay, 20, s, nullptr) == 0 && fill(f, sizeof f, cmdPlain(0x10), pay, 1, s, nullptr) == 0);
        assert(fill(f, sizeof f, cmdPlain(MCU_CMD_FW_SCATTER), pay, 61, s, nullptr) == 0);
    }
    { // payload already behind the header room: in place
        uint8_t f[256]; Seq s; memcpy(f + 48, pay, 30);
        size_t n = fill(f, sizeof f, cmdUni(2), f + 48, 30, s, nullptr);
        assert(n == 78 && memcmp(f + 48, pay, 30) == 0);
    }
    // answers
    auto event = [](uint8_t seq, size_t bodyLen, const uint8_t *body) {
        std::vector<uint8_t> e(44 + bodyLen, 0);
        e[37] = seq;
        if (body) memcpy(e.data() + 44, body, bodyLen);
        return e;
    };
    { // the patch semaphore: status is the byte at header-4
        auto e = event(3, 8, nullptr); e[40] = 2;
        const uint8_t *b; size_t bl;
        assert(parseResponse(e.data(), e.size(), cmdPlain(MCU_CMD_PATCH_SEM_CONTROL), 3, &b, &bl) == 2 && bl == e.size() - 40);
        assert(parseResponse(e.data(), e.size(), cmdPlain(MCU_CMD_PATCH_SEM_CONTROL), 4, &b, &bl) == kEAgain);
        e[40] = 0; assert(parseResponse(e.data(), e.size(), cmdPlain(MCU_CMD_PATCH_FINISH_REQ), 3, nullptr, nullptr) == 0);
    }
    { // a unified answer: cid then status
        uint8_t body[8] = {MCU_UNI_CMD_BSS_INFO_UPDATE, 0, 0, 0, 5, 0, 0, 0};
        auto e = event(7, 8, body);
        const uint8_t *b; size_t bl;
        assert(parseResponse(e.data(), e.size(), cmdUni(MCU_UNI_CMD_BSS_INFO_UPDATE), 7, &b, &bl) == 5 && bl == 8);
        assert(parseResponse(e.data(), e.size(), cmdUni(MCU_UNI_CMD_STA_REC_UPDATE), 7, nullptr, nullptr) == kEAgain);   // for another command
        body[0] = MCU_UNI_CMD_DEV_INFO_UPDATE; body[4] = 0; e = event(7, 8, body);
        assert(parseResponse(e.data(), e.size(), cmdUni(MCU_UNI_CMD_DEV_INFO_UPDATE), 7, nullptr, nullptr) == 0);
    }
    { // everything else: the body after the header
        uint8_t body[6] = {1, 2, 3, 4, 5, 6};
        auto e = event(2, 6, body);
        const uint8_t *b; size_t bl;
        assert(parseResponse(e.data(), e.size(), cmdCeQuery(MCU_CE_CMD_GET_NIC_CAPAB), 2, &b, &bl) == 0 && bl == 6 && b[0] == 1 && b[5] == 6);
        assert(parseResponse(e.data(), 20, cmdCeQuery(MCU_CE_CMD_GET_NIC_CAPAB), 2, &b, &bl) == kTooShort && b == nullptr);
        assert(parseResponse(e.data(), 46, cmdUni(MCU_UNI_CMD_OFFLOAD), 2, &b, &bl) == kTooShort);
    }
    puts("ok");
    return 0;
}
