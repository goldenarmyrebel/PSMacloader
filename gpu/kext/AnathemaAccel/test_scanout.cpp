#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#include "Scanout.h"
#include "../AnathemaRadeonProbe/radeon_zenbook_id.h"

int main() {
    using namespace anathema_radeon;
    PciIdentity gpu{0x1002, 0x150e, 0x1043, 0x1df3, 0xc4, 0x038000};
    assert(exact_zenbook(gpu));
    ++gpu.revision;
    assert(!exact_zenbook(gpu));

    constexpr unsigned w = 2880, h = 1800, pitch = w * 4, stride = pitch + 32;
    constexpr unsigned off = 48;
    std::vector<uint8_t> src(stride * h + off, 42), dst(pitch * h), shadow(dst.size());
    bool valid = false;
    auto present = [&](unsigned rows, size_t length, size_t capacity) {
        return presentRows(dst.data(), capacity, pitch, w, h, shadow.data(), valid,
                           src.data(), length, off, stride, w, rows);
    };
    assert(present(h, src.size(), dst.size()) == dst.size() && valid);
    assert(present(h, src.size(), dst.size()) == 0);
    src[off + pitch] = 1; // row padding
    assert(present(h, src.size(), dst.size()) == 0);
    src[off + (h - 1) * stride + pitch - 1] = 7;
    assert(present(h, src.size(), dst.size()) == 256 && dst.back() == 7);
    src[off] = 3;
    assert(!present(h, src.size() - 33, dst.size()) && !valid && dst.front() == 42);
    assert(!present(h, src.size(), dst.size() - 1) && dst.front() == 42);
    assert(!present(h, off - 1, dst.size()));
    assert(present(1, src.size(), dst.size()) == pitch && !valid);
    assert(present(h, src.size(), dst.size()) == dst.size() && valid);
    uint8_t line[260] = {}, output[264] = {}, cache[264] = {};
    valid = false;
    line[259] = 1;
    assert(presentRows(output, 264, 264, 65, 1, cache, valid, line, 260, 0, 260, 65, 1) == 260);
    line[259] = 2;
    assert(presentRows(output, 264, 264, 65, 1, cache, valid, line, 260, 0, 260, 65, 1) == 4);
    assert(output[259] == 2 && !output[260]);
    assert(presentRows(output, 264, 264, 65, 1, nullptr, valid, line, 260, 0, 260, 65, 1) == 260);
    assert(!valid);
}
