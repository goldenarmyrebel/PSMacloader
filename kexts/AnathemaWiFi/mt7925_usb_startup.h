#pragma once
#include "mt7925_hci.h"
#include "mt7925_usb_event.h"

namespace mt7925 {
// Controller-independent USB startup session. All entry points are serialized
// by the eventual driver. The driver owns USB requests and deadlines; capture
// the returned tokens when queuing them, and do not stop normal HCI dispatch.
class UsbStartupSession {
public:
    using Token = unsigned long long;
    struct Request { Token connection, deadline; };
    UsbStartupSession() = default;
    UsbStartupSession(const UsbStartupSession&) = delete;
    UsbStartupSession& operator=(const UsbStartupSession&) = delete;

    Token connect() {
        if (sequence == ~Token(0)) return 0; // never reuse a callback token
        hci = HciStartup{};
        framer.reset();
        active = ++sequence;
        pending = 0;
        return active;
    }
    bool disconnect(Token connection) {
        if (!active || active != connection) return false;
        active = pending = 0;
        framer.reset();
        hci.cancel();
        return true;
    }
    Request command(unsigned char (&bytes)[3]) {
        if (!active || command_sequence == ~Token(0)
            || !hci.command(bytes)) return {0, 0};
        pending = ++command_sequence;
        return {active, pending};
    }
    bool transfer_failed(Request r) {
        if (!r.connection || r.connection != active || !r.deadline || r.deadline != pending)
            return false;
        pending = 0;
        hci.cancel();
        framer.reset();
        return true;
    }
    template<class Unhandled>
    bool completion(Token connection, const unsigned char* data, unsigned size, Unhandled unhandled) {
        if (!active || connection != active) return false;
        return framer.feed(data, size, [&](const unsigned char *event, unsigned n) {
            const auto previous = hci.phase;
            if (!hci.event(event, n)) unhandled(event, n);
            else if (hci.phase != previous) pending = 0;
        });
    }
    const HciStartup& startup() const { return hci; }
private:
    UsbEventFramer framer;
    HciStartup hci;
    Token sequence = 0, command_sequence = 0, active = 0, pending = 0;
};
}
