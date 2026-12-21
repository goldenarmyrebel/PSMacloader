#include "radeon_owned_queue_backend.h"
#include <cassert>

using namespace anathema_radeon;

struct TestTransport {
    struct Allocation { unsigned value{}, fence{}; };
    uint64_t address = 0x123456780ull;
    bool completes = true, drainable = true, writes = true;
    unsigned releases = 0, retained = 0, publications = 0;
    bool queue_ready() { return true; }
    bool allocate_initialized(Allocation &a, uint64_t bytes, uint64_t align, unsigned word) {
        assert(bytes == 128 && align == 64);
        a = {word, 0};
        return true;
    }
    OwnedQueueWindow gpu_window(Allocation &) { return {address, 128}; }
    SubmitStatus publish(Allocation &a, const QueueWords &cmd) {
        assert(a.fence == 0 && cmd.words[0] == 0xc0033700 && cmd.words[5] == 0xc0064900);
        ++publications;
        if (writes) a.value = cmd.words[4];
        if (completes) a.fence = cmd.words[10];
        return SubmitStatus::Queued;
    }
    bool wait_fence_bounded(Allocation &a, uint64_t offset, unsigned token) {
        assert(offset == 64);
        return a.fence == token;
    }
    bool drain_bounded(Allocation &) { return drainable; }
    bool sync_and_read_word(Allocation &a, uint64_t offset, unsigned &v) {
        assert(offset == 0);
        v = a.value;
        return true;
    }
    void release(Allocation &) { ++releases; }
    void retain_pending_reset(Allocation &) { ++retained; }
};

int main() {
    constexpr PciIdentity id{0x1002, 0x150e, 0x1043, 0x1df3, 0xc4, 0x038000};
    TestTransport t;
    OwnedQueueBackend<TestTransport> b(t, 99);
    assert(verify_owned_queue(b, id, 7) == QueueProbe::Passed && t.releases == 1);
    t.writes = false;
    assert(verify_owned_queue(b, id, 7) == QueueProbe::WrongReadback && t.releases == 2);
    t.completes = false;
    assert(verify_owned_queue(b, id, 7) == QueueProbe::CompletionTimeout && t.releases == 3);
    t.drainable = false;
    assert(verify_owned_queue(b, id, 7) == QueueProbe::CompletionUncertain &&
           t.retained == 1 && t.releases == 3);
    t.address |= 1;
    assert(verify_owned_queue(b, id, 7) == QueueProbe::SubmissionRejected &&
           t.publications == 4 && t.releases == 4);
}
