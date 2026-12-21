#ifndef ANATHEMA_RADEON_AQL_QUEUE_H
#define ANATHEMA_RADEON_AQL_QUEUE_H
#include "radeon_aql_pattern.h"

typedef struct {
    uint64_t read;
    uint64_t write;
    uint32_t slots;
} RadeonRingSnapshot;
typedef enum { RadeonSlotUnchanged, RadeonSlotReserved, RadeonSlotUncertain } RadeonSlotClaim;

typedef struct {
    void *context;
    // Calls are serialized and belong to one trusted queue; snapshot must read
    // the device consumer index with the transport's required visibility.
    bool (*snapshot)(void *, RadeonRingSnapshot *);
    bool (*stage_arguments)(void *, const uint8_t[8]);
    RadeonSlotClaim (*reserve)(void *, uint64_t index);
    bool (*write_invalid_body)(void *, uint32_t slot, const uint8_t[64]);
    bool (*sync_before_commit)(void *, uint32_t slot);
    // Commit writes whichever aligned header width the hardware requires.
    // True must include release ordering and device-visibility confirmation.
    bool (*commit_header_release)(void *, uint32_t slot, uint32_t header_setup);
    bool (*doorbell)(void *, uint64_t packet_index);
    // Legal only before commit. Must prove the slot remains invalid and roll
    // back the reservation before returning true.
    bool (*cancel_unpublished)(void *, uint64_t packet_index);
    void (*freeze_for_recovery)(void *);
} RadeonAqlRingOps;

static inline bool radeon_ring_slot(RadeonRingSnapshot s, uint32_t *slot)
{
    if (!slot || s.slots < 2 || s.slots > 4096 || (s.slots & (s.slots - 1)) ||
        s.write < s.read || s.write == UINT64_MAX || s.write - s.read >= s.slots)
        return false;
    *slot = (uint32_t)(s.write & (s.slots - 1));
    return true;
}

// Single-producer orchestration for a verified AQL transport, never a PM4 queue.
// Header commit is the boundary: even a failed doorbell cannot prove no work.
static inline RadeonSubmit radeon_publish_aql(const RadeonAqlRingOps *o, const RadeonAqlPattern *p)
{
    if (!o || !p || !o->snapshot || !o->stage_arguments || !o->reserve ||
        !o->write_invalid_body || !o->sync_before_commit || !o->commit_header_release ||
        !o->doorbell || !o->cancel_unpublished || !o->freeze_for_recovery ||
        p->staged[0] != 1 || p->staged[1] || p->staged[2] != 1 || p->staged[3] ||
        p->publish_header != 0x1502u) return RadeonNoWork;
    RadeonRingSnapshot s = {0};
    uint32_t slot = 0;
    if (!o->snapshot(o->context, &s) || !radeon_ring_slot(s, &slot) ||
        !o->stage_arguments(o->context, p->arg)) return RadeonNoWork;
    RadeonSlotClaim claim = o->reserve(o->context, s.write);
    if (claim == RadeonSlotUnchanged) return RadeonNoWork;
    if (claim != RadeonSlotReserved) {
        o->freeze_for_recovery(o->context);
        return RadeonMaybeQueued;
    }

    if (!o->write_invalid_body(o->context, slot, p->staged) ||
        !o->sync_before_commit(o->context, slot)) {
        if (o->cancel_unpublished(o->context, s.write)) return RadeonNoWork;
        o->freeze_for_recovery(o->context);
        return RadeonMaybeQueued;
    }
    const uint32_t header_setup = (uint32_t)p->publish_header | ((uint32_t)p->staged[2] << 16);
    if (!o->commit_header_release(o->context, slot, header_setup) ||
        !o->doorbell(o->context, s.write)) {
        o->freeze_for_recovery(o->context);
        return RadeonMaybeQueued;
    }
    return RadeonQueued;
}
#endif
