#include "radeon_aql_transport.h"
#include <assert.h>
#include <stdio.h>
#ifndef PATTERN_DESCRIPTOR_OFFSET
#define PATTERN_DESCRIPTOR_OFFSET 0x540u
#endif
#ifndef PATTERN_CODE_BYTES
#define PATTERN_CODE_BYTES 0x3000u
#endif

typedef struct {
    const uint8_t *image;
    bool allocate, failed_ticket, invalid_mapping, completes, corrupt, stale, drains, missing_ticket;
    RadeonSubmit submit;
    unsigned published, freed, retained, drained;
} Simulation;

static uint64_t read_le(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= (uint64_t)p[i] << (i * 8);
    return v;
}
static bool identify(void *ctx, RadeonComputeIdentity *out)
{
    (void)ctx;
    *out = (RadeonComputeIdentity){{0x1002,0x150e,0x1043,0x1df3},1150,0xc4};
    return true;
}
static bool allocate_pattern(void *c, RadeonPatternResources *r, uint64_t *ticket)
{
    Simulation *s=c;
    if (!s->allocate) {
        if (s->failed_ticket) *ticket = 7;
        return false;
    }
    *ticket = s->missing_ticket ? 0 : 7;
    *r = (RadeonPatternResources){{0x20000,PATTERN_CODE_BYTES},{0x50000,8},
                                  {0x60000,1024},(0x20000u+PATTERN_DESCRIPTOR_OFFSET),42};
    if (s->invalid_mapping) r->readback.gpu_va = r->kernarg.gpu_va;
    return true;
}
static RadeonSubmit publish(void *c, uint64_t ticket, const RadeonAqlPattern *p)
{
    Simulation *s=c;
    assert(ticket==7 && read_le(p->staged,2)==1 && p->publish_header==0x1502);
    assert(read_le(p->staged+2,2)==1 && read_le(p->staged+4,2)==64);
    assert(read_le(p->staged+12,4)==256 && read_le(p->staged+24,8)==0);
    assert(read_le(p->staged+32,8)==(0x20000u+PATTERN_DESCRIPTOR_OFFSET) && read_le(p->staged+40,8)==0x50000);
    assert(read_le(p->staged+48,8)==0 && read_le(p->staged+56,8)==42);
    assert(read_le(p->arg,8)==0x60000);
    if (s->image) {
        const uint64_t kd = read_le(p->staged+32, 8) - 0x20000u;
        assert(kd <= PATTERN_CODE_BYTES - 64);
        assert(read_le(s->image+kd+8, 4)==8); // kernarg size from the real descriptor
        const uint64_t entry = kd + read_le(s->image+kd+16, 8);
        assert(entry < PATTERN_CODE_BYTES && !(entry & 255u));
        assert(read_le(s->image+entry, 4) != 0);
    }
    ++s->published;
    return s->submit;
}
static bool complete(void *c, uint64_t ticket, RadeonPatternCompletion *r)
{
    Simulation *s=c;
    if (!s->completes) return false;
    r->ticket=s->stale ? ticket+1 : ticket;
    r->gpu_start=10; r->gpu_end=20;
    // CPU stand-in: tests transport and validation only, never GPU execution.
    for (uint32_t i=0; i<RADEON_PATTERN_WORDS; ++i) r->words[i]=probe_expected(i);
    if (s->corrupt) r->words[23]^=1;
    return true;
}
static bool drain(void *c, uint64_t t)
{
    Simulation *s=c; assert(t==7); ++s->drained; return s->drains;
}
static void release(void *c, uint64_t t)
{
    Simulation *s=c; assert(t==7); ++s->freed;
}
static void retain(void *c, uint64_t t)
{
    Simulation *s=c; assert(t==(s->missing_ticket ? 0 : 7)); ++s->retained;
}
int main(int argc, char **argv)
{
    static uint8_t real_image[PATTERN_CODE_BYTES];
    const uint8_t *image = NULL;
    if (argc == 2) {
        FILE *f = fopen(argv[1], "rb");
        assert(f);
        assert(fread(real_image, 1, sizeof(real_image), f) == sizeof(real_image));
        assert(fgetc(f) == EOF && !ferror(f));
        assert(fclose(f) == 0);
        image = real_image;
    }
    Simulation s={.image=image,.allocate=true,.completes=true,.drains=true,.submit=RadeonQueued};
    RadeonAqlPlatform p={&s,identify,allocate_pattern,publish,complete,drain,release,retain};
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeOK && s.published==1 && s.freed==1);
    s.corrupt=true;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeBadReadback && s.freed==2);
    s.corrupt=false; s.invalid_mapping=true;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeRejected && s.published==2 && s.freed==3);
    s.invalid_mapping=false; s.stale=true; s.drains=false;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeRetained && s.drained==1 && s.retained==1);
    s.stale=false; s.submit=RadeonMaybeQueued;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeRetained && s.drained==2 && s.retained==2);
    s.drains=true;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeTimedOut && s.drained==3 && s.freed==4);
    s.missing_ticket=true;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeRetained && s.retained==3);
    s.missing_ticket=false; s.allocate=false;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeRejected && s.published==5 && s.freed==4);
    s.failed_ticket=true; s.drains=false;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeRetained && s.drained==4 &&
           s.retained==4 && s.freed==4 && s.published==5);
    s.drains=true;
    assert(radeon_run_aql_pattern(&p)==RadeonBridgeTimedOut && s.drained==5 &&
           s.retained==4 && s.freed==5 && s.published==5);
    RadeonAqlPattern invalid;
    const RadeonPatternResources bad={{0x10000,4096},{0x20000,8},{UINT64_MAX-3,1024},0x10000,1};
    assert(!radeon_stage_aql_pattern(bad,&invalid) && invalid.staged[0]==1 && !invalid.publish_header);
}
