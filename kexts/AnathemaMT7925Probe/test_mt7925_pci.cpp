#include <cassert>
#include <cstring>
#include "mt7925_pci.h"
using namespace mt7925;
static void put16(uint8_t *c, unsigned o, unsigned v) { c[o] = (uint8_t)v; c[o + 1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *c, unsigned o, uint32_t v) { put16(c, o, v & 0xffff); put16(c, o + 2, v >> 16); }
// the bridge: a root port with the link active (0x7012 as the kernel saw at 0.4 s), then the same port with the link gone
static void test_bridge() {
    uint8_t c[kConfig] = {};
    c[0] = 0x22; c[1] = 0x10; c[2] = 0x0b; c[3] = 0x15; c[0x06] = 0x10; c[0x19] = 0xc3; c[0x1a] = 0xc3; c[0x34] = 0x50;
    c[0x50] = 0x01; c[0x51] = 0x58; c[0x54] = 0x00;                       // power management at 50: D0
    c[0x58] = 0x10; c[0x59] = 0x00;                                       // PCI Express at 58
    c[0x58 + 0x12] = 0x12; c[0x58 + 0x13] = 0x70;                         // link status 0x7012
    c[0x58 + 0x1a] = 0x40;                                                // presence detect
    BridgeInfo b; decodeBridge(c, b);
    assert(b.vendor == 0x1022 && b.device == 0x150b && b.secondary == 195 && b.subordinate == 195);
    assert(b.hasPcie && b.hasPm && b.linkActive() && !b.training() && !b.linkDisable() && b.dstate() == 0 && b.presence() && !b.secondaryReset());
    c[0x58 + 0x12] = 0x02; c[0x58 + 0x13] = 0x00; c[0x58 + 0x10] = 0x10;  // link gone, Link Disable set
    c[0x54] = 0x03; c[0x3e + 0] = 0x40;                                   // D3hot, secondary bus reset
    decodeBridge(c, b);
    assert(!b.linkActive() && b.linkDisable() && b.dstate() == 3 && b.secondaryReset());
    c[0x34] = 0;                                                          // no capability list: nothing decoded, no crash
    decodeBridge(c, b); assert(!b.hasPcie && !b.hasPm);
}

static void test_bridge_ext() {
    uint8_t c[kConfig] = {}, e[0x100] = {};
    c[0x06] = 0x10; c[0x34] = 0x58; c[0x58] = 0x10; c[0x59] = 0x00;
    c[0x58 + 0x10] = 0xc2; c[0x58 + 0x11] = 0x00;                        // link control 0x00c2: ASPM L1, common clock, extended synch
    c[0x58 + 0x0a] = 0x08;                                               // device status: unsupported request detected
    c[0x1e] = 0x00; c[0x1f] = 0x20;                                      // secondary status 0x2000: received master abort
    BridgeInfo b; decodeBridge(c, b);
    assert(b.pcieOffset == 0x58 && b.aspm() == 2 && b.devStatus == 8 && b.masterAbort() && !b.targetAbort());
    // AER at 0x100 (next 0x140), L1 substates at 0x140
    e[0] = 0x01; e[1] = 0x00; e[2] = 0x01; e[3] = 0x14;                  // id 1, version 1, next 0x140
    e[4 + 1] = 0x40;                                                     // uncorrectable status 0x4000: completion timeout
    e[0x10] = 0x01;                                                      // correctable status: receiver error
    e[0x40] = 0x1e; e[0x41] = 0x00; e[0x42] = 0x01; e[0x43] = 0x00;     // id 0x1e, last
    e[0x44] = 0x0f; e[0x48] = 0x0a;                                      // capability 0xf, control 1 0xa
    decodeBridgeExt(e, sizeof e, b);
    assert(b.hasAer && b.completionTimeout() && !b.unsupportedRequest() && b.aerCe == 1 && b.hasL1ss && b.l1ssCap == 0xf && b.l1ssCtl1 == 0xa);
    BridgeInfo d; decodeBridge(c, d);
    memset(e, 0xff, sizeof e); decodeBridgeExt(e, sizeof e, d); assert(!d.hasAer && !d.hasL1ss);   // an unanswered read of the extended space
    memset(e, 0, sizeof e); e[0] = 0x01; e[2] = 0x01; e[3] = 0x10;       // next points at itself: ends, no loop
    decodeBridgeExt(e, sizeof e, d); assert(d.hasAer);
}

int main() {
    test_bridge();
    test_bridge_ext();
    uint8_t c[kConfig]; memset(c, 0, sizeof c);
    put16(c, 0, 0x14c3); put16(c, 2, 0x7925); put16(c, 4, 0x0006); put16(c, 6, 0x0010);
    c[8] = 0; c[0x0b] = 2; c[0x0a] = 0x80;                       // network controller, other
    put16(c, 0x2c, 0x1043); put16(c, 0x2e, 0x1234);
    put32(c, 0x10, 0xfc800004); put32(c, 0x14, 0);                // 64-bit memory
    c[0x34] = 0x40;
    c[0x40] = 0x01; c[0x41] = 0x50;                               // power management
    c[0x50] = 0x05; c[0x51] = 0x70;                               // MSI
    c[0x70] = 0x10; c[0x71] = 0x00;                               // PCIe, last
    put32(c, 0x7c, 0x00000000 | 3 | 2 << 4 | 0x400);              // link cap: 8 GT/s, x2 (speed 3, width 2)
    put16(c, 0x82, 3 | 1 << 4);                                   // link status: 8 GT/s, x1 (it trained narrower)
    Inventory i; decode(c, i);
    assert(expected(i) && i.revision == 0 && i.baseClass == 2 && i.subVendor == 0x1043 && i.subDevice == 0x1234);
    assert(i.bar0Memory && i.bar0Is64 && !i.bar0Prefetch && i.bar0Base == 0xfc800000);
    assert(i.capCount == 3 && i.caps[0].id == 1 && i.caps[1].id == 5 && i.caps[2].id == 0x10 && i.caps[2].offset == 0x70);
    assert(i.hasPcie && i.pcieOffset == 0x70 && i.link.maxSpeed == 3 && i.link.maxWidth == 2 && i.link.speed == 3 && i.link.width == 1);
    assert(!i.capsLoop && gtenths(i.link.speed) == 80 && gtenths(9) == 0);
    put32(c, 0x14, 1); decode(c, i); assert(i.bar0Base == 0x1fc800000ull);
    // a list that goes round is not followed for ever
    c[0x71] = 0x40; decode(c, i); assert(i.capsLoop && i.capCount <= kMaxCaps);
    // a list that points at itself, one below 0x40, one off the end
    c[0x71] = 0x70; decode(c, i); assert(i.capsLoop);
    c[0x71] = 0; c[0x34] = 0x10; decode(c, i); assert(i.capsLoop && i.capCount == 0);
    // no capability list bit: nothing walked
    put16(c, 6, 0); c[0x34] = 0x40; decode(c, i); assert(i.capCount == 0 && !i.capsLoop);
    // another device is not ours; an I/O BAR is not memory
    put16(c, 2, 0x7922); put32(c, 0x10, 1); decode(c, i); assert(!expected(i) && !i.bar0Memory && !i.bar0Is64);
    return 0;
}
