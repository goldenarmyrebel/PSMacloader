#include "radeon_compute_bridge.h"
#include <assert.h>

struct mock {
    RadeonComputeIdentity id;
    RadeonSubmit result;
    uint64_t ticket;
    unsigned waits, releases, retained, aborts;
    bool done, drained, bad_value, stale_ticket, bad_time;
};
static bool identify(void *p, RadeonComputeIdentity *out) {
    *out = ((struct mock *)p)->id;
    return true;
}
static RadeonSubmit submit(void *p, uint64_t *ticket) {
    struct mock *m=p; *ticket=m->ticket; return m->result;
}
static bool wait(void *p, uint64_t ticket, RadeonPatternCompletion *r) {
    struct mock *m=p; ++m->waits;
    if (!m->done) return false;
    r->ticket=m->stale_ticket ? ticket+1 : ticket;
    r->gpu_start=10; r->gpu_end=m->bad_time ? 10 : 11;
    for (uint32_t i=0; i<RADEON_PATTERN_WORDS; ++i) r->words[i]=probe_expected(i);
    if (m->bad_value) r->words[255]^=1u;
    return true;
}
static bool drain(void *p, uint64_t ticket) {
    struct mock *m=p; assert(ticket==m->ticket); ++m->aborts; return m->drained;
}
static void release(void *p, uint64_t ticket) {
    struct mock *m=p; assert(ticket==m->ticket && ticket); ++m->releases;
}
static void retain(void *p, uint64_t ticket) {
    struct mock *m=p; assert(ticket==m->ticket); ++m->retained;
}
int main(void) {
    struct mock m={.id={{0x1002,0x150e,0x1043,0x1df3},1150,0xc4},
                   .result=RadeonQueued,.ticket=1,.done=true,.drained=true};
    RadeonComputeTransport t={&m,identify,submit,wait,drain,release,retain};
    assert(radeon_run_pattern(0)==RadeonBridgeBadTransport);
    m.id.revision=0;
    assert(radeon_run_pattern(&t)==RadeonBridgeWrongDevice && !m.waits);
    m.id.revision=0xc4;
    assert(radeon_run_pattern(&t)==RadeonBridgeOK && m.releases==1);
    m.stale_ticket=true;
    assert(radeon_run_pattern(&t)==RadeonBridgeInvalidCompletion && m.releases==2 && m.aborts==1);
    m.stale_ticket=false; m.bad_time=true;
    assert(radeon_run_pattern(&t)==RadeonBridgeInvalidCompletion);
    m.bad_time=false; m.bad_value=true;
    assert(radeon_run_pattern(&t)==RadeonBridgeBadReadback);
    m.result=RadeonNoWork; m.ticket=0;
    assert(radeon_run_pattern(&t)==RadeonBridgeRejected && m.waits==4);
    m.ticket=1; m.result=RadeonMaybeQueued;
    assert(radeon_run_pattern(&t)==RadeonBridgeTimedOut && m.waits==4 && m.aborts==2);
    m.result=RadeonQueued; m.done=false; m.drained=false;
    assert(radeon_run_pattern(&t)==RadeonBridgeRetained && m.retained==1);
    m.ticket=0;
    assert(radeon_run_pattern(&t)==RadeonBridgeRetained && m.aborts==3 && m.retained==2);
    m.ticket=2; m.result=RadeonNoWork;
    assert(radeon_run_pattern(&t)==RadeonBridgeRetained && m.aborts==4 &&
           m.retained==3 && m.releases==5 && m.waits==5);
    m.drained=true;
    assert(radeon_run_pattern(&t)==RadeonBridgeTimedOut && m.aborts==5 &&
           m.retained==3 && m.releases==6 && m.waits==5);
}
