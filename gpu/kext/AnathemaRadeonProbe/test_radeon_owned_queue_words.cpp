#include "radeon_owned_queue_words.h"
#include <cassert>

using namespace anathema_radeon;

int main() {
    QueueWords p;
    // Straddle a 32-bit boundary so the high dword of the fence must update.
    const OwnedQueueWindow valid{0x1ffffffc0ull, 128};
    assert(build_owned_queue_words(valid, 0xace01234u, 19, p));
    const uint32_t expected[] = {0xc0033700, 0x00100500, 0xffffffc0, 1, 0xace01234,
                                 0xc0064900, 0x06603514, 0x20000000, 0, 2, 19, 0, 0};
    static_assert(sizeof(expected) == sizeof(p.words));
    for (unsigned i = 0; i < QueueWords::count; ++i)
        assert(p.words[i] == expected[i]);

    const OwnedQueueWindow bad[] = {{0, 128}, {1, 128}, {0x1000, 127},
                                    {UINT64_MAX - 63, 128}, {0x1000, UINT64_MAX}};
    for (auto window : bad) {
        assert(!build_owned_queue_words(window, 42, 1, p));
        for (auto word : p.words) assert(word == 0);
    }
    assert(!build_owned_queue_words(valid, 0, 1, p));
    assert(!build_owned_queue_words(valid, kProbeSentinel, 1, p));
    assert(!build_owned_queue_words(valid, 42, 0, p));
    assert(build_owned_queue_words({UINT64_MAX - 127, 128}, 42, UINT32_MAX, p));
}
