#pragma once
#include "radeon_owned_scratch.h"

namespace anathema_radeon {

enum class LeafStatus { Idle, Visible, Quarantined, Retired };

// Default NC GC11 data leaf, with explicit synchronization required by the
// future hardware backend. This is not a page directory or VMID initializer.
// Address and access field layout checked against Linux amdgpu_vm.h.
constexpr uint64_t kGc11ScratchPteAccess = (1ull << 0) | (1ull << 1) |
                                          (1ull << 5) | (1ull << 6);

template<class Ops>
class PrivateScratchLeaf {
    Ops &ops_;
    const uint64_t aperture_, bytes_;
    uint64_t slot_ = 0, leaf_ = 0;
    LeafStatus state_ = LeafStatus::Idle;
public:
    PrivateScratchLeaf(Ops &ops, uint64_t base, uint64_t bytes)
        : ops_(ops), aperture_(base), bytes_(bytes) {}
    PrivateScratchLeaf(const PrivateScratchLeaf &) = delete;
    PrivateScratchLeaf &operator=(const PrivateScratchLeaf &) = delete;
    LeafStatus state() const { return state_; }

    bool publish(OwnedScratchPlan plan) {
        if (state_ != LeafStatus::Idle) return false;
        OwnedScratchPlan checked;
        if (!plan_owned_scratch(aperture_, bytes_, plan.window.gpu_base,
                                plan.dma_page, kScratchPageBytes, checked) ||
            plan.pte_slot != checked.pte_slot || plan.window.bytes != checked.window.bytes ||
            !ops_.owns_leaf(plan.pte_slot)) return false;

        uint64_t existing = 0;
        if (!ops_.read_leaf(plan.pte_slot, existing) || existing != 0) return false;
        slot_ = plan.pte_slot;
        leaf_ = plan.dma_page | kGc11ScratchPteAccess;
        // All operations use a dedicated, serialized GPU context. A false
        // write result can mean the entry reached memory; keep it pinned.
        state_ = LeafStatus::Quarantined;
        if (!ops_.write_leaf(slot_, leaf_) || !ops_.sync_leaf(slot_) ||
            !ops_.invalidate_context_bounded()) return false;
        state_ = LeafStatus::Visible;
        return true;
    }

    bool retire() {
        if (state_ == LeafStatus::Idle) {
            state_ = LeafStatus::Retired;
            return true;
        }
        if (state_ == LeafStatus::Retired) return true;
        // Stop further submissions before reading/modifying the table. This
        // proof must come from the backend, not a timeout or idle estimate.
        state_ = LeafStatus::Quarantined;
        if (!ops_.stop_and_drain_bounded() || !ops_.owns_leaf(slot_)) return false;
        uint64_t existing = 0;
        if (!ops_.read_leaf(slot_, existing) || (existing != leaf_ && existing != 0))
            return false; // Someone else's entry is never overwritten.
        if ((existing && !ops_.write_leaf(slot_, 0)) || !ops_.sync_leaf(slot_) ||
            !ops_.invalidate_context_bounded()) return false;
        state_ = LeafStatus::Retired;
        return true;
    }
};

} // namespace anathema_radeon
