#ifndef ANATHEMA_RADEON_COMPUTE_BRIDGE_H
#define ANATHEMA_RADEON_COMPUTE_BRIDGE_H
#include "radeon880m_probe_core.h"

enum { RADEON_PATTERN_WORDS = 256, RADEON_PATTERN_THREADS = 64 };
typedef enum {
    RadeonBridgeOK, RadeonBridgeBadTransport, RadeonBridgeWrongDevice,
    RadeonBridgeRejected, RadeonBridgeTimedOut, RadeonBridgeRetained,
    RadeonBridgeInvalidCompletion, RadeonBridgeBadReadback
} RadeonBridgeResult;
typedef enum { RadeonNoWork, RadeonQueued, RadeonMaybeQueued } RadeonSubmit;

typedef struct {
    PciId pci;
    uint16_t gfx_ip; /* 1150 denotes gfx1150 */
    uint8_t revision;
} RadeonComputeIdentity;

typedef struct {
    uint64_t ticket, gpu_start, gpu_end;
    uint32_t words[RADEON_PATTERN_WORDS];
} RadeonPatternCompletion;

// Provider owns shader artifact selection, private memory, fence, and resource
// lifetimes. No adapter accepts user pointers as DMA addresses or arbitrary packets.
// Before wait() reports success, it must establish quiescence for this ticket and
// synchronize the returned readback. An unproven timeout must retain GPU resources.
typedef struct {
    void *context;
    bool (*identify)(void *context, RadeonComputeIdentity *out);
    RadeonSubmit (*submit_builtin_pattern)(void *context, uint64_t *ticket);
    bool (*wait_bounded)(void *context, uint64_t ticket, RadeonPatternCompletion *out);
    bool (*abort_and_drain_bounded)(void *context, uint64_t ticket);
    void (*release)(void *context, uint64_t ticket);
    void (*retain_pending_reset)(void *context, uint64_t ticket);
} RadeonComputeTransport;

// Single fixed workload for backend bring-up. This is not a Metal device or
// MSL compiler. A later platform provider must perform actual GPU submission.
static inline RadeonBridgeResult radeon_run_pattern(const RadeonComputeTransport *t)
{
    if (!t || !t->identify || !t->submit_builtin_pattern || !t->wait_bounded ||
        !t->abort_and_drain_bounded || !t->release || !t->retain_pending_reset)
        return RadeonBridgeBadTransport;
    RadeonComputeIdentity id = {0};
    if (!t->identify(t->context, &id) || !zenbook(id.pci) ||
        id.gfx_ip != 1150 || id.revision != 0xc4)
        return RadeonBridgeWrongDevice;

    uint64_t ticket = 0;
    RadeonSubmit submitted = t->submit_builtin_pattern(t->context, &ticket);
    // Clean refusal has no outstanding allocation. A contradictory
    // nonzero ticket still needs an explicit drain or reset quarantine.
    if (submitted == RadeonNoWork && !ticket) return RadeonBridgeRejected;
    // A zero ticket still gives the backend a way to quarantine the unknown
    // submission (the contract assigns zero to the whole experimental queue).
    if (!ticket) {
        t->retain_pending_reset(t->context, 0);
        return RadeonBridgeRetained;
    }
    RadeonPatternCompletion result = {0};
    if (submitted != RadeonQueued || !t->wait_bounded(t->context, ticket, &result)) {
        if (!t->abort_and_drain_bounded(t->context, ticket)) {
            t->retain_pending_reset(t->context, ticket);
            return RadeonBridgeRetained;
        }
        t->release(t->context, ticket);
        return RadeonBridgeTimedOut;
    }
    // A stale completion does not prove that this allocation is idle.
    if (result.ticket != ticket) {
        if (!t->abort_and_drain_bounded(t->context, ticket)) {
            t->retain_pending_reset(t->context, ticket);
            return RadeonBridgeRetained;
        }
        t->release(t->context, ticket);
        return RadeonBridgeInvalidCompletion;
    }
    RadeonBridgeResult verdict = RadeonBridgeOK;
    if (!result.gpu_start || result.gpu_end <= result.gpu_start)
        verdict = RadeonBridgeInvalidCompletion;
    else if (first_bad_word(result.words, RADEON_PATTERN_WORDS) != RADEON_PATTERN_WORDS)
        verdict = RadeonBridgeBadReadback;
    t->release(t->context, ticket);
    return verdict;
}
#endif
