#pragma once
namespace mt7925 {
// Legacy USB interrupt payloads omit the H4 packet-type byte. Reassemble
// the event's two-byte header and up to 255 parameter bytes. Feed serially;
// emit is synchronous and must not retain the pointer or reenter this parser.
class UsbEventFramer {
public:
    void reset() { used = 0; }
    bool partial() const { return used != 0; }
    template <class Emit>
    bool feed(const unsigned char *bytes, unsigned count, Emit emit) {
        if (!bytes && count) return false;
        while (count--) {
            data[used++] = *bytes++;
            if (used >= 2 && used == 2u + data[1]) {
                unsigned size = used;
                used = 0;
                emit(data, size);
            }
        }
        return true;
    }
private:
    unsigned used = 0;
    unsigned char data[257] = {};
};
}
