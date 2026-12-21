#pragma once
// MT7925 (PCI 14c3:7925) inventory from config space alone: what the card says about itself, before anything is written.
// Pure C++ so the host test can run it. Reads nothing and writes nothing by itself: it decodes a 256-byte copy.
#include <stdint.h>
#include <stddef.h>

namespace mt7925 {

enum : uint16_t { kVendor = 0x14c3, kDevice = 0x7925 };
enum : unsigned { kConfig = 256, kMaxCaps = 16 };

struct Cap { uint8_t id, offset; };
struct Link { uint8_t maxSpeed, maxWidth, speed, width; };   // speed: 1 2.5, 2 5, 3 8, 4 16 GT/s
struct Inventory {
    uint16_t vendor, device, command, status, subVendor, subDevice;
    uint8_t revision, progIf, subClass, baseClass;
    uint32_t bar0;                       // as the firmware left it (bit 0 memory/io, bits 2:1 type, 3 prefetch)
    bool bar0Memory, bar0Is64, bar0Prefetch;
    uint64_t bar0Base;                   // with the upper dword when it is 64-bit
    Cap caps[kMaxCaps];
    unsigned capCount;
    bool hasPcie;
    uint8_t pcieOffset;
    Link link;
    bool capsLoop;                       // the capability list went round or left the config space: not trusted
};

static inline uint16_t get16(const uint8_t *c, unsigned o) { return (uint16_t)(c[o] | c[o + 1] << 8); }
static inline uint32_t get32(const uint8_t *c, unsigned o) { return get16(c, o) | (uint32_t)get16(c, o + 2) << 16; }

static inline bool expected(const Inventory &i) { return i.vendor == kVendor && i.device == kDevice; }

static inline void decode(const uint8_t cfg[kConfig], Inventory &i) {
    i = Inventory{};
    i.vendor = get16(cfg, 0x00); i.device = get16(cfg, 0x02);
    i.command = get16(cfg, 0x04); i.status = get16(cfg, 0x06);
    i.revision = cfg[0x08]; i.progIf = cfg[0x09]; i.subClass = cfg[0x0a]; i.baseClass = cfg[0x0b];
    i.subVendor = get16(cfg, 0x2c); i.subDevice = get16(cfg, 0x2e);
    i.bar0 = get32(cfg, 0x10);
    i.bar0Memory = !(i.bar0 & 1);
    i.bar0Is64 = i.bar0Memory && (i.bar0 >> 1 & 3) == 2;
    i.bar0Prefetch = i.bar0Memory && (i.bar0 & 8);
    i.bar0Base = (uint64_t)(i.bar0 & ~0xfu) | (i.bar0Is64 ? (uint64_t)get32(cfg, 0x14) << 32 : 0);
    if (!(i.status & 0x10)) return;                       // no capability list
    unsigned p = cfg[0x34] & ~3u;
    for (unsigned n = 0; p && n < 48; ++n) {
        if (p < 0x40 || p + 2 > kConfig) { i.capsLoop = true; return; }
        if (i.capCount < kMaxCaps) i.caps[i.capCount++] = {cfg[p], (uint8_t)p};
        if (cfg[p] == 0x10 && !i.hasPcie) {
            i.hasPcie = true; i.pcieOffset = (uint8_t)p;
            if (p + 0x14 <= kConfig) {
                const uint32_t lcap = get32(cfg, p + 0x0c);
                const uint16_t lsta = get16(cfg, p + 0x12);
                i.link = {(uint8_t)(lcap & 15), (uint8_t)(lcap >> 4 & 63), (uint8_t)(lsta & 15), (uint8_t)(lsta >> 4 & 63)};
            }
        }
        const unsigned next = cfg[p + 1] & ~3u;
        if (next == p) { i.capsLoop = true; return; }
        p = next;
    }
    if (p) i.capsLoop = true;                             // 48 steps and still going
}

// The bridge above the card (type 1 header, 256 bytes) as it answers now, to be set against what the kernel's enumeration saw at
// 0.4 s (link status 0x7012: link active, 5 GT/s x1). The first native boot found the card answering at 0.4 s and gone at 21.7 s,
// so the question is who took the link down: a link that is not active (bit 13 of the link status) with Link Disable (bit 4 of
// the link control) set is software; not active without it is the card or its slot losing power or its reset line held; the
// bridge in a low power state (PMCSR 3 = D3hot) is the bridge's own power management; secondary bus reset (bridge control bit 6) is a reset.
struct BridgeInfo {
    uint16_t vendor, device, command;
    uint8_t secondary, subordinate;
    uint16_t bridgeControl;
    bool hasPcie, hasPm;
    uint16_t linkControl, linkStatus, slotStatus, pmcsr;
    uint16_t secondaryStatus, devStatus;   // 0x1e (received master/target abort: bits 13, 12) and the PCIe device status (UR, fatal, non-fatal, correctable: bits 3..0)
    uint8_t  pcieOffset;                   // where link control is: the aspm control bits are 1:0 of the word at +0x10
    bool hasAer, hasL1ss;
    uint32_t aerUe, aerCe, l1ssCap, l1ssCtl1;   // AER uncorrectable and correctable status; L1 substates capability and control 1
    bool linkDisable() const { return linkControl & 0x10; }
    bool linkActive() const { return linkStatus & 0x2000; }
    bool training() const { return linkStatus & 0x0800; }
    bool secondaryReset() const { return bridgeControl & 0x40; }
    unsigned dstate() const { return pmcsr & 3; }
    bool presence() const { return slotStatus & 0x40; }
    unsigned aspm() const { return linkControl & 3; }          // 1 L0s, 2 L1, 3 both
    bool masterAbort() const { return secondaryStatus & 0x2000; }
    bool targetAbort() const { return secondaryStatus & 0x1000; }
    bool completionTimeout() const { return aerUe & 0x4000; }  // AER uncorrectable bit 14
    bool unsupportedRequest() const { return aerUe & 0x100000; }  // bit 20
};
static inline void decodeBridge(const uint8_t cfg[kConfig], BridgeInfo &b) {
    b = BridgeInfo{};
    b.vendor = get16(cfg, 0x00); b.device = get16(cfg, 0x02); b.command = get16(cfg, 0x04);
    b.secondary = cfg[0x19]; b.subordinate = cfg[0x1a]; b.bridgeControl = get16(cfg, 0x3e); b.secondaryStatus = get16(cfg, 0x1e);
    if (!(get16(cfg, 0x06) & 0x10)) return;
    unsigned p = cfg[0x34] & ~3u;
    for (unsigned n = 0; p && n < 48; ++n) {
        if (p < 0x40 || p + 2 > kConfig) return;
        if (cfg[p] == 0x10 && !b.hasPcie && p + 0x1c <= kConfig) {
            b.hasPcie = true; b.pcieOffset = (uint8_t)p; b.devStatus = get16(cfg, p + 0x0a); b.linkControl = get16(cfg, p + 0x10); b.linkStatus = get16(cfg, p + 0x12); b.slotStatus = get16(cfg, p + 0x1a);
        }
        if (cfg[p] == 0x01 && !b.hasPm && p + 8 <= kConfig) { b.hasPm = true; b.pmcsr = get16(cfg, p + 4); }
        const unsigned next = cfg[p + 1] & ~3u;
        if (next == p) return;
        p = next;
    }
}

// The extended capabilities of the bridge: EXT is its config space from 0x100 on (EXTLEN bytes, a multiple of 4). Fills the AER status
// and the L1 substates words. An all-ones or empty header ends it.
static inline void decodeBridgeExt(const uint8_t *ext, size_t extLen, BridgeInfo &b) {
    unsigned o = 0;
    for (unsigned n = 0; n < 48; ++n) {
        if (o + 4 > extLen) return;
        const uint32_t h = get32(ext, o);
        if (h == 0 || h == 0xffffffffu) return;
        const unsigned id = h & 0xffff, next = (h >> 20) & 0xfff;
        if (id == 0x0001 && !b.hasAer && o + 0x14 <= extLen) { b.hasAer = true; b.aerUe = get32(ext, o + 4); b.aerCe = get32(ext, o + 0x10); }
        if (id == 0x001e && !b.hasL1ss && o + 0x0c <= extLen) { b.hasL1ss = true; b.l1ssCap = get32(ext, o + 4); b.l1ssCtl1 = get32(ext, o + 8); }
        if (next < 0x100) return;
        if (next - 0x100 <= o) return;                        // only forward: a loop ends here
        o = next - 0x100;
    }
}

// 2.5, 5, 8, 16 GT/s as tenths: 25, 50, 80, 160 (0 when unknown)
static inline unsigned gtenths(unsigned speed) {
    static const unsigned t[] = {0, 25, 50, 80, 160, 320};
    return speed < sizeof(t) / sizeof(t[0]) ? t[speed] : 0;
}

}  // namespace mt7925
