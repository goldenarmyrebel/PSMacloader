#pragma once
#include "radeon_zenbook_id.h"

namespace anathema_radeon {
enum class QueueProbe {
    Passed, WrongDevice, NotReady, BadChallenge, AllocationFailed,
    SubmissionRejected, CompletionTimeout, CompletionUncertain, WrongReadback
};
enum class SubmitStatus { NoWorkQueued, Queued, Uncertain };

// Offline-tested contract for a future native backend. It accepts no user buffers or command
// streams. The backend owns Scratch, visibility, queue programming and timeout enforcement.
// Submission is a fixed write of one word into that same Scratch. A no-work result must mean
// the device never obtained access. An uncertain result is treated as potentially in flight.
template <class Backend>
QueueProbe verify_owned_queue(Backend &backend, PciIdentity id, unsigned challenge) {
    constexpr unsigned sentinel = 0xbad0faceu;
    if (!exact_zenbook(id)) return QueueProbe::WrongDevice;
    if (challenge == sentinel || !challenge) return QueueProbe::BadChallenge;
    if (!backend.ready()) return QueueProbe::NotReady;
    typename Backend::Scratch scratch{};
    if (!backend.alloc_word(scratch, sentinel)) return QueueProbe::AllocationFailed;
    const auto submitted = backend.submit_owned_word(scratch, challenge);
    if (submitted == SubmitStatus::NoWorkQueued) {
        backend.release(scratch);
        return QueueProbe::SubmissionRejected;
    }
    // Both paths are bounded by the backend. Never free GPU-visible memory on timeout
    // until the queue has been drained or reset; quarantine keeps ownership otherwise.
    if (submitted != SubmitStatus::Queued || !backend.wait_complete(scratch)) {
        if (backend.abort_and_drain(scratch)) {
            backend.release(scratch);
            return QueueProbe::CompletionTimeout;
        }
        backend.quarantine(scratch);
        return QueueProbe::CompletionUncertain;
    }
    unsigned actual = 0;
    const bool ok = backend.read_visible_word(scratch, actual) && actual == challenge;
    backend.release(scratch);
    return ok ? QueueProbe::Passed : QueueProbe::WrongReadback;
}
}
