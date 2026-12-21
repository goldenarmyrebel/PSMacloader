#ifndef ANATHEMA_RADEON_AQL_PATTERN_H
#define ANATHEMA_RADEON_AQL_PATTERN_H
#include "radeon_compute_bridge.h"

typedef struct { uint64_t gpu_va, bytes; } RadeonGpuSpan;
typedef struct {
    RadeonGpuSpan code, kernarg, readback;
    uint64_t descriptor_va;
    uint64_t signal; /* opaque handle created by this queue backend */
} RadeonPatternResources;
typedef struct {
    uint8_t staged[64]; /* AQL header remains invalid until publish */
    uint16_t publish_header;
    uint8_t arg[8];
} RadeonAqlPattern;

static inline bool radeon_span_valid(RadeonGpuSpan s, uint64_t need, uint64_t align)
{
    const uint64_t limit = UINT64_C(1) << 48;
    return s.gpu_va && s.gpu_va < limit && !(s.gpu_va & (align - 1)) &&
           s.bytes >= need && s.bytes <= limit - s.gpu_va;
}

static inline bool radeon_spans_overlap(RadeonGpuSpan a, RadeonGpuSpan b)
{
    return a.gpu_va < b.gpu_va + b.bytes && b.gpu_va < a.gpu_va + a.bytes;
}

static inline void radeon_put_le(uint8_t *dst, uint64_t val, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) dst[i] = (uint8_t)(val >> (8 * i));
}

// 64-byte HSA AQL kernel dispatch layout; not a PM4 packet. The backend must
// first own an AQL-capable queue and GPU mappings for every resource. It must
// make the body and kernarg visible before atomically publishing the header,
// then ring the doorbell. Never use on the existing scratch PM4 queue.
static inline bool radeon_stage_aql_pattern(RadeonPatternResources r, RadeonAqlPattern *p)
{
    if (!p) return false;
    *p = (RadeonAqlPattern){0};
    p->staged[0] = 1; /* HSA_PACKET_TYPE_INVALID */
    if (!r.signal || !radeon_span_valid(r.code, 64, 64) ||
        !radeon_span_valid(r.kernarg, 8, 16) ||
        !radeon_span_valid(r.readback, RADEON_PATTERN_WORDS * 4, 4) ||
        (r.descriptor_va & 63) || r.descriptor_va < r.code.gpu_va ||
        r.descriptor_va - r.code.gpu_va > r.code.bytes - 64 ||
        radeon_spans_overlap(r.code, r.kernarg) ||
        radeon_spans_overlap(r.code, r.readback) ||
        radeon_spans_overlap(r.kernarg, r.readback)) return false;
    p->publish_header = 2u | (1u << 8) | (2u << 9) | (2u << 11);
    radeon_put_le(p->staged + 2, 1, 2); /* one dimension */
    radeon_put_le(p->staged + 4, RADEON_PATTERN_THREADS, 2);
    radeon_put_le(p->staged + 6, 1, 2);
    radeon_put_le(p->staged + 8, 1, 2);
    radeon_put_le(p->staged + 12, RADEON_PATTERN_WORDS, 4);
    radeon_put_le(p->staged + 16, 1, 4);
    radeon_put_le(p->staged + 20, 1, 4);
    radeon_put_le(p->staged + 32, r.descriptor_va, 8);
    radeon_put_le(p->staged + 40, r.kernarg.gpu_va, 8);
    radeon_put_le(p->staged + 56, r.signal, 8);
    radeon_put_le(p->arg, r.readback.gpu_va, 8);
    return true;
}
#endif
