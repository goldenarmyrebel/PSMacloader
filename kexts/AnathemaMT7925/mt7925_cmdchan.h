/* SPDX-License-Identifier: ISC */
/*
 * The command channel: one command frame onto the MCU TX ring (or one firmware chunk onto the download ring), the card told, the
 * answer waited for on the event RX ring and read. This is the Transport that mt7925_fwmcu.h needs. NOT RUN ON THE CARD.
 *
 * Follows Linux v6.18.67 drivers/net/wireless/mediatek/mt76 (mt76_connac_mcu.c __mt76_mcu_send_firmware, mt792x/mt7925 pci_mcu.c
 * mt792x_dma_mcu_send_msg path, mt76_mcu_skb_send_and_get_msg), ISC, Copyright (C) 2020 MediaTek Inc. and others as in those files:
 * firmware chunks go to the download ring (queue 16) with no header, every other command to the WM command ring (queue 15) with
 * the frame header of mt7925_mcu.h; the answer to a command that wants one comes on the event ring (RX queue 0) and is matched by
 * the 4-bit sequence; an event that is not the one waited for is dropped. Polled, no interrupts: one command at a time, a 1 ms
 * sleep between looks, 3 s for an answer (Linux's default).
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
#ifndef ANX_MT7925_CMDCHAN_H
#define ANX_MT7925_CMDCHAN_H
#include "mt7925_rings.h"
#include "mt7925_mcu.h"

namespace mt7925 {

enum CmdError : int { kETimeout = -110, kENoSpace = -12, kEInval = -22, kEIo = -5 };

struct CmdMemory {
    uint8_t *tx = nullptr;   uint32_t txDma = 0;   unsigned txCap = 0;          // one command frame at a time
    uint8_t *fwdl = nullptr; uint32_t fwdlDma = 0; unsigned fwdlCap = 0;        // one firmware chunk at a time (4096 at most)
    static constexpr unsigned kMaxRx = 16;
    uint8_t *rx[kMaxRx] = {}; uint32_t rxDma[kMaxRx] = {}; unsigned rxCount = 0;   // the buffers lent to the event ring
};

struct CmdChan {
    Chip *chip = nullptr;
    Ring *txMcu = nullptr, *txFwdl = nullptr, *rxEvent = nullptr;
    CmdMemory mem;
    Seq seq;
    unsigned answerTimeoutMs = 3000, sendTimeoutMs = 3000;

    // give every event buffer to the card (after ringInit of the event ring)
    bool armEvents() {
        for (unsigned i = 0; i < mem.rxCount; ++i) if (!ringPost(*rxEvent, mem.rxDma[i], kRxBufSize)) return false;
        ringKick(*chip, *rxEvent);
        return true;
    }

    // wait until the card has taken what was posted on this ring
    bool drain(Ring &r) {
        for (unsigned ms = 0; ms <= sendTimeoutMs; ++ms) {
            txReclaim(*chip, r, nullptr, nullptr);
            if (!r.queued) return true;
            chip->bus.sleepMs(chip->bus.ctx, 1);
        }
        return false;
    }

    // the transport of mt7925_fwmcu.h
    int send(uint32_t cmd, const uint8_t *payload, size_t n, bool waitAnswer) {
        const bool scatter = (cmd & kCmdId) == MCU_CMD_FW_SCATTER && !(cmd & (kCmdUni | kCmdCe | kCmdWa | kCmdWm | kCmdQuery));
        if (scatter) {
            if (n == 0 || n > mem.fwdlCap) return kEInval;
            memcpy(mem.fwdl, payload, n);
            if (!ringPost(*txFwdl, mem.fwdlDma, (unsigned)n)) return kENoSpace;
            ringKick(*chip, *txFwdl);
            return drain(*txFwdl) ? 0 : kETimeout;
        }
        uint8_t wantSeq = 0;
        const size_t len = fill(mem.tx, mem.txCap, cmd, payload, n, seq, &wantSeq);
        if (!len) return kEInval;
        if (!ringPost(*txMcu, mem.txDma, (unsigned)len)) return kENoSpace;
        ringKick(*chip, *txMcu);
        if (!drain(*txMcu)) return kETimeout;
        if (!waitAnswer) return 0;
        for (unsigned ms = 0; ms <= answerTimeoutMs; ++ms) {
            uint32_t dma; unsigned got;
            while (rxNext(*rxEvent, &dma, &got)) {
                const int status = answer(dma, got, cmd, wantSeq);
                if (status != kEAgain) return status;               // an event for something else is dropped
            }
            chip->bus.sleepMs(chip->bus.ctx, 1);
        }
        return kETimeout;
    }

private:
    // read one event and give its buffer back to the card
    int answer(uint32_t dma, unsigned len, uint32_t cmd, uint8_t wantSeq) {
        uint8_t *buf = nullptr;
        for (unsigned i = 0; i < mem.rxCount; ++i) if (mem.rxDma[i] == dma) buf = mem.rx[i];
        if (!buf) return kEIo;
        int status = kTooShort;
        if (len <= kRxBufSize) status = parseResponse(buf, len, cmd, wantSeq, nullptr, nullptr);
        if (ringPost(*rxEvent, dma, kRxBufSize)) ringKick(*chip, *rxEvent);
        return status == kTooShort ? kEIo : status;
    }
};

}  // namespace mt7925
#endif
