#pragma once

namespace mt7925 {
// USB HCI command transfers omit the UART packet-type byte. Query version
// and ACL buffer limits before allowing any data traffic. A transport must
// serialize access and cancel its timeout on completion or disconnect.
class HciStartup {
public:
    enum Phase { Version, Buffers, Ready, Failed };
    Phase phase = Version;
    unsigned manufacturer = 0, revision = 0, aclLength = 0, aclPackets = 0;

    bool command(unsigned char (&packet)[3]) {
        if (waiting || !credits || phase == Ready || phase == Failed) return false;
        packet[0] = phase == Version ? 1 : 5;
        packet[1] = 0x10;
        packet[2] = 0;
        waiting = true;
        --credits;
        return true;
    }
    void cancel() {
        waiting = false;
        phase = Failed;
    }
    // One reassembled event. Unrelated asynchronous events go to the
    // transport's normal event handler. A malformed matching response fails.
    bool event(const unsigned char *p, unsigned size) {
        if (!p || phase == Ready || phase == Failed || size < 2 || (p[0] != 14 && p[0] != 15))
            return false;
        bool status = p[0] == 15;
        unsigned head = status ? 6 : 5;
        if (size < head) return false;
        unsigned opcode = word(p + head - 2);
        // Opcode zero returns command credits independently of a pending command.
        // It must not advance the phase or retire the outstanding deadline.
        if (opcode == 0) {
            if (size != head || p[1] + 2u != size) return false;
            credits = p[status ? 3 : 2];
            return true;
        }
        if (!waiting || opcode != (phase == Version ? 0x1001 : 0x1005))
            return false;
        if (p[1] + 2u != size || (status && size != 6)) {
            cancel();
            return true;
        }
        credits = p[status ? 3 : 2];
        if (status) {
            if (p[2]) cancel();
            return true;
        }
        waiting = false;
        if (size != (phase == Version ? 14u : 13u) || p[5]) {
            cancel();
        } else if (phase == Version) {
            revision = word(p + 7);
            manufacturer = word(p + 10);
            phase = Buffers;
        } else {
            aclLength = word(p + 6);
            aclPackets = word(p + 9);
            phase = aclLength && aclPackets ? Ready : Failed;
        }
        return true;
    }
private:
    bool waiting = false;
    unsigned credits = 1;
    static unsigned word(const unsigned char *p) { return p[0] | (unsigned(p[1]) << 8); }
};
}
