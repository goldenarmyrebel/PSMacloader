#ifndef ANATHEMA_RADEON_AQL_COHERENT_RING_H
#define ANATHEMA_RADEON_AQL_COHERENT_RING_H
#include "radeon_aql_coherent_slot.h"
#include "radeon_aql_queue.h"

// Serialized single producer, coherent little-endian RAM only. The platform
// owns ring mappings, per-dispatch arguments, signal and doorbell ordering.
// A consumed packet does not imply its kernel has finished using arguments.
typedef struct {
    RadeonAqlCoherentSlot *slots;
    uint32_t count;
    const _Atomic(uint64_t) *consumer;
    _Atomic(uint64_t) *producer;
    void *context;
    bool (*notify)(void *, uint64_t);
    bool frozen;
} RadeonCoherentRing;

static inline RadeonSubmit radeon_enqueue_coherent(RadeonCoherentRing *q,
    RadeonPatternResources resources, uint8_t *owned_args, size_t capacity)
{
    RadeonAqlPattern packet;
    if (!q || q->frozen || !q->slots || !q->consumer || !q->producer ||
        q->producer == q->consumer || !q->notify || !owned_args || capacity < 8 ||
        !atomic_is_lock_free(q->producer) || !atomic_is_lock_free(q->consumer) ||
        !radeon_stage_aql_pattern(resources, &packet)) return RadeonNoWork;
    RadeonRingSnapshot s = {
        atomic_load_explicit(q->consumer, memory_order_acquire),
        atomic_load_explicit(q->producer, memory_order_acquire), q->count
    };
    uint32_t index;
    if (!radeon_ring_slot(s, &index)) return RadeonNoWork;
    RadeonAqlCoherentSlot *slot = &q->slots[index];
    if (!radeon_aql_write_coherent_body(slot, packet.staged)) return RadeonNoWork;
    for (unsigned i = 0; i < 8; ++i) owned_args[i] = packet.arg[i];
    // A consumer can see an advanced write index before the packet is ready.
    // Only the release store of the valid header publishes its contents.
    atomic_store_explicit(q->producer, s.write + 1, memory_order_release);
    uint32_t header = packet.publish_header | ((uint32_t)packet.staged[2] << 16);
    if (!radeon_aql_commit_coherent_slot(slot, header) || !q->notify(q->context, s.write)) {
        q->frozen = true;
        return RadeonMaybeQueued;
    }
    return RadeonQueued;
}
#endif
