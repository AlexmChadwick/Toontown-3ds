#include "net/client.h"

#include <cmath>
#include <cstring>

#include "core/log.h"
#include "game/golf_logic.h"
#include "net/msg_types.h"

namespace tt::net {

#define TT_NET_UPDATE(w, doId, cls, field) \
    static_assert((dc::cls::kw_##field & dc::kKwClsend) != 0, #cls "." #field " is not clsend"); \
    beginUpdate(w, doId, dc::cls::k_##field)

namespace {

// Every field this file parses: a DC layout change must fail the build, not the generate.
#define TT_GSIG(cls, field, expect) \
    static_assert(dc::sigEq(dc::cls::sig_##field, expect), #cls "." #field " layout changed")
TT_GSIG(DistributedGolfKart, setGolfCourse, "i8");
TT_GSIG(DistributedGolfKart, setPosHpr, "i16/10,i16/10,i16/10,i16/10,i16/10,i16/10");
TT_GSIG(DistributedGolfKart, setColor, "i16,i16,i16");
TT_GSIG(DistributedGolfKart, setState, "string,i16");
TT_GSIG(DistributedGolfKart, fillSlot0, "u32");
TT_GSIG(DistributedGolfKart, fillSlot3, "u32");
TT_GSIG(DistributedGolfKart, emptySlot0, "u32,i16");
TT_GSIG(DistributedGolfKart, emptySlot3, "u32,i16");
TT_GSIG(DistributedGolfKart, setGolfZone, "u32,u16");
TT_GSIG(DistributedGolfCourse, setGolferIds, "u32[]");
TT_GSIG(DistributedGolfCourse, setCourseId, "i8");
TT_GSIG(DistributedGolfCourse, setCurHoleIndex, "i8");
TT_GSIG(DistributedGolfCourse, setCurHoleDoId, "u32");
TT_GSIG(DistributedGolfCourse, setCourseReady, "i8,i16[],i8");
TT_GSIG(DistributedGolfCourse, setScores, "i16[]");
TT_GSIG(DistributedGolfCourse, avExited, "u32");
TT_GSIG(DistributedGolfCourse, setCourseExit, "");
TT_GSIG(DistributedGolfCourse, setCourseAbort, "u32");
TT_GSIG(DistributedGolfHole, setHoleId, "i8");
TT_GSIG(DistributedGolfHole, setTimingCycleLength, "u32/1000");
TT_GSIG(DistributedGolfHole, setGolfCourseDoId, "u32");
TT_GSIG(DistributedGolfHole, setGolferIds, "u32[]");
TT_GSIG(DistributedGolfHole, golfersTurn, "u32");
TT_GSIG(DistributedGolfHole, golferChooseTee, "u32");
TT_GSIG(DistributedGolfHole, assignRecordSwing, "u32,u32/1000,i32,i32/1000,i32/1000,i32/1000,i32/1000,i32/1000,{u8,u8,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000}[]");
TT_GSIG(DistributedGolfHole, ballMovie2Client,
        "u32/1000,u32,{i16,i32/100000,i32/100000,i32/100000}[],{i16,i32/100000,i32/100000,i32/100000}[],"
        "u16,u16,u16,{u8,u8,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,"
        "i32/100000,i32/100000,i32/100000,i32/100000,i32/100000,i32/100000}[]");
TT_GSIG(DistributedGolfHole, ballMovie2AI, dc::DistributedGolfHole::sig_ballMovie2Client);
#undef TT_GSIG

constexpr uint16_t kMovieEntryBytes = 14; // i16 frame and three fixed i32 components

void readU32Array(DatagramReader& r, uint32_t* out, int cap, int& count) {
    const uint16_t bytes = r.u16();
    count = 0;
    const uint32_t end = r.pos() + bytes;
    while (r.ok() && r.pos() < end) {
        const uint32_t value = r.u32();
        if (count < cap) out[count++] = value;
    }
    if (r.pos() != end) r.fail();
}

void readI16Array(DatagramReader& r, int16_t* out, int cap, int& count) {
    const uint16_t bytes = r.u16();
    count = 0;
    const uint32_t end = r.pos() + bytes;
    while (r.ok() && r.pos() < end) {
        const int16_t value = r.i16();
        if (count < cap) out[count++] = value;
    }
    if (r.pos() != end) r.fail();
}

float fixed(DatagramReader& r, float scale) { return static_cast<float>(r.i32()) / scale; }

} // namespace

bool Client::applyGolfKartField(GolfKart& k, DatagramReader& r, uint16_t fieldId, bool announce) {
    namespace G = dc::DistributedGolfKart;
    if (fieldId == G::k_setGolfCourse) {
        k.courseId = r.i8();
    } else if (fieldId == G::k_setPosHpr) {
        k.x = r.i16() / 10.0f; k.y = r.i16() / 10.0f; k.z = r.i16() / 10.0f;
        k.h = r.i16() / 10.0f; k.p = r.i16() / 10.0f; k.r = r.i16() / 10.0f;
    } else if (fieldId == G::k_setState) {
        r.string(k.state, sizeof(k.state));
        r.i16(); // timestamp: the kart's countdown is drawn from our own clock
        k.stateMs = now_;
    } else if (fieldId >= G::k_fillSlot0 && fieldId <= G::k_fillSlot3) {
        k.slots[fieldId - G::k_fillSlot0] = r.u32();
    } else if (fieldId >= G::k_emptySlot0 && fieldId <= G::k_emptySlot3) {
        k.slots[fieldId - G::k_emptySlot0] = 0;
        r.u32(); r.i16();
    } else if (fieldId == G::k_setColor) {
        for (int16_t& c : k.color) c = r.i16();
    } else if (fieldId == G::k_setGolfZone) {
        k.golfZone = r.u32();
        const uint16_t course = r.u16();
        k.courseId = static_cast<int8_t>(course);
        if (announce) {
            golfZoneKart_ = k.doId;
            pushEvent(EventType::GolfZone, k.golfZone);
        }
    } else {
        skipField(r, fieldId);
    }
    if (announce && r.ok() && fieldId != G::k_setGolfZone) pushEvent(EventType::GolfKartState, k.doId);
    return r.ok();
}

bool Client::applyGolfCourseField(GolfCourse& c, DatagramReader& r, uint16_t fieldId, bool announce) {
    namespace G = dc::DistributedGolfCourse;
    const bool wasExiting = c.exiting;
    if (fieldId == G::k_setGolferIds) {
        readU32Array(r, c.golfers, kGolfMaxGolfers, c.numGolfers);
    } else if (fieldId == G::k_setCourseId) {
        c.courseId = r.i8();
    } else if (fieldId == G::k_setCurHoleIndex) {
        c.currentHole = r.i8();
    } else if (fieldId == G::k_setCurHoleDoId) {
        c.currentHoleDoId = r.u32();
    } else if (fieldId == G::k_setCourseReady) {
        c.numHoles = r.i8();
        int ignored = 0; int16_t holes[32] = {};
        readI16Array(r, holes, 32, ignored);
        c.par = r.i8();
    } else if (fieldId == G::k_setScores) {
        readI16Array(r, c.scores, kGolfMaxGolfers, c.numScores);
    } else if (fieldId == G::k_setReward) {
        skipField(r, fieldId);
        c.reward = true;
    } else if (fieldId == G::k_setCourseExit) {
        c.exiting = true;
    } else if (fieldId == G::k_avExited || fieldId == G::k_setCourseAbort) {
        // Both updates are broadcast. Only abort(0) applies to every golfer.
        const uint32_t avatar = r.u32();
        if (r.ok() && ((avatar && avatar == avatarId_) || (fieldId == G::k_setCourseAbort && !avatar)))
            c.exiting = true;
    } else {
        skipField(r, fieldId);
    }
    TT_LOG("golf: course %u field %u hole %d golfers %d scores %d reward %d exit %d", unsigned(c.doId),
           unsigned(fieldId), int(c.currentHole), c.numGolfers, c.numScores, int(c.reward), int(c.exiting));
    if (fieldId == G::k_setScores) {
        for (int i = 0; i < c.numScores; ++i)
            TT_LOG("golf: score course %u golfer %d strokes %d", unsigned(c.doId), i, int(c.scores[i]));
    }
    if (announce && r.ok() && !wasExiting)
        pushEvent(c.exiting ? EventType::GolfCourseExit : EventType::GolfCourseState, c.doId);
    return r.ok();
}

bool Client::applyGolfHoleField(GolfHole& h, DatagramReader& r, uint16_t fieldId, bool announce) {
    namespace G = dc::DistributedGolfHole;
    if (fieldId == G::k_setHoleId) {
        h.holeId = r.i8();
    } else if (fieldId == G::k_setTimingCycleLength) {
        h.cycleLengthMs = r.u32();
    } else if (fieldId == G::k_setGolfCourseDoId) {
        h.courseDoId = r.u32();
    } else if (fieldId == G::k_setGolferIds) {
        readU32Array(r, h.golfers, kGolfMaxGolfers, h.numGolfers);
    } else if (fieldId == G::k_golfersTurn || fieldId == G::k_golferChooseTee) {
        h.currentGolfer = r.u32();
        h.choosingTee = fieldId == G::k_golferChooseTee;
        h.turnOpen = !h.choosingTee;
        h.recordPending = false;
    } else if (fieldId == G::k_ballMovie2Client) {
        h.pathCount = 0;
        r.u32(); // cycle
        const uint32_t avatar = r.u32();
        const uint16_t movieBytes = r.u16();
        if (movieBytes % kMovieEntryBytes) r.fail();
        const uint16_t count = movieBytes / kMovieEntryBytes;
        // DistributedGolfHoleAI.ballMovie2AI keeps the penultimate position.
        // The trailing frame is a hold, except in a single-frame recording.
        GolfSample landing{};
        for (uint16_t i = 0; r.ok() && i < count; ++i) {
            const GolfSample sample = {static_cast<uint16_t>(r.i16()), fixed(r, 100000.0f),
                                       fixed(r, 100000.0f), fixed(r, 100000.0f)};
            // Keep the visible prefix but still read through to the scored position.
            if (i < kGolfMovieSamples) h.path[i] = sample;
            if (count == 1 || i + 2 == count) landing = sample;
        }
        static_assert(kGolfSpinSamples == golf::kMaxSpinFrames);
        const uint16_t spinBytes = r.u16();
        // Older handhelds send one zero spin per position, sometimes 120.
        // Keep the trajectory even when there is no usable angular track.
        h.spinCount = 0;
        if (spinBytes % kMovieEntryBytes || spinBytes > kGolfSpinSamples * kMovieEntryBytes) {
            r.skip(spinBytes);
        } else {
            h.spinCount = spinBytes / kMovieEntryBytes;
            bool ordered = true;
            for (unsigned i = 0; r.ok() && i < h.spinCount; ++i) {
                h.spin[i] = {static_cast<uint16_t>(r.i16()), fixed(r, 100000.0f),
                             fixed(r, 100000.0f), fixed(r, 100000.0f)};
                if (i && h.spin[i].frame <= h.spin[i - 1].frame) ordered = false;
            }
            if (!ordered) h.spinCount = 0;
        }
        h.ballInFrame = r.u16();
        h.touchedFrame = r.u16();
        h.firstTouchedFrame = r.u16();
        const uint16_t commonBytes = r.u16(); r.skip(commonBytes);
        if (!r.ok() || !count) return r.ok();
        h.pathCount = count < kGolfMovieSamples ? count : kGolfMovieSamples;
        h.movieAvatar = avatar;
        h.ballX = landing.x;
        h.ballY = landing.y;
        h.ballZ = landing.z;
        h.recordPending = h.turnOpen = h.choosingTee = false;
        ++h.swingSeq;
        TT_LOG("golf: movie received hole %u frames %u", unsigned(h.doId), unsigned(count));
    } else if (fieldId == G::k_assignRecordSwing) {
        h.recordAvatar = r.u32();
        h.recordCycleMs = r.u32();
        h.recordPower = r.i32();
        h.ballX = fixed(r, 1000.0f); h.ballY = fixed(r, 1000.0f); h.ballZ = fixed(r, 1000.0f);
        h.recordDirX = fixed(r, 1000.0f); h.recordDirY = fixed(r, 1000.0f);
        const uint16_t commonBytes = r.u16();
        if (commonBytes > sizeof(h.recordCommon)) r.fail();
        const Bytes common = r.fixed(commonBytes);
        h.recordCommonBytes = static_cast<uint16_t>(common.len);
        if (common.len) memcpy(h.recordCommon, common.data, common.len);
        h.recordPending = r.ok();
        h.turnOpen = h.choosingTee = false;
        if (h.recordPending) ++h.recordSeq;
        TT_LOG("golf: recorder assigned hole %u av %u power %ld", unsigned(h.doId), unsigned(h.recordAvatar), long(h.recordPower));
    } else {
        skipField(r, fieldId);
    }
    if (announce && r.ok()) pushEvent(EventType::GolfHoleState, h.doId);
    return r.ok();
}

bool Client::handleGolfEnter(uint32_t doId, uint16_t classId, DatagramReader& r, const uint16_t* req,
                             uint16_t reqCount, bool other) {
    if (classId == dc::DistributedPhysicsWorld::kClassId) {
        for (uint16_t i = 0; i < reqCount && r.ok(); ++i) skipField(r, req[i]);
        if (other) { const uint16_t n = r.u16(); for (uint16_t i = 0; i < n && r.ok(); ++i) skipField(r, r.u16()); }
        return r.ok();
    }
    if (classId == dc::DistributedGolfKart::kClassId) {
        GolfKart tmp{}; tmp.doId = doId;
        bool ok = true;
        for (uint16_t i = 0; i < reqCount && ok; ++i) ok = applyGolfKartField(tmp, r, req[i], false);
        if (ok && other) { const uint16_t n = r.u16(); for (uint16_t i = 0; i < n && ok; ++i) ok = applyGolfKartField(tmp, r, r.u16(), false); }
        if (!ok) return false;
        int slot = -1;
        for (int i = 0; i < kMaxGolfKarts && slot < 0; ++i)
            if (golfKarts_[i].active && golfKarts_[i].doId == doId) slot = i;
        for (int i = 0; i < kMaxGolfKarts && slot < 0; ++i)
            if (!golfKarts_[i].active) slot = i;
        if (slot < 0) { TT_LOG("golf: kart pool full, %u dropped", unsigned(doId)); return true; }
        tmp.active = true; golfKarts_[slot] = tmp; pushEvent(EventType::GolfKartUp, doId); return true;
    }
    if (classId == dc::DistributedGolfCourse::kClassId) {
        GolfCourse tmp{}; tmp.doId = doId;
        bool ok = true;
        for (uint16_t i = 0; i < reqCount && ok; ++i) ok = applyGolfCourseField(tmp, r, req[i], false);
        if (ok && other) { const uint16_t n = r.u16(); for (uint16_t i = 0; i < n && ok; ++i) ok = applyGolfCourseField(tmp, r, r.u16(), false); }
        if (!ok) return false;
        tmp.active = true;
        golfCourse_ = tmp;
        TT_LOG("golf: course arrived %u golfers %d", unsigned(doId), tmp.numGolfers);
        pushEvent(EventType::GolfCourseUp, doId);
        if (tmp.exiting) pushEvent(EventType::GolfCourseExit, doId);
        return true;
    }
    GolfHole tmp{}; tmp.doId = doId;
    bool ok = true;
    for (uint16_t i = 0; i < reqCount && ok; ++i) ok = applyGolfHoleField(tmp, r, req[i], false);
    if (ok && other) { const uint16_t n = r.u16(); for (uint16_t i = 0; i < n && ok; ++i) ok = applyGolfHoleField(tmp, r, r.u16(), false); }
    if (!ok) return false;
    tmp.active = true; golfHole_ = tmp; TT_LOG("golf: hole arrived %u id %d", unsigned(doId), int(tmp.holeId)); pushEvent(EventType::GolfHoleUp, doId); return true;
}

bool Client::handleGolfField(DatagramReader& r, uint32_t doId, uint16_t fieldId) {
    for (GolfKart& k : golfKarts_)
        if (k.active && k.doId == doId) return applyGolfKartField(k, r, fieldId, true);
    if (golfCourse_.active && golfCourse_.doId == doId) return applyGolfCourseField(golfCourse_, r, fieldId, true);
    if (golfHole_.active && golfHole_.doId == doId) return applyGolfHoleField(golfHole_, r, fieldId, true);
    return false;
}

bool Client::handleGolfLeaving(uint32_t doId) {
    for (GolfKart& k : golfKarts_) {
        if (k.active && k.doId == doId) { k = GolfKart{}; pushEvent(EventType::GolfKartState, doId); return true; }
    }
    if (golfCourse_.active && golfCourse_.doId == doId) {
        if (!golfCourse_.exiting) pushEvent(EventType::GolfCourseExit, doId);
        golfCourse_ = GolfCourse{};
        return true;
    }
    if (golfHole_.active && golfHole_.doId == doId) { golfHole_ = GolfHole{}; pushEvent(EventType::GolfHoleState, doId); return true; }
    return false;
}

const GolfKart* Client::golfKart() const {
    const GolfKart* seated = nullptr;
    for (const GolfKart& k : golfKarts_) {
        if (!k.active) continue;
        if (golfZoneKart_ && k.doId == golfZoneKart_) return &k;
        for (uint32_t av : k.slots)
            if (av && av == avatarId_) seated = &k;
    }
    return seated;
}

void Client::clearGolfObjects() {
    for (GolfKart& k : golfKarts_) k = GolfKart{};
    golfZoneKart_ = 0;
    golfCourse_ = GolfCourse{};
    golfHole_ = GolfHole{};
}

bool Client::sendGolfKartBoard(uint32_t kartDoId) {
    bool known = false;
    for (const GolfKart& k : golfKarts_) known = known || (k.active && k.doId == kartDoId);
    if (!known || state_ != State::InZone) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, kartDoId, DistributedGolfKart, requestBoard);
    return finish(w);
}

bool Client::sendGolfKartExit() {
    const GolfKart* k = golfKart();
    if (!k || state_ != State::InZone) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, k->doId, DistributedGolfKart, requestExit);
    return finish(w);
}

bool Client::sendGolfReadyCourse() {
    if (!golfCourse_.active || golfCourse_.exiting) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfCourse_.doId, DistributedGolfCourse, setAvatarReadyCourse);
    return finish(w);
}

bool Client::sendGolfJoined() {
    if (!golfCourse_.active || golfCourse_.exiting) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfCourse_.doId, DistributedGolfCourse, setAvatarJoined);
    if (!finish(w)) return false;
    TT_LOG("golf: course joined %u", unsigned(golfCourse_.doId));
    return true;
}

bool Client::sendGolfReadyHole() {
    if (golfHole_.active) {
        DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
        TT_NET_UPDATE(w, golfHole_.doId, DistributedGolfHole, setAvatarReadyHole);
        return finish(w);
    }
    if (!golfCourse_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfCourse_.doId, DistributedGolfCourse, setAvatarReadyHole);
    return finish(w);
}

bool Client::sendGolfExitCourse() {
    if (!golfCourse_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfCourse_.doId, DistributedGolfCourse, setAvatarExited);
    return finish(w);
}

bool Client::sendGolfDoneReward() {
    if (!golfCourse_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfCourse_.doId, DistributedGolfCourse, setDoneReward);
    return finish(w);
}

bool Client::sendGolfTee(uint8_t tee) {
    if (!golfHole_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfHole_.doId, DistributedGolfHole, setAvatarTee);
    w.u8(tee);
    return finish(w);
}

bool Client::sendGolfSwing(uint32_t elapsedMs, int32_t power, float x, float y, float z, float dirX, float dirY,
                           uint16_t aimCentis) {
    if (!golfHole_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfHole_.doId, DistributedGolfHole, postSwingState);
    // PhysicsWorldBase.getCycleTime wraps the local clock for this layout.
    // Keep integer milliseconds throughout, including at a cycle boundary.
    w.u32(golfHole_.cycleLengthMs ? elapsedMs % golfHole_.cycleLengthMs : 0);
    w.i32(power);
    w.i32(static_cast<int32_t>(x * 1000.0f)); w.i32(static_cast<int32_t>(y * 1000.0f)); w.i32(static_cast<int32_t>(z * 1000.0f));
    w.i32(static_cast<int32_t>(dirX * 1000.0f)); w.i32(static_cast<int32_t>(dirY * 1000.0f));
    w.u16(aimCentis);
    w.u16(0);
    if (!finish(w)) return false;
    TT_LOG("golf: swing sent hole %u power %ld", unsigned(golfHole_.doId), long(power));
    return true;
}

bool Client::sendGolfTurnDone() {
    if (!golfHole_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfHole_.doId, DistributedGolfHole, turnDone);
    return finish(w);
}

bool Client::sendGolfMovie(uint32_t cycleMs, uint32_t avatar, const golf::Movie& movie) {
    // The normal 1 KiB writer cannot fit both tracks. A caller without
    // a reduced spin track can still send the retained samples directly.
    if (!golfHole_.active || !movie.count || movie.count > kGolfMovieSamples ||
        movie.spinCount > golf::kMaxSpinFrames || golfHole_.recordCommonBytes > sizeof(golfHole_.recordCommon)) return false;
    uint8_t packet[28 + 2 * kMovieEntryBytes * kGolfMovieSamples + sizeof(golfHole_.recordCommon)];
    static_assert(sizeof(packet) + 2 <= Connection::kSendRingSize);
    DatagramWriter w(packet, sizeof(packet));
    w.u16(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfHole_.doId, DistributedGolfHole, ballMovie2AI);
    w.u32(cycleMs); w.u32(avatar);
    // A short out-of-bounds rewind can leave only the origin. Stock
    // startBallPlayback reads entries 0 and 1 from both tracks. Append a
    // stationary hold so the scored penultimate point stays the origin.
    const uint16_t count = movie.count == 1 ? 2 : movie.count;
    const uint16_t bytes = static_cast<uint16_t>(count * kMovieEntryBytes);
    w.u16(bytes);
    for (uint16_t i = 0; i < count; ++i) {
        const auto& ball = movie.frames[i < movie.count ? i : 0];
        w.i16(movie.count == 1 ? i : movie.frameIds[i]);
        w.i32(static_cast<int32_t>(ball.x * 100000.0f));
        w.i32(static_cast<int32_t>(ball.y * 100000.0f));
        w.i32(static_cast<int32_t>(ball.z * 100000.0f));
    }
    const bool reduced = movie.spinCount >= 2;
    const uint16_t spins = reduced ? movie.spinCount : count;
    w.u16(spins * kMovieEntryBytes);
    auto angular = [](float value) {
        const float scaled = value * 100000.0f;
        if (!std::isfinite(scaled)) return int32_t(0);
        if (scaled >= float(INT32_MAX)) return int32_t(INT32_MAX);
        if (scaled <= float(INT32_MIN)) return int32_t(INT32_MIN);
        return static_cast<int32_t>(scaled);
    };
    for (uint16_t i = 0; i < spins; ++i) {
        if (reduced) {
            const auto& spin = movie.spin[i];
            w.i16(spin.frame);
            w.i32(angular(spin.x)); w.i32(angular(spin.y)); w.i32(angular(spin.z));
        } else {
            const auto& ball = movie.frames[i < movie.count ? i : 0];
            w.i16(movie.count == 1 ? i : movie.frameIds[i]);
            w.i32(angular(ball.wx)); w.i32(angular(ball.wy)); w.i32(angular(ball.wz));
        }
    }
    w.u16(movie.ballInFrame); w.u16(movie.touchedFrame); w.u16(movie.firstTouchedFrame);
    // Echo the assignment's moving-object state exactly, as GolfHoleBase does.
    w.u16(golfHole_.recordCommonBytes); w.bytes(golfHole_.recordCommon, golfHole_.recordCommonBytes);
    if (!finish(w)) return false;
    TT_LOG("golf: movie sent hole %u frames %u in %u", unsigned(golfHole_.doId), unsigned(count), unsigned(movie.ballInFrame));
    return true;
}

bool Client::sendGolfBallInHole() {
    if (!golfHole_.active) return false;
    DatagramWriter w = beginMessage(msg::CLIENT_OBJECT_SET_FIELD);
    TT_NET_UPDATE(w, golfHole_.doId, DistributedGolfHole, ballInHole);
    return finish(w);
}

#undef TT_NET_UPDATE
} // namespace tt::net
