#include "radeon_owned_scratch.h"
#include <cassert>
using namespace anathema_radeon;

int main() {
    OwnedScratchPlan plan;
    constexpr uint64_t base = 0x4000000000ull, length = 3 * kScratchPageBytes;
    assert(plan_owned_scratch(base, length, base + 8192, 0x7000, 4096, plan));
    assert(plan.pte_slot == 2 && plan.window.bytes == kProbeBytes && plan.dma_page == 0x7000);
    QueueWords words;
    assert(build_owned_queue_words(plan.window, 4, 5, words));
    assert(words.words[8] == 0x2040 && words.words[9] == 0x40);
    assert(plan_owned_scratch(kGc11AddressLimit - 4096, 4096,
                              kGc11AddressLimit - 4096, kGc11AddressLimit - 4096, 4096, plan));

    const uint64_t cases[][5] = {
        {base, length, base + length, 0x7000, 4096},
        {base, length, base - 4096, 0x7000, 4096},
        {base, 0, base, 0x7000, 4096},
        {base, 2048, base, 0x7000, 4096},
        {base + 1, length, base, 0x7000, 4096},
        {base, length, base + 1, 0x7000, 4096},
        {base, length, base, 0x7001, 4096},
        {base, length, base, 0, 4096},
        {base, length, base, 0x7000, 2048},
        {base, length, base, 0x7000, 8192},
        {base, length, base, kGc11AddressLimit, 4096},
        {kGc11AddressLimit - 4096, 8192, kGc11AddressLimit - 4096, 0x7000, 4096}
    };
    for (const auto &c : cases) {
        assert(!plan_owned_scratch(c[0], c[1], c[2], c[3], c[4], plan));
        assert(!plan.window.gpu_base && !plan.dma_page && !plan.pte_slot);
    }

    ScratchLease done;
    assert(!done.can_unpin() && done.note_pinned());
    assert(!done.note_map_result(true, true));
    assert(done.note_map_result(true, false) && done.note_submission(false));
    assert(!done.note_unmap_result(true, true) && !done.can_unpin());
    assert(done.note_completion(true));
    assert(!done.note_unmap_result(true, false) && !done.can_unpin());
    assert(done.note_unmap_result(true, true) && done.can_unpin());
    assert(!done.note_pinned());

    ScratchLease rejected;
    assert(rejected.note_pinned() && rejected.note_map_result(false, true) && rejected.can_unpin());

    ScratchLease partial;
    assert(partial.note_pinned() && partial.note_map_result(false, false));
    assert(!partial.note_submission(false) && !partial.note_unmap_result(false, true));
    assert(!partial.can_unpin() && partial.note_unmap_result(true, true));

    ScratchLease timed_out;
    assert(timed_out.note_pinned() && timed_out.note_map_result(true, false));
    assert(timed_out.note_submission(false) && timed_out.note_completion(false));
    assert(timed_out.state() == ScratchState::Quarantined && !timed_out.can_unpin());
}
