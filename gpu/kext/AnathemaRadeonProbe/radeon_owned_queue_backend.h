#pragma once
#include "radeon_owned_queue_words.h"
#include "radeon_queue_probe.h"

namespace anathema_radeon {

// Native Platform owns allocation identities, IOMMU/GART, synchronization and
// reset. A future implementation must keep quarantined allocations pinned even
// if this adapter is destroyed. Only test platforms are wired today.
template <class Platform>
class OwnedQueueBackend {
    Platform &platform_;
    const uint32_t token_;
public:
    struct Scratch { typename Platform::Allocation allocation{}; };
    OwnedQueueBackend(Platform &platform, uint32_t token) : platform_(platform), token_(token) {}
    bool ready() { return token_ != 0 && platform_.queue_ready(); }
    bool alloc_word(Scratch &s, unsigned sentinel) {
        // On success both slots belong exclusively to this job. The fence is
        // initialized to zero; host initialization is synchronized to the GPU.
        return platform_.allocate_initialized(s.allocation, kProbeBytes, kProbeStride, sentinel);
    }
    SubmitStatus submit_owned_word(Scratch &s, unsigned value) {
        QueueWords cmd;
        if (!build_owned_queue_words(platform_.gpu_window(s.allocation), value, token_, cmd))
            return SubmitStatus::NoWorkQueued;
        // Publish copies cmd before returning. Ambiguous publication is not rejection.
        return platform_.publish(s.allocation, cmd);
    }
    bool wait_complete(Scratch &s) {
        // True only for a CPU-visible matching token from this specific allocation.
        return platform_.wait_fence_bounded(s.allocation, kProbeStride, token_);
    }
    bool abort_and_drain(Scratch &s) { return platform_.drain_bounded(s.allocation); }
    bool read_visible_word(Scratch &s, unsigned &result) {
        return platform_.sync_and_read_word(s.allocation, 0, result);
    }
    void release(Scratch &s) { platform_.release(s.allocation); }
    void quarantine(Scratch &s) { platform_.retain_pending_reset(s.allocation); }
};

} // namespace anathema_radeon
