#ifndef ANATHEMA_RADEON_AQL_COHERENT_SLOT_H
#define ANATHEMA_RADEON_AQL_COHERENT_SLOT_H
#include <stdatomic.h>
#include "radeon_aql_pattern.h"

// The CPU representation of one slot in a verified little-endian coherent
// command ring. Only use for coherent RAM, not MMIO or unsynchronized bounce
// storage. Acquire/release ordering is separate from doorbell/MMIO barriers.
typedef struct {
    _Alignas(64) _Atomic(uint32_t) header_setup;
    uint8_t body[60];
} RadeonAqlCoherentSlot;
_Static_assert(sizeof(RadeonAqlCoherentSlot) == 64, "AQL slot must be 64 bytes");
_Static_assert(offsetof(RadeonAqlCoherentSlot, body) == 4, "AQL header/setup must be 32-bit");

static inline void radeon_aql_init_quiescent_slot(RadeonAqlCoherentSlot *slot)
{
    // Only permitted when the owned queue is not running.
    for (unsigned i = 0; i < 60; ++i) slot->body[i] = 0;
    atomic_init(&slot->header_setup, 1u);
}

static inline bool radeon_aql_write_coherent_body(RadeonAqlCoherentSlot *slot,
                                                  const uint8_t packet[64])
{
    if (!slot || !packet || packet[0] != 1 || packet[1] || packet[2] != 1 || packet[3] ||
        !atomic_is_lock_free(&slot->header_setup) ||
        (atomic_load_explicit(&slot->header_setup, memory_order_acquire) & 0xffu) != 1u)
        return false;
    // Reservation and the prior read-index check guarantee exclusive access.
    for (unsigned i = 0; i < 60; ++i) slot->body[i] = packet[i + 4];
    return true;
}

static inline bool radeon_aql_commit_coherent_slot(RadeonAqlCoherentSlot *slot,
                                                    uint32_t header_setup)
{
    if (!slot || header_setup != 0x11502u || !atomic_is_lock_free(&slot->header_setup) ||
        (atomic_load_explicit(&slot->header_setup, memory_order_acquire) & 0xffu) != 1u)
        return false;
    atomic_store_explicit(&slot->header_setup, header_setup, memory_order_release);
    return true;
}
#endif
