/* SPDX-License-Identifier: ISC */
/*
 * MT7925 bring-up order, up to the point where firmware download starts. NOT RUN ON THE CARD.
 *
 * Ported from Linux v6.18.67 (commit 18432203ad73) drivers/net/wireless/mediatek/mt76: mt7925/pci.c (mt7925_pci_probe,
 * mt7925_dma_init), mt7925/pci_mcu.c (mt7925e_mcu_init), mt792x_core.c (the firmware and driver ownership handshake,
 * mt792x_load_firmware's wait), Copyright (C) 2023 MediaTek Inc.; each is SPDX ISC there. Each step returns its own code
 * and goes through a log callback, so that the first native boot says exactly which step stopped.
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
#ifndef ANX_MT7925_BRINGUP_H
#define ANX_MT7925_BRINGUP_H
#include "mt7925_rings.h"

namespace mt7925 {

enum : uint32_t {
    MT_CONN_ON_LPCTL = 0x7c060010,
    PCIE_LPCR_HOST_SET_OWN = MT7925_BIT(0), PCIE_LPCR_HOST_CLR_OWN = MT7925_BIT(1), PCIE_LPCR_HOST_OWN_SYNC = MT7925_BIT(2),
    MT_CONN_ON_MISC = 0x7c0600f0,
    MT_TOP_MISC2_FW_N9_RDY = MT7925_GENMASK(1, 0),
    MT_HW_EMI_CTL = 0x18011100, MT_HW_EMI_CTL_SLPPROT_EN = MT7925_BIT(1),
    MT_PCIE_MAC_INT_ENABLE = 0x10000 + 0x188, MT_PCIE_MAC_PM = 0x10000 + 0x194, MT_PCIE_MAC_PM_L0S_DIS = MT7925_BIT(8),
};
enum : unsigned { kOwnRetries = 10 };

typedef void (*LogFn)(void *ctx, const char *step, int result);
struct Log { void *ctx = nullptr; LogFn fn = nullptr; void say(const char *step, int r) const { if (fn) fn(ctx, step, r); } };

// give the chip to its firmware (mt792xe_mcu_fw_pmctrl): ask, wait up to 50 ms for the sync bit to read 4, ten tries
static inline int ownFirmware(Chip &c, const Log &log) {
    for (unsigned i = 0; i < kOwnRetries; ++i) {
        c.wr(MT_CONN_ON_LPCTL, PCIE_LPCR_HOST_SET_OWN);
        if (c.poll(MT_CONN_ON_LPCTL, PCIE_LPCR_HOST_OWN_SYNC, 4, 50)) { log.say("firmware own", kOk); return kOk; }
    }
    log.say("firmware own", kTimeout);
    return kTimeout;
}
// take the chip back (__mt792xe_mcu_drv_pmctrl): clear, wait for the sync bit to read 0
static inline int ownDriver(Chip &c, const Log &log) {
    for (unsigned i = 0; i < kOwnRetries; ++i) {
        c.wr(MT_CONN_ON_LPCTL, PCIE_LPCR_HOST_CLR_OWN);
        if (c.poll(MT_CONN_ON_LPCTL, PCIE_LPCR_HOST_OWN_SYNC, 0, 50)) { log.say("driver own", kOk); return kOk; }
    }
    log.say("driver own", kTimeout);
    return kTimeout;
}

struct Identity { uint32_t chipId, rev; uint32_t full() const { return chipId << 16 | (rev & 0xff); } };

// mt7925_pci_probe, up to and including the interrupt setup, with the chip's rings not yet made:
// firmware own, driver own, identity, EMI sleep protection, WFSYS reset, interrupts off, PCIe MAC interrupts on.
static inline int prepare(Chip &c, const Log &log, Identity *id) {
    int r = ownFirmware(c, log); if (r) return r;
    r = ownDriver(c, log); if (r) return r;
    id->chipId = c.rr(MT_HW_CHIPID); id->rev = c.rr(MT_HW_REV);
    log.say("chip id", (int)id->chipId); log.say("chip rev", (int)id->rev);
    c.rmw(MT_HW_EMI_CTL, MT_HW_EMI_CTL_SLPPROT_EN, MT_HW_EMI_CTL_SLPPROT_EN);
    r = wfsysReset(c); log.say("wfsys reset", r); if (r) return r;
    c.wr(MT_WFDMA0_HOST_INT_ENA, 0);
    c.wr(MT_PCIE_MAC_INT_ENABLE, 0xff);
    return kOk;
}

// the start of mt7925e_mcu_init: own the chip again the way the firmware loader wants it, and turn off the PCIe L0s state
static inline int mcuInit(Chip &c, const Log &log) {
    int r = ownFirmware(c, log); if (r) return r;
    r = ownDriver(c, log); if (r) return r;
    c.rmw(MT_PCIE_MAC_PM, MT_PCIE_MAC_PM_L0S_DIS, MT_PCIE_MAC_PM_L0S_DIS);
    return kOk;
}

// after the RAM image is loaded: the firmware says it runs (both low bits of CONN_ON_MISC), within 1.5 s
static inline int waitFirmwareReady(Chip &c, const Log &log) {
    const int r = c.poll(MT_CONN_ON_MISC, MT_TOP_MISC2_FW_N9_RDY, MT_TOP_MISC2_FW_N9_RDY, 1500) ? kOk : kTimeout;
    log.say("firmware ready", r);
    return r;
}

}  // namespace mt7925
#endif
