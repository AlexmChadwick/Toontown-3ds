// Friends and whispers (docs/design/friends.md): the "friends" section of tt::net::Client.
//
// On the stock Open Toontown server no FriendManager object is ever generated, so friend
// requests report RequestState::NoManager; whispers and teleport queries still work between
// toons that can see each other.
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "net/client.h"
#include "net/msg_types.h"
#include "quest/quest_text.h"

namespace tt::net {

// Same guard as client.cpp: outgoing fields must be clsend (Astron ejects anything else).
#define TT_NET_UPDATE(w, doId, cls, field)                                                  \
    static_assert((dc::cls::kw_##field & dc::kKwClsend) != 0, #cls "." #field " is not clsend"); \
    beginUpdate(w, doId, dc::cls::k_##field)

namespace {

#define TT_FSIG(cls, field, expect) \
    static_assert(dc::sigEq(dc::cls::sig_##field, expect), #cls "." #field " layout changed")
TT_FSIG(DistributedToon, setFriendsList, "{u32,u8}[]");
TT_FSIG(DistributedToon, friendsNotify, "i32,i8");
TT_FSIG(DistributedToon, setWhisperSCFrom, "u32,u16");
TT_FSIG(DistributedToon, setWhisperSCToontaskFrom, "u32,u32,u32,u32,u8");
TT_FSIG(DistributedToon, setWhisperSCCustomFrom, "u32,u16");
TT_FSIG(DistributedToon, setWhisperSCEmoteFrom, "u32,u16");
TT_FSIG(DistributedToon, setSystemMessage, "u32,string");
TT_FSIG(DistributedToon, teleportQuery, "u32");
TT_FSIG(DistributedToon, teleportResponse, "u32,i8,u32,u32,u32");
TT_FSIG(DistributedToon, teleportGiveup, "u32");
TT_FSIG(FriendManager, friendQuery, "i32");
TT_FSIG(FriendManager, cancelFriendQuery, "i32");
TT_FSIG(FriendManager, inviteeFriendConsidering, "i8,i32");
TT_FSIG(FriendManager, inviteeFriendResponse, "i8,i32");
TT_FSIG(FriendManager, friendConsidering, "i8,i32");
TT_FSIG(FriendManager, friendResponse, "i8,i32");
TT_FSIG(FriendManager, inviteeFriendQuery, "i32,string,blob,i32");
TT_FSIG(FriendManager, inviteeCancelFriendQuery, "i32");
#undef TT_FSIG

constexpr uint32_t kRequestTimeoutMs = 30000;

} // namespace

void Client::friendsReset() {
    friends_ = FriendsState();
}

void Client::friendsUpdate() {
    FriendRequest& q = friends_.request;
    if ((q.state == RequestState::Checking || q.state == RequestState::Asking) && now_ - q.sinceMs > kRequestTimeoutMs) {
        q.state = RequestState::NotAvailable;
        friendsPush(FriendEventType::RequestUpdate, q.targetId);
    }
}

void Client::friendsPush(FriendEventType type, uint32_t doId) {
    // Keep the newest events. Unsigned distance also works across counter wrap.
    if (friends_.evHead - friends_.evTail >= kFriendEventQueue) ++friends_.evTail;
    friends_.events[friends_.evHead++ % kFriendEventQueue] = {type, doId, friends_.logSerial};
}

bool Client::pollFriendEvent(FriendEvent& out) {
    if (friends_.evTail == friends_.evHead) return false;
    out = friends_.events[friends_.evTail++ % kFriendEventQueue];
    return true;
}

const FriendInfo* Client::findFriend(uint32_t doId) const {
    for (int i = 0; i < friends_.numFriends; i++)
        if (friends_.list[i].doId == doId) return &friends_.list[i];
    return nullptr;
}

bool Client::friendsHandleEnter(const dc::ClassDesc& cls, DatagramReader& r, uint32_t doId, const uint16_t* req,
                                uint16_t reqCount, bool other) {
    (void)cls, (void)r, (void)req, (void)reqCount, (void)other;
    if (cls.classId != dc::FriendManager::kClassId) return false;
    friends_.managerId = doId; // no required fields worth keeping
    return true;
}

// Owner-view fields of our own toon (generate and updates).
bool Client::friendsOwnField(DatagramReader& r, uint16_t fieldId) { return friendsHandleSetField(r, avatarId_, fieldId); }

void Client::friendsHandleLeaving(uint32_t doId) {
    if (doId == friends_.managerId) {
        friends_.managerId = 0;
        if (friends_.invite.active) {
            friends_.invite.active = false;
            friendsPush(FriendEventType::InviteCancelled, friends_.invite.inviterId);
        }
    }
    for (int i = 0; i < friends_.numFriends; i++)
        if (friends_.list[i].doId == doId) friends_.list[i].nearby = false;
    if (friends_.request.targetId == doId &&
        (friends_.request.state == RequestState::Checking || friends_.request.state == RequestState::Asking)) {
        friends_.request.state = RequestState::WentAway;
        friendsPush(FriendEventType::RequestUpdate, doId);
    }
}

void Client::friendsLogWhisper(uint32_t otherId, WhisperKind kind, uint16_t index, const char* text) {
    Whisper& w = friends_.log[(friends_.logHead + friends_.logCount) % kWhisperLogLen];
    if (friends_.logCount < kWhisperLogLen) ++friends_.logCount;
    else friends_.logHead = (friends_.logHead + 1) % kWhisperLogLen;
    ++friends_.logSerial;
    const bool outgoing = kind == WhisperKind::Outgoing;
    w = Whisper{};
    w.fromId = outgoing ? avatarId_ : otherId;
    w.toId = outgoing ? otherId : avatarId_;
    w.kind = kind;
    w.index = index;
    w.ms = now_;
    if (const RemoteToon* t = findToon(otherId)) snprintf(w.name, sizeof(w.name), "%s", t->name);
    else if (const FriendInfo* f = findFriend(otherId)) memcpy(w.name, f->name, sizeof(w.name));
    if (text) snprintf(w.text, sizeof(w.text), "%.*s", int(sizeof(w.text)) - 1, text);
    if (!outgoing) friendsPush(FriendEventType::Whisper, otherId);
}

const Whisper* Client::whisperForEvent(const FriendEvent& event) const {
    // The log can wrap before the larger event queue drains, even for one sender.
    const uint32_t age = friends_.logSerial - event.whisperSerial;
    if (event.type != FriendEventType::Whisper || age >= uint32_t(numWhispers())) return nullptr;
    return &whisperAt(numWhispers() - 1 - int(age));
}

bool Client::friendsHandleSetField(DatagramReader& r, uint32_t doId, uint16_t fieldId) {
    if (doId == avatarId_ && avatarId_ != 0) {
        if (fieldId == dc::DistributedToon::k_setWhisperSCFrom || fieldId == dc::DistributedToon::k_setWhisperSCCustomFrom ||
            fieldId == dc::DistributedToon::k_setWhisperSCEmoteFrom) {
            const uint32_t from = r.u32();
            const uint16_t index = r.u16();
            if (!r.ok()) return true;
            const WhisperKind kind = fieldId == dc::DistributedToon::k_setWhisperSCFrom         ? WhisperKind::SpeedChat
                                     : fieldId == dc::DistributedToon::k_setWhisperSCCustomFrom ? WhisperKind::Custom
                                                                                               : WhisperKind::Emote;
            friendsLogWhisper(from, kind, index, nullptr);
            TT_LOG("net: whisper %u from %u", unsigned(index), unsigned(from));
            return true;
        }
        if (fieldId == dc::DistributedToon::k_setWhisperSCToontaskFrom) {
            const uint32_t from = r.u32(), taskId = r.u32(), toNpc = r.u32(), progress = r.u32();
            const uint8_t msgIndex = r.u8();
            if (!r.ok()) return true;
            char text[quest::kScLen];
            if (!quest::decodeScToontask(taskId, toNpc, progress, msgIndex, text, sizeof(text))) return true;
            friendsLogWhisper(from, WhisperKind::ToonTask, 0, text);
            TT_LOG("net: chat rx whisper sctask from %u \"%.80s\"", unsigned(from), text);
            return true;
        }
        if (fieldId == dc::DistributedToon::k_setSystemMessage) {
            const uint32_t about = r.u32();
            char text[kWhisperTextLen];
            r.string(text, sizeof(text));
            if (r.ok()) friendsLogWhisper(about, WhisperKind::System, 0, text);
            return true;
        }
        if (fieldId == dc::DistributedToon::k_setFriendsList) {
            // Take the entire array before replacing the list. Excess entries must
            // still be consumed so the next owner field starts at the right byte.
            constexpr int kEntryBytes = 5; // u32 friendId, u8 friendCode
            const Bytes bytes = r.blob();
            if (!r.ok() || bytes.len % kEntryBytes != 0) {
                r.fail();
                return true;
            }
            DatagramReader entries(bytes.data, bytes.len);
            const int count = int(bytes.len / kEntryBytes);
            friends_.numFriends = count < kMaxFriends ? count : kMaxFriends;
            for (int i = 0; i < friends_.numFriends; ++i) {
                FriendInfo& f = friends_.list[i];
                f = FriendInfo{};
                f.doId = entries.u32();
                f.code = entries.u8();
                if (const RemoteToon* t = findToon(f.doId)) {
                    f.nearby = true;
                    f.hasName = true;
                    snprintf(f.name, sizeof(f.name), "%s", t->name);
                }
            }
            friendsPush(FriendEventType::ListChanged, 0);
            return true;
        }
        if (fieldId == dc::DistributedToon::k_friendsNotify) {
            const int32_t who = r.i32();
            const int8_t status = r.i8();
            if (!r.ok()) return true;
            friends_.notifyStatus = status;
            friendsPush(FriendEventType::Notify, static_cast<uint32_t>(who));
            return true;
        }
        if (fieldId == dc::DistributedToon::k_teleportQuery) {
            // Someone wants to teleport to us. The 3DS client always answers "busy" for now:
            // we cannot hand out a drop point in every zone kind yet (docs/design/friends.md).
            const uint32_t requester = r.u32();
            if (!r.ok()) return true;
            if (findToon(requester) && state_ == State::InZone) {
                DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
                TT_NET_UPDATE(w, requester, DistributedToon, teleportResponse);
                w.u32(avatarId_);
                w.i8(0);
                w.u32(shardId_);
                w.u32(cfg_.zoneId - cfg_.zoneId % 1000);
                w.u32(cfg_.zoneId);
                finish(w);
            }
            friendsPush(FriendEventType::TeleportAsked, requester);
            return true;
        }
        if (fieldId == dc::DistributedToon::k_teleportResponse) {
            TeleportResult t;
            t.avId = r.u32();
            t.available = r.i8();
            t.shardId = r.u32();
            t.hoodId = r.u32();
            t.zoneId = r.u32();
            t.ms = now_;
            if (!r.ok()) return true;
            t.valid = true;
            friends_.teleport = t;
            friendsPush(FriendEventType::TeleportResult, t.avId);
            return true;
        }
        return false;
    }
    if (doId == friends_.managerId && friends_.managerId != 0) {
        FriendRequest& q = friends_.request;
        if (fieldId == dc::FriendManager::k_friendConsidering) {
            const int8_t yesNo = r.i8();
            const int32_t ctx = r.i32();
            if (!r.ok()) return true;
            q.context = ctx;
            q.state = yesNo == 1 ? RequestState::Asking
                      : yesNo == 2 ? RequestState::Already
                      : yesNo == 3 ? RequestState::Self
                      : yesNo == 4 ? RequestState::Ignored
                      : yesNo == 6 ? RequestState::NotAccepting
                      : yesNo == 7 ? RequestState::OtherTooMany
                                   : RequestState::NotAvailable;
            q.sinceMs = now_;
            friendsPush(FriendEventType::RequestUpdate, q.targetId);
        } else if (fieldId == dc::FriendManager::k_friendResponse) {
            const int8_t yesNoMaybe = r.i8();
            r.i32();
            if (!r.ok()) return true;
            q.state = yesNoMaybe == 1 ? RequestState::Yes
                      : yesNoMaybe == 2 ? RequestState::Maybe
                      : yesNoMaybe == 3 ? RequestState::TooMany
                                        : RequestState::No;
            friendsPush(FriendEventType::RequestUpdate, q.targetId);
        } else if (fieldId == dc::FriendManager::k_inviteeFriendQuery) {
            FriendInvite in;
            in.inviterId = static_cast<uint32_t>(r.i32());
            r.string(in.name, sizeof(in.name));
            Bytes b = r.blob();
            in.hasDna = r.ok() && b.len == kDnaSize;
            if (in.hasDna) memcpy(in.dna, b.data, kDnaSize);
            in.context = r.i32();
            if (!r.ok()) return true;
            // There is one pending invite slot. Answer busy without replacing it.
            DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
            TT_NET_UPDATE(w, friends_.managerId, FriendManager, inviteeFriendConsidering);
            w.i8(friends_.invite.active ? 0 : 1);
            w.i32(in.context);
            if (!finish(w) || friends_.invite.active) return true;
            in.sinceMs = now_;
            in.active = true;
            friends_.invite = in;
            if (numFriends() >= kMaxFriends) answerInvite(false);
            else friendsPush(FriendEventType::InviteIn, in.inviterId);
        } else if (fieldId == dc::FriendManager::k_inviteeCancelFriendQuery) {
            const int32_t ctx = r.i32();
            if (r.ok() && friends_.invite.active && friends_.invite.context == ctx) {
                friends_.invite.active = false;
                DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
                TT_NET_UPDATE(w, friends_.managerId, FriendManager, inviteeAcknowledgeCancel);
                w.i32(ctx);
                finish(w);
                friendsPush(FriendEventType::InviteCancelled, friends_.invite.inviterId);
            }
        } else {
            skipField(r, fieldId);
        }
        return true;
    }
    return false;
}

bool Client::sendWhisperSC(uint32_t toDoId, uint16_t msgIndex) {
    if (state_ != State::InZone || !findToon(toDoId)) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, toDoId, DistributedToon, setWhisperSCFrom);
    w.u32(avatarId_);
    w.u16(msgIndex);
    if (!finish(w)) return false;
    TT_LOG("net: chat tx whisper sc %u to %u", unsigned(msgIndex), unsigned(toDoId));
    friendsLogWhisper(toDoId, WhisperKind::Outgoing, msgIndex, nullptr);
    return true;
}

bool Client::sendWhisperSCToontask(uint32_t toDoId, uint32_t taskId, uint32_t toNpc, uint32_t progress,
                                   uint8_t msgIndex, const char* text) {
    if (state_ != State::InZone || !findToon(toDoId)) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, toDoId, DistributedToon, setWhisperSCToontaskFrom);
    w.u32(avatarId_);
    w.u32(taskId);
    w.u32(toNpc);
    w.u32(progress);
    w.u8(msgIndex);
    if (!finish(w)) return false;
    TT_LOG("net: chat tx whisper sctask %u/%u to %u", unsigned(taskId), unsigned(msgIndex), unsigned(toDoId));
    friendsLogWhisper(toDoId, WhisperKind::Outgoing, 0, text);
    return true;
}

bool Client::requestFriend(uint32_t avId) {
    FriendRequest& q = friends_.request;
    q = FriendRequest{};
    q.targetId = avId;
    q.sinceMs = now_;
    if (const RemoteToon* t = findToon(avId)) snprintf(q.targetName, sizeof(q.targetName), "%s", t->name);
    if (!friends_.managerId) {
        q.state = RequestState::NoManager;
        return false;
    }
    if (state_ != State::InZone) return false;
    if (numFriends() >= kMaxFriends) {
        q.state = RequestState::TooMany;
        return false;
    }
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, friends_.managerId, FriendManager, friendQuery);
    w.i32(static_cast<int32_t>(avId));
    if (!finish(w)) return false;
    q.state = RequestState::Checking;
    return true;
}

void Client::cancelFriendRequest() {
    FriendRequest& q = friends_.request;
    if (friends_.managerId && (q.state == RequestState::Checking || q.state == RequestState::Asking)) {
        DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
        TT_NET_UPDATE(w, friends_.managerId, FriendManager, cancelFriendQuery);
        w.i32(q.context);
        finish(w);
    }
    q = FriendRequest{};
}

bool Client::answerInvite(bool accept) {
    FriendInvite& in = friends_.invite;
    if (!in.active || !friends_.managerId) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, friends_.managerId, FriendManager, inviteeFriendResponse);
    // The list can fill while the invitation is pending. Response 3 means full.
    w.i8(numFriends() >= kMaxFriends ? 3 : (accept ? 1 : 0));
    w.i32(in.context);
    in.active = false;
    return finish(w);
}

bool Client::sendTeleportQuery(uint32_t avId) {
    if (state_ != State::InZone || !findToon(avId)) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, avId, DistributedToon, teleportQuery);
    w.u32(avatarId_);
    friends_.teleportAskId = avId;
    return finish(w);
}

void Client::sendTeleportGiveup(uint32_t avId) {
    if (state_ != State::InZone || !findToon(avId)) return;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, avId, DistributedToon, teleportGiveup);
    w.u32(avatarId_);
    finish(w);
}

} // namespace tt::net
