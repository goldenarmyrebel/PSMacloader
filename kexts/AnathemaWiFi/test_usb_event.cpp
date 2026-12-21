#include "mt7925_usb_event.h"
#include "mt7925_hci.h"
#include <cassert>
#include <cstring>
using namespace mt7925;

int main() {
    const unsigned char v[] = {14, 12, 1, 1, 16, 0, 11, 0x34, 0x12, 11, 0x46, 0, 0, 0};
    const unsigned char b[] = {14, 11, 1, 5, 16, 0, 0, 4, 0, 8, 0, 0, 0};
    for (unsigned split = 0; split <= sizeof v; ++split) {
        UsbEventFramer parser;
        HciStartup startup;
        unsigned char cmd[3];
        assert(startup.command(cmd));
        auto emit = [&](const unsigned char *p, unsigned n) { assert(startup.event(p, n)); };
        assert(parser.feed(v, split, emit));
        assert(parser.feed(v+split, sizeof v-split, emit));
        assert(!parser.partial() && startup.phase == HciStartup::Buffers);
        assert(startup.manufacturer == 0x46 && startup.revision == 0x1234);
        assert(startup.command(cmd));
        for (unsigned i=0; i<sizeof b; ++i) assert(parser.feed(b+i,1,emit));
        assert(!parser.partial() && startup.phase == HciStartup::Ready);
        assert(startup.aclLength == 1024 && startup.aclPackets == 8);
    }
    UsbEventFramer parser;
    unsigned char two[259] = {0xff, 255};
    two[257] = 0xfe;
    unsigned seen = 0;
    auto emit = [&](const unsigned char *p, unsigned n) {
        if (seen++ == 0) assert(n == 257 && !std::memcmp(p,two,n));
        else assert(n == 2 && p[0] == 0xfe);
    };
    assert(parser.feed(two, 1, emit) && parser.partial());
    parser.reset(); // transport disconnected with a partial header
    assert(!parser.partial());
    assert(!parser.feed(nullptr, 1, emit));
    assert(parser.feed(two, sizeof two, emit) && !parser.partial() && seen == 2);
}
