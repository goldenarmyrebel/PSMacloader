#pragma once

namespace mt7925 {
struct Transport {
    unsigned msi = 0, msix = 0, pcie = 0;
    unsigned speed = 0, lanes = 0;
};

// Standard PCI configuration space only. Reject broken capability links and
// cycles without touching device registers or enabling bus mastering.
template<class Read8>
bool transport(Read8 read, Transport &result) {
    if (!(read(6) & 0x10)) return false;
    unsigned long long seen = 0;
    Transport t;
    for (unsigned at = read(0x34); at; at = read(at + 1)) {
        if (at < 64 || at > 252 || (at & 3)) return false;
        const auto bit = 1ULL << (at / 4);
        if (seen & bit) return false;
        seen |= bit;
        switch (read(at)) {
            case 5: t.msi = at; break;
            case 0x11: t.msix = at; break;
            case 0x10: {
                if (at > 0xec) return false;
                t.pcie = at;
                unsigned link = read(at + 18) | (unsigned(read(at + 19)) << 8);
                if (link == 0xffff) return false;
                t.speed = link & 15;
                t.lanes = (link >> 4) & 63;
                break;
            }
        }
    }
    if (!t.pcie || !t.lanes || !t.speed) return false;
    result = t;
    return true;
}

struct HciEndpoints {
    unsigned events = 0, rx = 0, tx = 0;
};

// Walk only the active HCI interface. Ignore SCO alternate settings and
// vendor interfaces. Reject ambiguous pipe assignments before opening USB.
inline bool hci(const unsigned char *p, unsigned size, HciEndpoints &out) {
    if (!p || size < 9 || p[0] < 9 || p[0] > size || p[1] != 4 ||
        p[2] || p[3] || p[4] != 3 || p[5] != 0xe0 || p[6] != 1 || p[7] != 1)
        return false;
    HciEndpoints t;
    for (unsigned i = p[0]; i < size; i += p[i]) {
        if (size - i < 2 || p[i] < 2 || p[i] > size - i) return false;
        if (p[i+1] == 4 || p[i+1] == 11) break;
        if (p[i+1] != 5) continue;
        if (p[i] < 7 || !(p[i+4] | (p[i+5] & 7))) return false;
        unsigned addr = p[i+2], type = p[i+3] & 3;
        if (!(addr & 15) || (addr & 0x70)) return false;
        if (type == 3 && (addr & 128) && !t.events) t.events = addr;
        else if (type == 2 && (addr & 128) && !t.rx) t.rx = addr;
        else if (type == 2 && !(addr & 128) && !t.tx) t.tx = addr;
        else return false;
    }
    if (!t.events || !t.rx || !t.tx || t.events == t.rx) return false;
    out = t;
    return true;
}
}

namespace mt7925 {
// Walk only bytes within the active USB configuration and require an
// exact interface descriptor boundary before inspecting its endpoints.
inline bool active_hci(const unsigned char *config, unsigned size, unsigned offset, HciEndpoints &out) {
    if (!config || size < 9 || config[0] != 9 || config[1] != 2 ||
        (config[2] | unsigned(config[3]) << 8) != size || offset >= size) return false;
    unsigned i = 9;
    while (i < offset) {
        if (config[i] < 2 || config[i] > offset - i) return false;
        i += config[i];
    }
    return i == offset && hci(config + i, size - i, out);
}
}
