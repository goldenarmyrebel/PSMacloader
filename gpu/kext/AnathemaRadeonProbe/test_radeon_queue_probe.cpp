#include "radeon_queue_probe.h"
#include <cassert>
using namespace anathema_radeon;

struct Mock {
    struct Scratch { unsigned word{}; };
    bool enabled=true, should_alloc=true, done=true, writes=true, drained=true, can_read=true;
    unsigned allocated=0, submits=0, waits=0, releases=0, quarantines=0, aborts=0;
    SubmitStatus result=SubmitStatus::Queued;
    bool ready() { return enabled; }
    bool alloc_word(Scratch &s, unsigned sentinel) {
        if (!should_alloc) return false;
        ++allocated; s.word=sentinel; return true;
    }
    SubmitStatus submit_owned_word(Scratch &s, unsigned n) {
        ++submits;
        if (result==SubmitStatus::Queued && writes) s.word=n;
        return result;
    }
    bool wait_complete(Scratch &) { ++waits; return done; }
    bool abort_and_drain(Scratch &) { ++aborts; return drained; }
    bool read_visible_word(Scratch &s, unsigned &n) { if (!can_read) return false; n=s.word; return true; }
    void release(Scratch &) { ++releases; }
    void quarantine(Scratch &) { ++quarantines; }
};

int main() {
    constexpr PciIdentity zen{0x1002,0x150e,0x1043,0x1df3,0xc4,0x038000};
    constexpr PciIdentity other{0x1002,0x150e,0x1043,0x1234,0xc4,0x038000};
    constexpr PciIdentity ordinary_vga{0x1002,0x150e,0x1043,0x1df3,0xc4,0x030000};
    assert(!exact_zenbook(ordinary_vga)); // This Zenbook reports 038000, not VGA 030000.
    Mock m;
    assert(verify_owned_queue(m,other,1)==QueueProbe::WrongDevice && !m.allocated);
    assert(verify_owned_queue(m,zen,0xbad0faceu)==QueueProbe::BadChallenge && !m.allocated);
    m.enabled=false;
    assert(verify_owned_queue(m,zen,1)==QueueProbe::NotReady && !m.allocated);
    m.enabled=true; m.should_alloc=false;
    assert(verify_owned_queue(m,zen,1)==QueueProbe::AllocationFailed && !m.submits);
    m=Mock{};
    assert(verify_owned_queue(m,zen,0x12345678u)==QueueProbe::Passed && m.releases==1);
    m=Mock{}; m.writes=false;
    assert(verify_owned_queue(m,zen,2)==QueueProbe::WrongReadback && m.releases==1);
    m=Mock{}; m.can_read=false;
    assert(verify_owned_queue(m,zen,2)==QueueProbe::WrongReadback && m.releases==1);
    m=Mock{}; m.result=SubmitStatus::NoWorkQueued;
    assert(verify_owned_queue(m,zen,2)==QueueProbe::SubmissionRejected && !m.waits && m.releases==1);
    m=Mock{}; m.done=false; m.drained=false;
    assert(verify_owned_queue(m,zen,2)==QueueProbe::CompletionUncertain);
    assert(m.aborts==1 && m.quarantines==1 && !m.releases);
    m=Mock{}; m.done=false;
    assert(verify_owned_queue(m,zen,2)==QueueProbe::CompletionTimeout && m.releases==1);
    m=Mock{}; m.result=SubmitStatus::Uncertain; m.drained=false;
    assert(verify_owned_queue(m,zen,2)==QueueProbe::CompletionUncertain);
    assert(m.aborts==1 && m.quarantines==1 && !m.waits && !m.releases);
}
