#pragma once
#include <stdint.h>

namespace anathema_radeon {

// Internal-only. The eventual kernel adapter must construct this from its own
// mapped allocation, not an imported address, user pointer, or caller buffer.
struct OwnedQueueWindow {
    uint64_t gpu_base;
    uint64_t bytes;
};
struct QueueWords {
    static constexpr uint32_t count = 13;
    uint32_t words[count]{};
};

constexpr uint64_t kProbeStride = 64;
constexpr uint64_t kProbeBytes = 2 * kProbeStride;
constexpr uint32_t kProbeSentinel = 0xbad0faceu;

constexpr uint32_t packet3(uint32_t opcode, uint32_t payload_words) {
    return (3u << 30) | ((payload_words - 1u) << 16) | (opcode << 8);
}

// The fixed job writes exactly two words in distinct slots in the same owned
// mapping. No registers, interrupts, raw command buffers or imported addresses.
// GC11 packet fields checked against Linux amdgpu gfx_v11_0.c and nvd.h.
// This encodes dwords only: ownership, GART, cache sync, ring padding/doorbell,
// polling, reset and quarantine are the responsibilities of a native adapter.
inline bool build_owned_queue_words(OwnedQueueWindow range, uint32_t challenge,
                                    uint32_t sequence, QueueWords &out) {
    out = {};
    if (!range.gpu_base || range.gpu_base % kProbeStride ||
        range.bytes < kProbeBytes || range.bytes - 1 > UINT64_MAX - range.gpu_base ||
        !challenge || challenge == kProbeSentinel || !sequence)
        return false;

    const uint64_t fence = range.gpu_base + kProbeStride;
    constexpr uint32_t direct_memory_confirmed = (5u << 8) | (1u << 20);
    constexpr uint32_t release_event = 0x14u | (5u << 8) | (1u << 12) |
                                      (1u << 13) | (1u << 21) | (1u << 22) | (3u << 25);
    constexpr uint32_t write_low32_no_irq = 1u << 29;
    out = {{
        packet3(0x37, 4), direct_memory_confirmed,
        static_cast<uint32_t>(range.gpu_base), static_cast<uint32_t>(range.gpu_base >> 32),
        challenge,
        packet3(0x49, 7), release_event, write_low32_no_irq,
        static_cast<uint32_t>(fence), static_cast<uint32_t>(fence >> 32),
        sequence, 0, 0
    }};
    return true;
}

} // namespace anathema_radeon
