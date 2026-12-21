#include "mediatek.h"
#include <cassert>

int main() {
    unsigned char pci[256] = {};
    auto read = [&](unsigned at) { assert(at < 256); return pci[at]; };
    mt7925::Transport t;
    assert(!mt7925::transport(read, t));
    pci[6] = 16;
    pci[0x34] = 0x40;
    pci[0x40] = 5;
    pci[0x41] = 0x60;
    pci[0x60] = 0x10;
    pci[0x72] = 0x13;
    assert(mt7925::transport(read, t));
    assert(t.msi == 0x40 && t.pcie == 0x60 && t.speed == 3 && t.lanes == 1);
    pci[0x61] = 0x40;
    assert(!mt7925::transport(read, t));
    pci[0x61] = 0xfc;
    pci[0xfc] = 0x10;
    assert(!mt7925::transport(read, t));
    unsigned char desc[] = {
        9,4,0,0,3,0xe0,1,1,0,
        7,5,0x81,3,16,0,1,
        7,5,0x82,2,0,2,0,
        7,5,2,2,0,2,0,
        9,4,1,0,0,0xe0,1,1,0
    };
    mt7925::HciEndpoints h;
    assert(mt7925::hci(desc, sizeof(desc), h));
    assert(h.events == 0x81 && h.rx == 0x82 && h.tx == 2);
    for (unsigned n = 0; n < 30; ++n) assert(!mt7925::hci(desc, n, h));
    unsigned char config[9 + sizeof(desc)] = {9,2,9 + sizeof(desc),0,2,1,0,0x80,1};
    for (unsigned i=0; i<sizeof(desc); ++i) config[9+i] = desc[i];
    assert(mt7925::active_hci(config, sizeof(config), 9, h));
    for (unsigned i=0; i<=sizeof(config); ++i) {
        if (i!=9) assert(!mt7925::active_hci(config, sizeof(config), i, h));
    }
    assert(!mt7925::active_hci(config, sizeof(config)-1, 9, h));
    config[9] = 0;
    assert(!mt7925::active_hci(config, sizeof(config), 12, h));
    desc[18] = 0x81;
    assert(!mt7925::hci(desc, sizeof(desc), h));
    desc[18] = 0x82;
    desc[9] = 0;
    assert(!mt7925::hci(desc, sizeof(desc), h));
}
