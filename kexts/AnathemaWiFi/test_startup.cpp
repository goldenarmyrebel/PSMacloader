#include "mt7925_download.h"
#include "mt7925_hci.h"
#include <cassert>
using namespace mt7925;

struct Fake {
    unsigned begun = 0, chunks = 0, bytes = 0, fail = 0;
    unsigned failBegin = 0;
    bool patched = false, started = false, failFinish = false, failStart = false;
    bool begin(bool patch, unsigned, unsigned, unsigned mode) {
        assert(patch != patched && mode == 0x80000009);
        return ++begun != failBegin;
    }
    bool scatter(const unsigned char *, unsigned n) {
        assert(n && n <= 4096);
        bytes += n;
        return ++chunks != fail;
    }
    bool finishPatch() { if (failFinish) return false; patched = true; return true; }
    bool start(unsigned entry, bool overrideAddress) {
        assert(entry == 0x9000 && overrideAddress && patched);
        if (failStart) return false;
        started = true;
        return true;
    }
};

int main() {
    unsigned char data[4100] = {};
    Region p[] = {{0, 4097, 0x8000, 0x01000000}};
    Region r[] = {{0, 4096, 0x9000, 0x21}, {4096, 4, 0, 64}};
    Image patch{data, sizeof(data), p, 1}, ram{data, sizeof(data), r, 2};
    Fake ok;
    assert(download(patch, ram, ok) && ok.started && ok.begun == 2);
    assert(ok.chunks == 3 && ok.bytes == 8193);
    for (unsigned i = 1; i <= 3; ++i) {
        Fake fail;
        fail.fail = i;
        assert(!download(patch, ram, fail) && !fail.started && fail.chunks == i);
    }
    for (unsigned i = 1; i <= 3; ++i) {
        Fake fail;
        fail.fail = i;
        const auto result = downloadDetailed(patch, ram, fail);
        assert(result.step == DownloadStep::Scatter && result.patch == (i < 3));
        assert(result.region == 0 && result.offset == (i == 2 ? 4096u : 0u));
        assert(!fail.started && fail.chunks == i);
    }
    for (unsigned stage = 1; stage <= 2; ++stage) {
        Fake fail;
        fail.failBegin = stage;
        const auto result = downloadDetailed(patch, ram, fail);
        assert(result.step == DownloadStep::Begin && result.patch == (stage == 1));
        assert(result.region == 0 && result.offset == 0 && !fail.started);
        assert(fail.chunks == (stage == 1 ? 0u : 2u));
    }
    Fake finish;
    finish.failFinish = true;
    const auto failedFinish = downloadDetailed(patch, ram, finish);
    assert(failedFinish.step == DownloadStep::FinishPatch && failedFinish.patch);
    assert(finish.begun == 1 && finish.chunks == 2 && !finish.started);
    Fake start;
    start.failStart = true;
    const auto failedStart = downloadDetailed(patch, ram, start);
    assert(failedStart.step == DownloadStep::Start && !failedStart.patch && !start.started);
    assert(start.begun == 2 && start.chunks == 3);
    Fake invalid;
    r[1].length++;
    assert(!download(patch, ram, invalid) && !invalid.begun);
    const auto badRam = downloadDetailed(patch, ram, invalid);
    assert(badRam.step == DownloadStep::Validate && !badRam.patch && !invalid.begun);
    p[0].target = 0;
    const auto badPatch = downloadDetailed(patch, ram, invalid);
    assert(badPatch.step == DownloadStep::Validate && badPatch.patch && !invalid.begun);
    HciStartup h;
    unsigned char cmd[3];
    const unsigned char v[] = {14,12,1,1,16,0,12,0x34,0x12,12,0x46,0,1,0};
    const unsigned char b[] = {14,11,1,5,16,0,0xfb,0,0,8,0,0,0};
    assert(h.command(cmd) && cmd[0] == 1 && cmd[1] == 16 && !h.command(cmd));
    assert(!h.event(b, sizeof(b)) && h.event(v, sizeof(v)));
    assert(h.revision == 0x1234 && h.manufacturer == 0x46);
    assert(h.command(cmd) && cmd[0] == 5 && h.event(b, sizeof(b)));
    assert(h.phase == HciStartup::Ready && h.aclLength == 251 && h.aclPackets == 8);
    assert(!h.command(cmd));
    for (unsigned n = 0; n < sizeof(v); ++n) {
        HciStartup bad;
        assert(bad.command(cmd));
        bad.event(v, n);
        assert(bad.phase != HciStartup::Buffers);
    }
    HciStartup rejected;
    const unsigned char error[] = {15,4,1,1,1,16};
    assert(rejected.command(cmd) && rejected.event(error, sizeof(error)));
    assert(rejected.phase == HciStartup::Failed && !rejected.command(cmd));
}
