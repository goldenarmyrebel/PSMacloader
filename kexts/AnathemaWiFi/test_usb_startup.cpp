#include "mt7925_usb_startup.h"
#include <cassert>
using namespace mt7925;

int main() {
    UsbStartupSession session;
    unsigned char command[3];
    unsigned unhandled = 0;
    auto other = [&](const unsigned char *, unsigned) { ++unhandled; };
    const unsigned char version[] = {14,12,1,1,16,0,12,0x34,0x12,12,0x46,0,1,0};
    const unsigned char buffers[] = {14,11,1,5,16,0,0xfb,0,0,8,0,0,0};
    const unsigned char status[] = {15,4,0,1,1,16};
    const unsigned char async_event[] = {0xff,0};

    const auto a = session.connect();
    const auto a_cmd = session.command(command);
    assert(a && a_cmd.connection == a && a_cmd.deadline);
    assert(session.completion(a, version, 1, other)); // partial header before unplug
    assert(session.disconnect(a));
    const auto b = session.connect();
    const auto b_cmd = session.command(command);
    assert(b && b != a && b_cmd.deadline);
    assert(!session.completion(a, version+1, sizeof(version)-1, other));
    assert(!session.transfer_failed(a_cmd) && !session.disconnect(a));
    assert(session.completion(b, async_event, sizeof(async_event), other) && unhandled == 1);
    assert(session.completion(b, status, sizeof(status), other));
    assert(session.startup().phase == HciStartup::Version);
    assert(!session.command(command).connection);
    assert(session.completion(b, version, sizeof(version), other));
    assert(session.startup().phase == HciStartup::Buffers);
    const auto b2 = session.command(command);
    assert(b2.deadline && b2.deadline != b_cmd.deadline);
    assert(!session.transfer_failed(b_cmd));
    assert(session.completion(b, buffers, sizeof(buffers), other));
    assert(session.startup().phase == HciStartup::Ready);
    assert(!session.transfer_failed(b2));

    // A version response can exhaust the controller's command credits.
    // Opcode zero replenishes credits but does not complete a startup request.
    const auto credit_conn = session.connect();
    const auto version_request = session.command(command);
    const unsigned char credit_complete[] = {14,3,1,0,0};
    const unsigned char credit_status[] = {15,4,0,1,0,0};
    const unsigned char bad_credit[] = {14,4,1,0,0,0};
    unsigned char no_credit_version[sizeof(version)]{};
    for (unsigned i = 0; i < sizeof(version); ++i) no_credit_version[i] = version[i];
    no_credit_version[2] = 0;
    unsigned credit_unhandled = 0;
    auto unrelated = [&](const unsigned char*, unsigned) { ++credit_unhandled; };
    assert(version_request.deadline);
    assert(session.completion(credit_conn, no_credit_version, sizeof(no_credit_version), unrelated));
    assert(session.startup().phase == HciStartup::Buffers);
    assert(!session.command(command).deadline);
    assert(session.completion(credit_conn, bad_credit, sizeof(bad_credit), unrelated));
    assert(credit_unhandled == 1 && !session.command(command).deadline);
    assert(session.completion(credit_conn, credit_complete, 2, unrelated));
    assert(!session.command(command).deadline);
    assert(session.completion(credit_conn, credit_complete + 2, sizeof(credit_complete) - 2, unrelated));
    const auto buffer_request = session.command(command);
    assert(buffer_request.deadline && command[0] == 5);
    assert(session.completion(credit_conn, credit_status, sizeof(credit_status), unrelated));
    assert(session.startup().phase == HciStartup::Buffers && !session.command(command).deadline);
    assert(session.completion(credit_conn, buffers, sizeof(buffers), unrelated));
    assert(session.startup().phase == HciStartup::Ready && credit_unhandled == 1);

    const auto c = session.connect();
    const auto c_cmd = session.command(command);
    assert(session.transfer_failed(c_cmd) && session.startup().phase == HciStartup::Failed);
    assert(session.completion(c, version, sizeof(version), other) && unhandled == 2);
    assert(!session.command(command).connection);
}
