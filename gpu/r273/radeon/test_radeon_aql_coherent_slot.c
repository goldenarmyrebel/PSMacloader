#include "radeon_aql_coherent_slot.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>

static RadeonAqlCoherentSlot slot;
static RadeonAqlPattern p;
static void *consumer(void *unused)
{
    (void)unused;
    for (unsigned i=0; i<10000000; ++i) {
        const uint32_t header=atomic_load_explicit(&slot.header_setup,memory_order_acquire);
        if (header==0x11502u) {
            for (unsigned j=0; j<60; ++j) assert(slot.body[j]==p.staged[j+4]);
            return 0;
        }
        assert((header & 255u)==1u);
        if (!(i % 64u)) sched_yield();
    }
    assert(!"published header was not observed");
    return 0;
}
int main(void)
{
    RadeonPatternResources r={{0x20000,0x3000},{0x50000,8},{0x60000,1024},0x20540,42};
    assert(radeon_stage_aql_pattern(r,&p));
    radeon_aql_init_quiescent_slot(&slot);
    pthread_t worker;
    assert(!pthread_create(&worker,0,consumer,0));
    assert(radeon_aql_write_coherent_body(&slot,p.staged));
    assert(atomic_load_explicit(&slot.header_setup,memory_order_relaxed)==1u);
    assert(!radeon_aql_commit_coherent_slot(&slot,0x1502u));
    assert(radeon_aql_commit_coherent_slot(&slot,0x11502u));
    assert(!pthread_join(worker,0));
    assert(!radeon_aql_write_coherent_body(&slot,p.staged));
    assert(!radeon_aql_commit_coherent_slot(&slot,0x11502u));
}
