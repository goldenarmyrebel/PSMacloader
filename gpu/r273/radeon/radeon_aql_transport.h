#ifndef ANATHEMA_RADEON_AQL_TRANSPORT_H
#define ANATHEMA_RADEON_AQL_TRANSPORT_H
#include "radeon_aql_pattern.h"

// A kernel-facing adapter for the fixed trusted shader only. Platform owns
// the verified code object, DMA mappings, R/W permissions, and real GPU signal.
// An AQL backend is separate from the earlier PM4 scratch writer.
typedef struct {
    void *context;
    bool (*identify)(void *, RadeonComputeIdentity *);
    bool (*allocate_pattern)(void *, RadeonPatternResources *, uint64_t *);
    RadeonSubmit (*publish_pattern)(void *, uint64_t, const RadeonAqlPattern *);
    bool (*wait_bounded)(void *, uint64_t, RadeonPatternCompletion *);
    bool (*abort_and_drain_bounded)(void *, uint64_t);
    void (*release)(void *, uint64_t);
    void (*retain_pending_reset)(void *, uint64_t);
} RadeonAqlPlatform;

static inline bool raql_identify(void *ctx, RadeonComputeIdentity *out)
{
    const RadeonAqlPlatform *p = ctx;
    return p->identify(p->context, out);
}

static inline RadeonSubmit raql_submit(void *ctx, uint64_t *ticket)
{
    const RadeonAqlPlatform *p = ctx;
    RadeonPatternResources r = {0};
    *ticket = 0;
    // Failed allocation normally reclaims every partial resource and
    // returns ticket zero. A provider returning a ticket with failure
    // leaves ownership uncertain; let the bridge drain or quarantine it.
    if (!p->allocate_pattern(p->context, &r, ticket))
        return *ticket ? RadeonMaybeQueued : RadeonNoWork;
    if (!*ticket) return RadeonMaybeQueued;

    RadeonAqlPattern packet;
    RadeonSubmit result = radeon_stage_aql_pattern(r, &packet)
        ? p->publish_pattern(p->context, *ticket, &packet) : RadeonNoWork;
    if (result == RadeonNoWork) {
        p->release(p->context, *ticket); // no device publication happened
        *ticket = 0;
    }
    return result;
}

static inline bool raql_wait(void *ctx, uint64_t ticket, RadeonPatternCompletion *out)
{
    const RadeonAqlPlatform *p = ctx;
    return p->wait_bounded(p->context, ticket, out);
}
static inline bool raql_abort(void *ctx, uint64_t ticket)
{
    const RadeonAqlPlatform *p = ctx;
    return p->abort_and_drain_bounded(p->context, ticket);
}
static inline void raql_release(void *ctx, uint64_t ticket)
{
    const RadeonAqlPlatform *p = ctx;
    p->release(p->context, ticket);
}
static inline void raql_retain(void *ctx, uint64_t ticket)
{
    const RadeonAqlPlatform *p = ctx;
    p->retain_pending_reset(p->context, ticket);
}
static inline RadeonBridgeResult radeon_run_aql_pattern(const RadeonAqlPlatform *p)
{
    if (!p || !p->identify || !p->allocate_pattern || !p->publish_pattern ||
        !p->wait_bounded || !p->abort_and_drain_bounded || !p->release ||
        !p->retain_pending_reset) return RadeonBridgeBadTransport;
    RadeonComputeTransport t = {(void *)p, raql_identify, raql_submit,
                                 raql_wait, raql_abort, raql_release, raql_retain};
    return radeon_run_pattern(&t);
}
#endif
