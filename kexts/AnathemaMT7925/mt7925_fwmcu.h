/* SPDX-License-Identifier: ISC */
/*
 * The firmware download's view of the MCU: turns each step of ../AnathemaWiFi/mt7925_download.h (semaphore, begin a region, send a
 * chunk, finish the patch, start the RAM code) into one command through a transport. NOT RUN ON THE CARD.
 *
 * The transport is what builds the frame (mt7925_mcu.h fill), posts it on the command ring, waits for the answer and reads it
 * (parseResponse); here it is a template parameter so a host test can stand in for the card and record every command. Order and
 * payloads follow Linux v6.18.67 drivers/net/wireless/mediatek/mt76/mt76_connac_mcu.c (ISC, Copyright (C) 2020 MediaTek Inc.).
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
#ifndef ANX_MT7925_FWMCU_H
#define ANX_MT7925_FWMCU_H
#include "mt7925_fwimage.h"
#include "mt7925_mcu.h"

namespace mt7925 {

/* Transport: `int send(uint32_t cmd, const uint8_t *payload, size_t n, bool waitAnswer)`.
 * Returns a negative number when the command could not be sent or the answer did not come (timeout, wrong sequence), else the
 * firmware's status for the command (0 for the commands that carry none). cmd is a plain command word (cmdPlain(id)); the
 * FW_SCATTER chunks are sent with waitAnswer false and no header (mt7925_mcu.h fill). */
template<class Transport>
struct FwMcu {
    Transport &t;
    bool isWa = false;
    explicit FwMcu(Transport &transport) : t(transport) {}

    PatchAccess acquirePatch() {
        uint8_t b[4];
        const int r = t.send(cmdPlain(kCmdPatchSem), b, patchSemPayload(b, true), true);
        if (r == kPatchNotDownloadedSemOk) return PatchAccess::Acquired;
        if (r == kPatchIsDownloaded) return PatchAccess::AlreadyInstalled;
        return PatchAccess::Unavailable;
    }
    bool releasePatch() {
        uint8_t b[4];
        return t.send(cmdPlain(kCmdPatchSem), b, patchSemPayload(b, false), true) == kPatchReleased;
    }
    bool begin(bool /*patch*/, unsigned target, unsigned length, unsigned mode) {
        uint8_t b[12];
        return t.send(cmdPlain(initDownloadCmd(target)), b, initDownloadPayload(b, target, length, mode), true) == 0;
    }
    bool scatter(const unsigned char *data, unsigned n) { return t.send(cmdPlain(kCmdFwScatter), data, n, false) >= 0; }
    bool finishPatch() {
        uint8_t b[4];
        return t.send(cmdPlain(kCmdPatchFinish), b, patchFinishPayload(b), true) == 0;
    }
    bool start(unsigned entry, bool override_) {
        uint8_t b[8];
        return t.send(cmdPlain(kCmdFwStart), b, fwStartPayload(b, entry, fwStartOption(override_ ? entry : 0, isWa)), true) == 0;
    }
};

}  // namespace mt7925
#endif
