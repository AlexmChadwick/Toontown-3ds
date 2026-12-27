// The real Client vs SpeedChat ToonTask fields (TTSCToontaskMenu): setSCToontask said aloud and
// setWhisperSCToontaskFrom, both directions. Test-only private access, as tools/clerks_test.
#include <cassert>
#include <climits>
#include <cstdio>
#include <cstring>
#include <vector>
#define private public
#include "net/client.h"
#undef private
#include "net/connection.h"
#include "net/msg_types.h"
using namespace tt::net;
namespace dc = tt::dc;
namespace {
class RecordingTransport final : public Transport {
public:
    void connect(const char*, uint16_t) override {}
    void disconnect() override {}
    Status status() const override { return Status::Connected; }
    uint32_t session() const override { return 1; }
    const char* lastError() const override { return ""; }
    void setHeartbeat(bool) override {}
    int recvMessage(uint8_t*, uint32_t) override { return 0; }
    bool sendMessage(const uint8_t* body, uint32_t len) override {
        if (!writable) return false;
        last.assign(body, body + len);
        return true;
    }
    bool writable = true;
    std::vector<uint8_t> last;
};
Client client;
RecordingTransport transport;

void feed(uint32_t doId, uint16_t field, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint8_t idx, bool whisper,
          uint32_t len = 0) {
    uint8_t bytes[64];
    DatagramWriter w(bytes, sizeof(bytes));
    w.u16(msg::CLIENT_OBJECT_SET_FIELD);
    w.u32(doId);
    w.u16(field);
    if (whisper) w.u32(a);
    w.u32(b);
    w.u32(c);
    w.u32(d);
    w.u8(idx);
    DatagramReader r(bytes, len ? len : w.size());
    client.handleMessage(r);
}

FriendEvent expectEvent(FriendEventType type, uint32_t id) {
    FriendEvent e{};
    assert(client.pollFriendEvent(e) && e.type == type && e.doId == id);
    return e;
}

void expectEmpty() {
    FriendEvent e{};
    assert(!client.pollFriendEvent(e));
}

void listBounds() {
    client.friendsReset();
    uint8_t bytes[512];
    DatagramWriter w(bytes, sizeof(bytes));
    auto list = [&](int count) {
        w.reset();
        w.u16(msg::CLIENT_OBJECT_SET_FIELDS);
        w.u32(42);
        w.u16(2);
        w.u16(dc::DistributedToon::k_setFriendsList);
        w.u16(count * 5);
        for (int i = 0; i < count; ++i) {
            w.u32(77 + i);
            w.u8(i);
        }
        // The field after the array must decode even if some friends did not fit.
        w.u16(dc::DistributedToon::k_friendsNotify);
        w.i32(123);
        w.i8(2);
        assert(w.ok());
        DatagramReader r(bytes, w.size());
        client.handleMessage(r);
        assert(r.ok() && !r.remaining());
        expectEvent(FriendEventType::ListChanged, 0);
        expectEvent(FriendEventType::Notify, 123);
        expectEmpty();
        const int n = count < kMaxFriends ? count : kMaxFriends;
        assert(client.numFriends() == n);
        for (int i = 0; i < n; ++i) {
            const FriendInfo& f = client.friendAt(i);
            assert(f.doId == 77u + i && f.code == i && client.findFriend(f.doId) == &f);
            if (i == 0) assert(f.nearby && f.hasName && !strcmp(f.name, "Walker"));
        }
        assert(!client.isFriend(77 + n) && !client.friendAt(n).doId && !client.friendAt(-1).doId);
    };
    list(0);
    list(kMaxFriends - 1);
    list(kMaxFriends);
    list(kMaxFriends + 1);
    list(1);

    // Reject a partial length, incomplete pair, or misaligned array without publishing.
    w.reset();
    w.u16(10);
    w.u32(123);
    w.u8(1);
    w.u32(456);
    w.u8(2);
    for (uint32_t len = 0; len < w.size(); ++len) {
        DatagramReader r(bytes, len);
        assert(!client.applyOwnField(r, dc::DistributedToon::k_setFriendsList) && !r.ok());
        assert(client.numFriends() == 1 && client.isFriend(77));
    }
    for (int remainder = 1; remainder < 5; ++remainder) {
        w.patchU16(0, 5 + remainder);
        DatagramReader r(bytes, w.size());
        assert(!client.applyOwnField(r, dc::DistributedToon::k_setFriendsList) && !r.ok());
        assert(client.numFriends() == 1 && client.isFriend(77));
    }
    expectEmpty();

    client.friends_.managerId = 4000;
    auto invite = [&](int ctx, bool truncate = false) {
        w.reset();
        w.i32(999);
        w.string("Visitor");
        w.blob(nullptr, 0);
        w.i32(ctx);
        DatagramReader r(bytes, w.size() - int(truncate));
        client.handleSetField(r, 4000, dc::FriendManager::k_inviteeFriendQuery);
        assert(r.ok() == !truncate);
    };
    auto reply = [&](uint16_t field, int value, int ctx) {
        DatagramReader r(transport.last.data(), transport.last.size());
        assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD && r.u32() == 4000 && r.u16() == field);
        assert(r.i8() == value && r.i32() == ctx && r.ok() && !r.remaining());
        transport.last.clear();
    };
    invite(9);
    reply(dc::FriendManager::k_inviteeFriendConsidering, 1, 9);
    expectEvent(FriendEventType::InviteIn, 999);
    invite(10, true);
    assert(transport.last.empty());
    invite(11);
    reply(dc::FriendManager::k_inviteeFriendConsidering, 0, 11);
    assert(client.pendingInvite() && client.pendingInvite()->context == 9);
    list(kMaxFriends);
    assert(client.answerInvite(true));
    reply(dc::FriendManager::k_inviteeFriendResponse, 3, 9);
    assert(!client.requestFriend(999) && client.friendRequest().state == RequestState::TooMany);
    assert(transport.last.empty());
    invite(12);
    reply(dc::FriendManager::k_inviteeFriendResponse, 3, 12);
    assert(!client.pendingInvite());
    expectEmpty();
    list(0);

    invite(13);
    reply(dc::FriendManager::k_inviteeFriendConsidering, 1, 13);
    expectEvent(FriendEventType::InviteIn, 999);
    client.friendsHandleLeaving(4000);
    expectEvent(FriendEventType::InviteCancelled, 999);
    assert(!client.pendingInvite() && !client.friendsAvailable());
    expectEmpty();
}

void eventBounds() {
    client.friendsReset();
    client.friends_.evHead = client.friends_.evTail = UINT32_MAX - 3;
    constexpr int burst = kFriendEventQueue * 3 + 1;
    for (int i = 1; i <= burst; ++i) {
        uint8_t bytes[5];
        DatagramWriter w(bytes, sizeof(bytes));
        w.i32(i);
        w.i8(1);
        DatagramReader r(bytes, w.size());
        client.handleSetField(r, 42, dc::DistributedToon::k_friendsNotify);
    }
    // Short fields cannot evict a queued event or replace a previously decoded value.
    uint8_t shortField[4] = {1, 2, 3, 4};
    DatagramReader notify(shortField, sizeof(shortField));
    client.handleSetField(notify, 42, dc::DistributedToon::k_friendsNotify);
    assert(!notify.ok() && client.notifyStatus() == 1);
    DatagramReader teleport(shortField, sizeof(shortField));
    client.handleSetField(teleport, 42, dc::DistributedToon::k_teleportResponse);
    assert(!teleport.ok() && !client.teleportResult().avId);

    // Timeout and departure bypass field dispatch but share its eviction policy.
    FriendRequest& q = client.friends_.request;
    q.state = RequestState::Asking;
    q.targetId = 800;
    client.now_ = 31000;
    client.friendsUpdate();
    assert(q.state == RequestState::NotAvailable);
    q.state = RequestState::Checking;
    q.targetId = 801;
    client.friendsHandleLeaving(801);
    assert(q.state == RequestState::WentAway);
    for (int i = burst - kFriendEventQueue + 3; i <= burst; ++i)
        expectEvent(FriendEventType::Notify, i);
    expectEvent(FriendEventType::RequestUpdate, 800);
    expectEvent(FriendEventType::RequestUpdate, 801);
    expectEmpty();
}

void whisperBounds() {
    client.friendsReset();
    client.friends_.logSerial = UINT32_MAX - 5;
    uint8_t bytes[256];
    DatagramWriter w(bytes, sizeof(bytes));
    auto receive = [&](uint16_t field, uint32_t len) {
        DatagramReader r(bytes, len);
        client.handleSetField(r, 42, field);
        assert(r.ok() == (len == w.size()));
    };
    w.u32(77);
    w.u16(101);
    for (uint32_t len = 0; len < w.size(); ++len)
        receive(dc::DistributedToon::k_setWhisperSCFrom, len);
    transport.writable = false;
    assert(!client.sendWhisperSC(77, 100) && !client.sendWhisperSCToontask(77, 101, 1000, 0, 0, "task"));
    transport.writable = true;
    assert(!client.sendWhisperSC(999, 100) && client.numWhispers() == 0);
    expectEmpty();

    // Many incoming messages from one sender, then both kinds of outgoing line.
    constexpr int burst = kFriendEventQueue * 2 + 3;
    for (int i = 1; i <= burst; ++i) {
        w.reset();
        w.u32(77);
        w.u16(i);
        receive(dc::DistributedToon::k_setWhisperSCFrom, w.size());
        assert(client.numWhispers() == (i < kWhisperLogLen ? i : kWhisperLogLen));
    }
    assert(client.sendWhisperSC(77, 555));
    char text[kWhisperTextLen + 20];
    memset(text, 'a', sizeof(text) - 1);
    text[sizeof(text) - 1] = 0;
    assert(client.sendWhisperSCToontask(77, 101, 1000, 0, 0, text));
    constexpr int first = burst + 3 - kWhisperLogLen;
    for (int i = burst + 1 - kFriendEventQueue; i <= burst; ++i) {
        const auto event = expectEvent(FriendEventType::Whisper, 77);
        const Whisper* line = client.whisperForEvent(event);
        if (i < first) assert(!line);
        else {
            assert(line == &client.whisperAt(i - first) && line->index == i);
            assert(line->fromId == 77 && line->toId == 42 && !strcmp(line->name, "Walker"));
        }
    }
    expectEmpty();
    const Whisper& sent = client.whisperAt(kWhisperLogLen - 2);
    assert(sent.kind == WhisperKind::Outgoing && sent.fromId == 42 && sent.toId == 77 && sent.index == 555);
    assert(strlen(client.whisperAt(kWhisperLogLen - 1).text) == kWhisperTextLen - 1);
    assert(!client.whisperAt(-1).fromId && !client.whisperAt(kWhisperLogLen).fromId);
    assert(!client.whisperAt(INT_MAX).fromId && !client.whisperAt(INT_MIN).fromId);

    w.reset();
    w.u32(77);
    w.string(text);
    receive(dc::DistributedToon::k_setSystemMessage, w.size() - 1);
    expectEmpty();
    receive(dc::DistributedToon::k_setSystemMessage, w.size());
    const Whisper* line = client.whisperForEvent(expectEvent(FriendEventType::Whisper, 77));
    assert(line && line->kind == WhisperKind::System && strlen(line->text) == kWhisperTextLen - 1);
    receive(dc::DistributedToon::k_setSystemMessage, w.size());
    client.resetWorld();
    assert(!client.numWhispers() && !client.numFriends() && !client.whisperAt(0).fromId);
    expectEmpty();
}
} // namespace

int main() {
    ClientConfig config;
    assert(client.start(transport, config));
    client.state_ = State::InZone;
    client.avatarId_ = 42;
    client.now_ = 1000;
    RemoteToon& t = client.toons_[0];
    t = RemoteToon{};
    t.active = true;
    t.doId = 77;
    t.scIndex = 5;

    // Quest 101 (defeat a Flunky) to Toon HQ (1000), progress 0: "I need to defeat a Flunky."
    feed(77, dc::DistributedToon::k_setSCToontask, 0, 101, 1000, 0, 0, false);
    assert(!strcmp(t.chat, "I need to defeat a Flunky.") && t.scIndex == -1 && t.chatMs == 1000);
    // Undecodable (unknown quest): dropped, the last phrase stays.
    feed(77, dc::DistributedToon::k_setSCToontask, 0, 65000, 1000, 0, 0, false);
    assert(!strcmp(t.chat, "I need to defeat a Flunky."));
    // Truncated payloads never publish.
    t.chat[0] = 0;
    for (uint32_t len = 6; len < 6 + 13; len++) {
        feed(77, dc::DistributedToon::k_setSCToontask, 0, 101, 1000, 0, 0, false, len);
        assert(t.chat[0] == 0);
    }

    // Whisper to us.
    const int before = client.numWhispers();
    feed(42, dc::DistributedToon::k_setWhisperSCToontaskFrom, 77, 101, 1000, 1, 1, true);
    assert(client.numWhispers() == before + 1);
    const Whisper& w = client.whisperAt(client.numWhispers() - 1);
    assert(w.kind == WhisperKind::ToonTask && w.fromId == 77 && !strcmp(w.text, "I need to see an HQ Officer."));

    // Outgoing: setSCToontask(u32 taskId, u32 toNpc, u32 progress, u8 msgIndex) on our own avatar.
    assert(client.sendSCToontask(101, 1000, 1, 1));
    const std::vector<uint8_t>& s = transport.last;
    assert(s.size() == 2 + 4 + 2 + 13);
    DatagramReader r(s.data(), uint32_t(s.size()));
    assert(r.u16() == msg::CLIENT_OBJECT_SET_FIELD && r.u32() == 42 && r.u16() == dc::DistributedToon::k_setSCToontask);
    assert(r.u32() == 101 && r.u32() == 1000 && r.u32() == 1 && r.u8() == 1 && r.ok() && r.remaining() == 0);

    assert(client.sendWhisperSCToontask(77, 101, 1000, 1, 1, "I need to see an HQ Officer."));
    DatagramReader r2(transport.last.data(), uint32_t(transport.last.size()));
    assert(r2.u16() == msg::CLIENT_OBJECT_SET_FIELD && r2.u32() == 77 &&
           r2.u16() == dc::DistributedToon::k_setWhisperSCToontaskFrom);
    assert(r2.u32() == 42 && r2.u32() == 101 && r2.u32() == 1000 && r2.u32() == 1 && r2.u8() == 1 && r2.ok() &&
           r2.remaining() == 0);
    assert(!client.sendWhisperSCToontask(99, 101, 1000, 1, 1, nullptr)); // not a toon we can see
    strcpy(t.name, "Walker");
    listBounds();
    eventBounds();
    whisperBounds();
    std::puts("sc_test client: Friends list, invites, event overflow and whisper history PASS");
    client.state_ = State::Idle;
    assert(!client.sendSCToontask(101, 1000, 1, 1));
    client.stop();
    std::printf("sc_test client: setSCToontask rx/tx, whisper rx/tx, truncation PASS\n");
}
