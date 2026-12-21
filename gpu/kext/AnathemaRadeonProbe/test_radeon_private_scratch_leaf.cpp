#include "radeon_private_scratch_leaf.h"
#include <cassert>
#include <string>

using namespace anathema_radeon;

struct Fake {
    uint64_t pte = 0;
    bool owned = true, read = true, write = true, sync = true, invalidate = true, idle = true;
    std::string log;
    bool owns_leaf(uint64_t slot) { log += 'o'; return owned && slot == 1; }
    bool read_leaf(uint64_t, uint64_t &v) { log += 'r'; v = pte; return read; }
    bool write_leaf(uint64_t, uint64_t v) { log += 'w'; pte = v; return write; }
    bool sync_leaf(uint64_t) { log += 's'; return sync; }
    bool invalidate_context_bounded() { log += 'i'; return invalidate; }
    bool stop_and_drain_bounded() { log += 'd'; return idle; }
};

int main() {
    constexpr uint64_t base = 0x20000, bytes = 8192, dma = 0x55000;
    OwnedScratchPlan plan;
    assert(plan_owned_scratch(base, bytes, base + 4096, dma, 4096, plan));

    Fake f;
    PrivateScratchLeaf<Fake> leaf(f, base, bytes);
    auto wrong = plan;
    wrong.pte_slot = 0;
    assert(!leaf.publish(wrong) && f.log.empty());
    f.pte = 123;
    assert(!leaf.publish(plan) && f.log == "or" && f.pte == 123);
    f.pte = 0;
    f.log.clear();
    assert(leaf.publish(plan) && f.log == "orwsi");
    assert(f.pte == (dma | 0x63) && !(f.pte & 0x10));
    assert(!leaf.publish(plan) && leaf.state() == LeafStatus::Visible);
    f.log.clear();
    f.idle = false;
    assert(!leaf.retire() && f.log == "d" && f.pte && leaf.state() == LeafStatus::Quarantined);
    f.idle = true;
    f.log.clear();
    assert(leaf.retire() && f.log == "dorwsi" && !f.pte && leaf.state() == LeafStatus::Retired);

    Fake ambiguous;
    PrivateScratchLeaf<Fake> partial(ambiguous, base, bytes);
    ambiguous.write = false;
    assert(!partial.publish(plan) && ambiguous.log == "orw" && ambiguous.pte);
    assert(partial.state() == LeafStatus::Quarantined);
    ambiguous.write = true;
    ambiguous.invalidate = false;
    assert(!partial.retire() && !ambiguous.pte && partial.state() == LeafStatus::Quarantined);
    ambiguous.invalidate = true;
    ambiguous.log.clear();
    assert(partial.retire() && ambiguous.log == "dorsi");

    Fake foreign;
    PrivateScratchLeaf<Fake> conflict(foreign, base, bytes);
    assert(conflict.publish(plan));
    foreign.pte = 0x88063;
    foreign.log.clear();
    assert(!conflict.retire() && foreign.pte == 0x88063 && foreign.log == "dor");

    Fake no_sync;
    PrivateScratchLeaf<Fake> skipped(no_sync, base, bytes);
    no_sync.sync = false;
    assert(!skipped.publish(plan) && no_sync.log == "orws" && skipped.state() == LeafStatus::Quarantined);
}
