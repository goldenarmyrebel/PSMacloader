#include "radeon_aql_coherent_ring.h"
#include <assert.h>
#include <string.h>

static uint64_t last = UINT64_MAX;
static bool notify(void *ctx, uint64_t ticket)
{
    RadeonCoherentRing *q = ctx;
    assert(atomic_load(q->producer) == ticket + 1);
    assert(atomic_load(&q->slots[ticket % q->count].header_setup) == 0x11502);
    last = ticket;
    return ticket != 10;
}

int main(void)
{
    RadeonPatternResources r={{0x20000,0x3000},{0x50000,8},{0x60000,1024},0x20540,42};
    RadeonAqlPattern p;
    assert(radeon_stage_aql_pattern(r, &p));
    RadeonAqlCoherentSlot slots[2];
    for (unsigned i=0; i<2; ++i) radeon_aql_init_quiescent_slot(&slots[i]);
    _Atomic(uint64_t) read=6, write=8;
    RadeonCoherentRing q={slots,2,&read,&write,NULL,notify,false};
    q.context=&q;
    uint8_t args[8]={0};
    assert(radeon_enqueue_coherent(&q,r,args,8)==RadeonNoWork);
    assert(write==8 && last==UINT64_MAX);
    read=8;
    assert(radeon_enqueue_coherent(&q,r,args,7)==RadeonNoWork);
    assert(radeon_enqueue_coherent(&q,r,args,8)==RadeonQueued);
    assert(last==8 && !memcmp(args,p.arg,8) && !memcmp(slots[0].body,p.staged+4,60));
    // Simulate completed dispatches, then an index advance without invalidation.
    read=9;
    assert(radeon_enqueue_coherent(&q,r,args,8)==RadeonQueued);
    read=10;
    assert(radeon_enqueue_coherent(&q,r,args,8)==RadeonNoWork && last==9);
    atomic_store(&slots[0].header_setup,1);
    assert(radeon_enqueue_coherent(&q,r,args,8)==RadeonMaybeQueued);
    assert(last==10 && q.frozen && write==11);
    atomic_store(&slots[1].header_setup,1);
    assert(radeon_enqueue_coherent(&q,r,args,8)==RadeonNoWork && write==11);
}
