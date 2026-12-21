#include "radeon_aql_queue.h"
#include <assert.h>
#include <string.h>
struct fake {
    char trace[20];
    size_t next;
    RadeonRingSnapshot ring;
    RadeonSlotClaim claim;
    char fail;
    bool can_cancel;
};
static bool step(struct fake *f, char c) {
    assert(f->next < sizeof(f->trace)-1);
    f->trace[f->next++]=c;
    return c!=f->fail;
}
static bool snapshot(void *c, RadeonRingSnapshot *s) {
    struct fake *f=c; *s=f->ring; return step(f,'s');
}
static bool args(void *c, const uint8_t arg[8]) {
    assert(arg[2]==6); return step(c,'a');
}
static RadeonSlotClaim reserve(void *c,uint64_t i) {
    struct fake *f=c; assert(i==f->ring.write); step(f,'r'); return f->claim;
}
static bool body(void *c,uint32_t slot,const uint8_t bytes[64]) {
    assert(slot==0 && bytes[0]==1 && bytes[2]==1); return step(c,'b');
}
static bool sync(void *c,uint32_t slot) { assert(slot==0); return step(c,'v'); }
static bool commit(void *c,uint32_t slot,uint32_t header) {
    assert(slot==0 && header==0x11502u); return step(c,'c');
}
static bool ring(void *c,uint64_t i) { assert(i==8); return step(c,'d'); }
static bool cancel(void *c,uint64_t i) {
    struct fake *f=c; assert(i==8); step(f,'x'); return f->can_cancel;
}
static void freeze(void *c) { step(c,'f'); }
int main(void) {
    RadeonPatternResources r={{0x20000,0x3000},{0x50000,8},{0x60000,1024},0x20540,42};
    RadeonAqlPattern p;
    assert(radeon_stage_aql_pattern(r,&p));
    const struct fake initial={.ring={7,8,4},.claim=RadeonSlotReserved,.can_cancel=true};
    struct fake f=initial;
    RadeonAqlRingOps ops={&f,snapshot,args,reserve,body,sync,commit,ring,cancel,freeze};
    assert(radeon_publish_aql(&ops,&p)==RadeonQueued && !strcmp(f.trace,"sarbvcd"));
    f=initial; f.ring.read=4;
    assert(radeon_publish_aql(&ops,&p)==RadeonNoWork && !strcmp(f.trace,"s"));
    f=initial; f.ring.write=UINT64_MAX; f.ring.read=UINT64_MAX-1;
    assert(radeon_publish_aql(&ops,&p)==RadeonNoWork && !strcmp(f.trace,"s"));
    f=initial; f.claim=RadeonSlotUnchanged;
    assert(radeon_publish_aql(&ops,&p)==RadeonNoWork && !strcmp(f.trace,"sar"));
    f=initial; f.claim=RadeonSlotUncertain;
    assert(radeon_publish_aql(&ops,&p)==RadeonMaybeQueued && !strcmp(f.trace,"sarf"));
    f=initial; f.fail='b';
    assert(radeon_publish_aql(&ops,&p)==RadeonNoWork && !strcmp(f.trace,"sarbx"));
    f=initial; f.fail='v';f.can_cancel=false;
    assert(radeon_publish_aql(&ops,&p)==RadeonMaybeQueued && !strcmp(f.trace,"sarbvxf"));
    f=initial; f.fail='c';
    assert(radeon_publish_aql(&ops,&p)==RadeonMaybeQueued && !strcmp(f.trace,"sarbvcf"));
    f=initial; f.fail='d';
    assert(radeon_publish_aql(&ops,&p)==RadeonMaybeQueued && !strcmp(f.trace,"sarbvcdf"));
    f=initial; p.staged[0]=2;
    assert(radeon_publish_aql(&ops,&p)==RadeonNoWork && !f.next);
}
