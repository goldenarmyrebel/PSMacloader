#pragma once

namespace mt7925 {
// Input is the hash-verified pair and the descriptor list produced by
// mt7925_preflight.py. No bus ownership or DMA setup is performed here.
struct Region {
    unsigned offset, length, target, flags;
};
struct Image {
    const unsigned char *bytes;
    unsigned size;
    const Region *regions;
    unsigned count;
};

inline bool downloadMode(bool patch, unsigned flags, unsigned &mode) {
    mode = 1u << 31; // request MCU response
    if (patch) {
        if (flags == 0xffffffff || !(flags >> 24)) return true;
        if ((flags >> 24) == 1) mode |= 9 | ((flags & 3) << 1);
        else if ((flags >> 24) == 2) mode |= 0x49;
        else return false;
    } else {
        if (flags & ~0x37u) return false;
        mode |= (flags & 6) | ((flags & 1) ? 9 : 0) | ((flags & 16) ? 64 : 0);
    }
    return true;
}

inline bool validate(const Image &image, bool patch, unsigned &entry) {
    if (!image.bytes || !image.regions || !image.count || image.count > 255) return false;
    unsigned end = 0, transfers = 0;
    for (unsigned i = 0; i < image.count; ++i) {
        const auto &r = image.regions[i];
        if (!r.length || r.offset < end || r.offset > image.size ||
            r.length > image.size - r.offset) return false;
        end = r.offset + r.length;
        if (!patch && (r.flags & 64)) continue;
        unsigned mode;
        if (!r.target || r.length - 1 > ~r.target || !downloadMode(patch, r.flags, mode))
            return false;
        if (!patch && (r.flags & 32)) {
            if (entry) return false;
            entry = r.target;
        }
        ++transfers;
    }
    return transfers != 0;
}

// The backend waits for each acknowledgement and owns the patch semaphore.
// Stop at the first error. Never start partially transferred firmware.
enum class DownloadStep { Complete, Validate, Begin, Scatter, FinishPatch, Start, AcquirePatch, ReleasePatch };
struct DownloadResult {
    DownloadStep step;
    bool patch;
    unsigned region, offset; // Offset within the region, in bytes.
};

enum class PatchAccess { Acquired, AlreadyInstalled, Unavailable };

namespace detail {
template<class MCU>
DownloadResult transferImage(const Image &image, bool patchPhase, MCU &mcu) {
    for (unsigned i = 0; i < image.count; ++i) {
        const auto &r = image.regions[i];
        if (!patchPhase && (r.flags & 64)) continue;
        unsigned mode;
        if (!downloadMode(patchPhase, r.flags, mode))
            return {DownloadStep::Validate, patchPhase, i, 0};
        if (!mcu.begin(patchPhase, r.target, r.length, mode))
            return {DownloadStep::Begin, patchPhase, i, 0};
        for (unsigned pos = 0; pos < r.length;) {
            unsigned n = r.length - pos;
            if (n > 4096) n = 4096;
            if (!mcu.scatter(image.bytes + r.offset + pos, n))
                return {DownloadStep::Scatter, patchPhase, i, pos};
            pos += n;
        }
    }
    if (patchPhase && !mcu.finishPatch()) return {DownloadStep::FinishPatch, true, 0, 0};
    return {DownloadStep::Complete, patchPhase, 0, 0};
}

template<class MCU>
DownloadResult runRam(const Image &ram, unsigned entry, MCU &mcu) {
    auto result = transferImage(ram, false, mcu);
    if (result.step != DownloadStep::Complete) return result;
    if (!mcu.start(entry, entry != 0)) return {DownloadStep::Start, false, 0, 0};
    return {DownloadStep::Complete, false, 0, 0};
}

} // namespace detail

template<class MCU>
DownloadResult downloadDetailed(const Image &patch, const Image &ram, MCU &mcu) {
    unsigned entry = 0;
    if (!validate(patch, true, entry)) return {DownloadStep::Validate, true, 0, 0};
    if (!validate(ram, false, entry)) return {DownloadStep::Validate, false, 0, 0};
    auto result = detail::transferImage(patch, true, mcu);
    if (result.step != DownloadStep::Complete) return result;
    return detail::runRam(ram, entry, mcu);
}

// The transport serializes startup and maps acknowledged semaphore replies.
// A failed release blocks RAM startup. Keep the original failure as well.
struct StartupResult {
    DownloadResult transfer;
    bool releaseFailed;
};

template<class MCU>
StartupResult startup(const Image &patch, const Image &ram, MCU &mcu) {
    unsigned entry = 0;
    if (!validate(patch, true, entry)) return {{DownloadStep::Validate, true, 0, 0}, false};
    if (!validate(ram, false, entry)) return {{DownloadStep::Validate, false, 0, 0}, false};
    const auto access = mcu.acquirePatch();
    if (access == PatchAccess::Acquired) {
        auto result = detail::transferImage(patch, true, mcu);
        const bool released = mcu.releasePatch();
        if (result.step != DownloadStep::Complete) return {result, !released};
        if (!released) return {{DownloadStep::ReleasePatch, true, 0, 0}, true};
    } else if (access != PatchAccess::AlreadyInstalled) {
        return {{DownloadStep::AcquirePatch, true, 0, 0}, false};
    }
    return {detail::runRam(ram, entry, mcu), false};
}

template<class MCU>
bool download(const Image &patch, const Image &ram, MCU &mcu) {
    return downloadDetailed(patch, ram, mcu).step == DownloadStep::Complete;
}
}
