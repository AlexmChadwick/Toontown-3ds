#include "world/remote_toons.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "ui/projection.h"
#include "world/suits.h"
#include "world/suit_tables.h"
#include "ui/speedchat_data.h"
#include "net/net_platform.h"

namespace tt::world {

namespace {

constexpr float kDegToRad = 3.14159265f / 180.0f;
// Exponential smoothing time constant toward the latest sample. Senders update at
// 5 Hz, so ~0.1 s keeps motion continuous without lagging far behind.
constexpr float kSmoothTau = 0.1f;
// Snap instead of gliding when a toon teleports or we missed many samples.
constexpr float kSnapDistance = 30.0f;
constexpr float kSpeedTau = 0.25f; // smoothing for the derived speed (avoids walk/run flicker)
// The far plane is about 120. Toons inside it stay on LOD 500 (full detail in this
// client; there is no LOD 1000 asset). LOD 250 is the pink low-detail body, and it
// used to switch in at 45 units, which is still "nearby" on a street.
constexpr float kLowLodDistSq = 120.0f * 120.0f;
constexpr float kHighLodDistSq = 100.0f * 100.0f;
constexpr float kMaxBalloonDistSq = 90.0f * 90.0f;


float wrapDeg(float d) {
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

} // namespace

ToonAnim animFromState(const char* state, bool* locomotion) {
    *locomotion = !strcmp(state, "run") || !strcmp(state, "walk") || !strcmp(state, "Happy");
    if (*locomotion) return kAnimNeutral;
    if (!strcmp(state,"Sad")) { *locomotion=true;return kAnimSadNeutral; }
    if (!strcmp(state,"Catching")) { *locomotion=true;return kAnimCatchNeutral; }
    if (!strcmp(state,"CatchEating")) { *locomotion=true;return kAnimCatchEatneutral; }
    if (!strcmp(state,"SitStart")) return kAnimSitStart;
    if (!strcmp(state,"Sit")) return kAnimSit;
    if (!strcmp(state,"swim") || !strcmp(state,"swimhold")) return kAnimSwim;
    if (!strcmp(state,"jumpLand")) return kAnimJumpLand;
    if (!strcmp(state,"jumpSquat")) return kAnimJumpSquat;
    if (!strncmp(state,"jump",4)) return kAnimJumpIdle;
    if (!strcmp(state,"TeleportOut")) return kAnimTeleport;
    if (!strcmp(state,"Died")) return kAnimLose; // Toon.enterDied plays 'lose'
    if (!strcmp(state,"TeleportIn")) return kAnimJump;
    return kAnimNeutral;
}

// Boat-local pose -> world through the boat's matrix (translate * rotateZ), like a node
// parented to it. Without an active boat the local pose is shown as is.
void RemoteToons::updateWorldPose(Remote& r) const {
    if (r.parent == net::kParentDonaldsBoat && boat_ && boat_->active()) {
        const C3D_Mtx& m = boat_->matrix();
        r.wx = m.r[0].x * r.x + m.r[0].y * r.y + m.r[0].z * r.z + m.r[0].w;
        r.wy = m.r[1].x * r.x + m.r[1].y * r.y + m.r[1].z * r.z + m.r[1].w;
        r.wz = m.r[2].x * r.x + m.r[2].y * r.y + m.r[2].z * r.z + m.r[2].w;
        r.wh = wrapDeg(r.h + boat_->heading());
    } else {
        r.wx = r.x, r.wy = r.y, r.wz = r.z, r.wh = r.h;
    }
}

RemoteToons::Remote* RemoteToons::find(u32 doId) {
    for (Remote& r : toons_) {
        if (r.active && r.doId == doId) return &r;
    }
    return nullptr;
}

void RemoteToons::applyDna(Remote& r, const net::RemoteToon& t) {
    ToonDna dna;
    if (t.hasDna && parseNetString(t.dna, net::kDnaSize, &dna)) {
        r.dna = dna;
        r.hasDna = true;
    }
    refreshLook(r);
}

// DistributedToon.setCogIndex: Toon.putOnSuit / takeOffSuit.
void RemoteToons::applyDisguise(Remote& r, const net::RemoteToon& t) {
    memcpy(r.cogTypes, t.cogTypes, sizeof(r.cogTypes));
    memcpy(r.cogParts, t.cogParts, sizeof(r.cogParts));
    memcpy(r.cogLevels, t.cogLevels, sizeof(r.cogLevels));
    r.netSuit = disguiseCode(t.cogIndex, t.cogTypes, t.cogParts, &r.netRental);
}

void RemoteToons::refreshLook(Remote& r) {
    if (!cache_) return;
    if (!cache_->acquire(r.dna, r.lod, &r.look)) {
        // Part missing from the SD set: fall back to the default body.
        cache_->acquire(defaultToonDna(), r.lod, &r.look);
    }
    r.avatar.setLook(&r.look, &cache_->fallback());
}

void RemoteToons::despawn(Remote& r) {
    if (cache_) cache_->release(&r.look);
    r.avatar.cancel();
    r.avatar.setLook(nullptr);
    r.active = false;
    r.gamePlaced = false;
    count_--;
}

void RemoteToons::handleEvent(const net::Event& ev, const net::Client& client) {
    using net::EventType;
    if (ev.type == EventType::LeftZone) {
        clear();
        return;
    }
    const net::RemoteToon* t = client.findToon(ev.doId);
    Remote* r = find(ev.doId);
    switch (ev.type) {
    case EventType::Spawn: {
        if (!t) return;
        if (!r) {
            for (Remote& slot : toons_) {
                if (!slot.active) {
                    r = &slot;
                    break;
                }
            }
            if (!r) return;
            // Despawn has released the old look and cancelled its avatar.
            // A recycled slot must never resume someone else's tunnel or battle.
            *r = Remote{};
            r->active = true;
            r->doId = ev.doId;
            count_++;
        }
        r->x = r->tx = t->x;
        r->y = r->ty = t->y;
        r->z = r->tz = t->z;
        r->h = r->th = t->h;
        r->parent = t->parentToken;
        updateWorldPose(*r);
        snprintf(r->name, sizeof(r->name), "%s", t->name);
        applyDna(*r, *t);
        r->stateAnim = animFromState(t->animState, &r->locomotion);
        r->swimPitch = !strcmp(t->animState, "swim");
        r->avatar.play(r->stateAnim, 1.0f);
        r->stateRate=t->animRate;
        if(t->emoteSerial) { r->emoteSerial=t->emoteSerial;r->avatar.playEmote(t->emoteId,clipElapsed(net::plat::nowMs(),t->emoteMs)); }
        applyDisguise(*r, *t);
        break;
    }
    case EventType::CatchHitBySuit:
        if (r) r->catchFallAge=clipElapsed(net::plat::nowMs(),static_cast<u32>(ev.arg));
        break;
    case EventType::Emote:
        if (r && t && t->emoteSerial!=r->emoteSerial) {
            r->emoteSerial=t->emoteSerial;
            r->avatar.playEmote(t->emoteId,clipElapsed(net::plat::nowMs(),t->emoteMs));
        }
        break;
    case EventType::Despawn:
        if (r) despawn(*r);
        break;
    case EventType::ClearSmoothing:
        if (r && !r->gamePlaced) {
            // Discard the old destination even when the replacement pose
            // arrives in a later network update.
            r->smoothing = Remote::Smoothing::AwaitPose;
            r->tx = r->x, r->ty = r->y, r->tz = r->z, r->th = r->h;
            r->speed = r->gaitSpeed = r->turnRate = 0.0f;
            r->tunnelHasPose = false;
        }
        break;
    case EventType::Pose:
        if (r && t && !r->gamePlaced) { // a game placing this toon owns its pose (placeExternal)
            r->tx = t->x;
            r->ty = t->y;
            r->tz = t->z;
            r->th = t->h;
            if (r->inTunnelTrack) r->tunnelHasPose = true;
            if (r->smoothing == Remote::Smoothing::AwaitPose || t->parentToken != r->parent) {
                // Defer the snap until update so a battle or tunnel can finish
                // its authored pose without interference from this packet.
                r->smoothing = Remote::Smoothing::Snap;
                r->parent = t->parentToken;
            }
        }
        break;
    case EventType::Anim:
        if (r && t) { r->stateAnim = animFromState(t->animState, &r->locomotion); r->stateRate=t->animRate;
                      r->swimPitch = !strcmp(t->animState, "swim"); applyDisguise(*r, *t); }
        break;
    case EventType::TunnelOut:
        if (r && t) {
            r->inTunnelTrack = true;
            r->tunnelHasPose = false;
            r->isTunnelOut = true;
            r->tunnelAge = 0.0f;
            r->tunnelStartX = t->tunnelStartX;
            r->tunnelStartY = t->tunnelStartY;
            r->tunnelOriginX = t->tunnelX;
            r->tunnelOriginY = t->tunnelY;
            r->tunnelOriginZ = t->tunnelZ;
            r->tunnelOriginH = t->tunnelH;
            r->tunnelStraightDur = fmaxf(0.1f, fabsf(t->tunnelStartY - (-6.0f)) / 20.0f);
            r->stateAnim = kAnimRun;
            r->stateRate = 1.0f;
            r->locomotion = false;
        }
        break;
    case EventType::TunnelIn:
        if (r && t) {
            r->inTunnelTrack = true;
            r->tunnelHasPose = false;
            r->isTunnelOut = false;
            r->tunnelAge = 0.0f;
            r->tunnelEndX = t->tunnelEndX;
            r->tunnelOriginX = t->tunnelX;
            r->tunnelOriginY = t->tunnelY;
            r->tunnelOriginZ = t->tunnelZ;
            r->tunnelOriginH = t->tunnelH;
            r->tunnelStraightDur = 0.55f;
            r->stateAnim = kAnimRun;
            r->stateRate = 1.0f;
            r->locomotion = false;
        }
        break;
    case EventType::Name:
        if (r && t) snprintf(r->name, sizeof(r->name), "%s", t->name);
        break;
    case EventType::Dna:
        if (r && t) applyDna(*r, *t);
        break;
    case EventType::Chat:
        if (r && t) {
            r->phrase = t->scIndex >= 0 ? sc::phraseText(static_cast<uint16_t>(t->scIndex)) : t->chat;
            r->phraseAge = 0.0f;
        }
        break;
    default:
        break;
    }
}

void RemoteToons::say(u32 doId, const char* phrase) {
    for (Remote& r : toons_) {
        if (r.active && r.doId == doId) {
            r.phrase = phrase;
            r.phraseAge = 0.0f;
            return;
        }
    }
}

void RemoteToons::clear() {
    for (Remote& r : toons_) {
        if (r.active) despawn(r);
    }
    count_ = 0;
}

void RemoteToons::placeExternal(u32 doId, float x, float y, float z, float h, bool glide) {
    Remote* r = find(doId);
    if (!r) return;
    const bool first = !r->gamePlaced;
    r->tx = x;
    r->ty = y;
    r->tz = z;
    r->th = h;
    r->parent = net::kParentRender;
    r->gamePlaced = true;
    if (!first && glide) return;
    r->x = x;
    r->y = y;
    r->z = z;
    r->h = wrapDeg(h);
    if (first) { // arriving on the stage is not a stride
        r->px = r->x, r->py = r->y, r->ph = r->h;
        r->speed = r->gaitSpeed = r->turnRate = 0.0f;
        r->smoothing = Remote::Smoothing::Follow;
        r->inTunnelTrack = false;
    }
    updateWorldPose(*r);
}

void RemoteToons::setBattlePose(u32 doId, float x, float y, float z, float h, ToonAnim anim, bool once,
                                u32 clipStartMs) {
    Remote* r = find(doId);
    if (!r) return;
    r->x = r->tx = x;
    r->y = r->ty = y;
    r->z = r->tz = z;
    r->h = r->th = h;
    r->parent = net::kParentRender;
    r->battlePosed = true;
    r->battleAnim = anim;
    r->battleOnce = once;
    r->battleClipMs = clipStartMs;
}

void RemoteToons::clearBattlePoses() {
    for (Remote& r : toons_) r.battlePosed = false;
}

void RemoteToons::update(float dt) {
    if (!count_) return;
    const float k = 1.0f - expf(-dt / kSmoothTau);
    const float sk = 1.0f - expf(-dt / kSpeedTau);
    for (Remote& r : toons_) {
        if (!r.active) continue;
        if (r.battlePosed) {
            r.speed = r.gaitSpeed = r.turnRate = 0.0f;
            if (r.battleOnce) {
                r.avatar.playAction(r.battleAnim, ClipMode::Once);
                r.avatar.seek(float(int32_t(net::plat::nowMs() - r.battleClipMs)) / 1000.0f);
            } else {
                r.avatar.play(r.battleAnim, 1.0f);
            }
            r.avatar.setBodyPose(0.0f);
            updateWorldPose(r);
            r.avatar.update(dt);
            r.phraseAge += dt;
            continue;
        }
        // A placed toon already moved, after the last update.
        const float px=r.gamePlaced?r.px:r.x,py=r.gamePlaced?r.py:r.y,ph=r.gamePlaced?r.ph:r.h;
        bool deriveSpeed = dt > 0.0f;
        if (r.inTunnelTrack) {
            r.tunnelAge += dt;
            float lx = 0.0f, ly = 0.0f, lz = 0.025f, lh = 180.0f;
            if (r.isTunnelOut) {
                if (r.tunnelAge < r.tunnelStraightDur && r.tunnelStraightDur > 0.001f) {
                    const float u = r.tunnelAge / r.tunnelStraightDur;
                    lx = r.tunnelStartX;
                    ly = r.tunnelStartY + u * (-6.0f - r.tunnelStartY);
                    lh = 180.0f;
                } else {
                    const float tp = fminf(2.0f, r.tunnelAge - r.tunnelStraightDur);
                    if (tp >= 2.0f) r.inTunnelTrack = false;
                    const float up = tp / 2.0f;
                    const float ul = fminf(1.0f, tp / 1.3333f);
                    const float targetX = 9.0f + (r.tunnelStartX - 9.0f) * 0.4f;
                    const float curPivotX = (r.tunnelStartX + 14.0f) + ul * (targetX - r.tunnelStartX);
                    const float theta = -135.0f * up;
                    const float rad = theta * kDegToRad;
                    lx = -14.0f + curPivotX * cosf(rad);
                    ly = -6.0f + curPivotX * sinf(rad);
                    lh = 180.0f + theta;
                }
            } else {
                // Transition::Arriving faces along the exit, opposite departure.
                lh = 0.0f;
                if (r.tunnelAge < 0.8f) {
                    const float theta = -135.0f;
                    const float rad = theta * kDegToRad;
                    const float curPivotX = r.tunnelEndX + 14.0f;
                    lx = -14.0f + curPivotX * cosf(rad);
                    ly = -6.0f + curPivotX * sinf(rad);
                    lh = theta;
                } else if (r.tunnelAge < 2.8f) {
                    const float up = (r.tunnelAge - 0.8f) / 2.0f;
                    const float theta = -135.0f * (1.0f - up);
                    const float rad = theta * kDegToRad;
                    const float curPivotX = r.tunnelEndX + 14.0f;
                    lx = -14.0f + curPivotX * cosf(rad);
                    ly = -6.0f + curPivotX * sinf(rad);
                    lh = theta;
                } else if (r.tunnelAge < 2.8f + r.tunnelStraightDur) {
                    const float us = (r.tunnelAge - 2.8f) / r.tunnelStraightDur;
                    lx = r.tunnelEndX;
                    ly = -6.0f + us * 11.0f;
                } else {
                    lx = r.tunnelEndX;
                    ly = 5.0f;
                    r.inTunnelTrack = false;
                    r.locomotion = true;
                }
            }
            const float radH = r.tunnelOriginH * kDegToRad;
            r.x = r.wx = r.tunnelOriginX + lx * cosf(radH) - ly * sinf(radH);
            r.y = r.wy = r.tunnelOriginY + lx * sinf(radH) + ly * cosf(radH);
            r.z = r.wz = r.tunnelOriginZ + lz;
            r.h = r.wh = wrapDeg(r.tunnelOriginH + lh);
            // The scripted track already supplies the speed. Its first
            // frame can be far from the previous zone's last broadcast.
            deriveSpeed = false;
            r.speed = r.gaitSpeed = r.inTunnelTrack ? 20.0f : 0.0f;
            r.turnRate = 0.0f;
            if (!r.inTunnelTrack && !r.tunnelHasPose) {
                // A late first sample must not pull us back to the old zone.
                r.tx = r.x, r.ty = r.y, r.tz = r.z, r.th = r.h;
            }
        } else {
            const float dx = r.tx - r.x, dy = r.ty - r.y, dz = r.tz - r.z;
            if (r.smoothing == Remote::Smoothing::Snap ||
                dx * dx + dy * dy + dz * dz > kSnapDistance * kSnapDistance) {
                r.smoothing = Remote::Smoothing::Follow;
                r.x = r.tx;
                r.y = r.ty;
                r.z = r.tz;
                r.h = wrapDeg(r.th);
                // A teleport is a discontinuity, not a very fast stride.
                r.speed = r.gaitSpeed = r.turnRate = 0.0f;
                deriveSpeed = false;
            } else {
                r.x += dx * k;
                r.y += dy * k;
                r.z += dz * k;
                r.h = wrapDeg(r.h + wrapDeg(r.th - r.h) * k);
            }
        }
        if (r.gamePlaced) r.px=r.x,r.py=r.y,r.ph=r.h;
        if (deriveSpeed) {
            // Forward speed along the heading, for Toon.setSpeed-style clip choice.
            float fwd = 0.0f;
            if (r.x != px || r.y != py) {
                const float hr = r.h * kDegToRad;
                fwd = ((r.x - px) * -sinf(hr) + (r.y - py) * cosf(hr)) / dt;
            }
            r.speed += (fwd - r.speed) * sk;
            // Even a steady 8 units/s ranges from 7.06 to 8.53 here at 5 Hz.
            // Filter just the gait choice again, leaving the visible pose untouched.
            r.gaitSpeed += (r.speed - r.gaitSpeed) * sk;
            r.turnRate += (wrapDeg(r.h - ph) / dt - r.turnRate) * sk;
        }
        const ToonLod want=r.distSq>kLowLodDistSq?ToonLod::Low:r.distSq<kHighLodDistSq?ToonLod::High:r.lod;
        if (want!=r.lod) { r.lod=want;refreshLook(r); }
        if (r.catchFallAge<56/54.0f) {
            r.avatar.playAction(kAnimSlipBackward,ClipMode::Once,54/24.0f,12/24.0f,67/24.0f);
            r.avatar.seek(r.catchFallAge);
            r.catchFallAge+=dt;
        } else if (r.locomotion) {
            ToonAnim idle=kAnimNeutral,walk=kAnimWalk,run=kAnimRun;
            float rate=1;
            if (r.stateAnim==kAnimSadNeutral) { idle=kAnimSadNeutral;walk=run=kAnimSadWalk;rate=1.2f; }
            if (r.stateAnim==kAnimCatchNeutral) { idle=kAnimCatchNeutral;walk=run=kAnimCatchRun; }
            if (r.stateAnim==kAnimCatchEatneutral) { idle=kAnimCatchEatneutral;walk=run=kAnimCatchEatnrun; }
            // Keep the current run through small dips between broadcasts. A clear
            // sprint or slow walk takes effect without waiting for the extra filter.
            const float cutoff = r.avatar.anim() == run ? 7.5f : 8.0f;
            if (r.speed >= 10.0f || (r.speed > 6.0f && r.gaitSpeed >= cutoff)) r.avatar.play(run, rate);
            else if (r.speed < -0.5f) r.avatar.play(walk, -1.0f);
            else if (r.speed > 0.5f || fabsf(r.turnRate) > 5.0f) r.avatar.play(walk, rate);
            else r.avatar.play(idle, 1.0f);
        } else if (!r.avatar.emoteActive()) {
            const bool once=r.stateAnim==kAnimJumpSquat || r.stateAnim==kAnimJumpLand ||
                r.stateAnim==kAnimSitStart || r.stateAnim==kAnimTeleport || r.stateAnim==kAnimJump;
            r.avatar.playAction(r.stateAnim,once?ClipMode::Once:ClipMode::Loop,r.stateRate);
        }
        r.avatar.setBodyPose(r.swimPitch ? -89.0f : 0.0f);
        updateWorldPose(r);
        r.avatar.update(dt);
        r.phraseAge += dt;
    }
}

RemoteToons::Visible RemoteToons::selectVisible(float cx, float cy) {
    // Nearest kMax: partial selection over a small array is cheaper than sorting.
    Remote* order[net::kMaxRemoteToons];
    int n = 0;
    for (Remote& r : toons_) {
        if (!r.active) continue;
        r.showName = false;
        r.distSq = (r.wx - cx) * (r.wx - cx) + (r.wy - cy) * (r.wy - cy);
        order[n++] = &r;
    }
    Visible visible{};
    visible.count = n < kMax ? n : kMax;
    for (int i = 0; i < visible.count; i++) {
        int best = i;
        for (int j = i + 1; j < n; j++) {
            if (order[j]->distSq < order[best]->distSq) best = j;
        }
        Remote* tmp = order[i];
        order[i] = order[best];
        order[best] = tmp;

        Remote& r = *order[i];
        r.showName = true;
        visible.slot[i] = static_cast<u8>(&r - toons_);
        visible.project[i] = r.parent != net::kParentDonaldsBoat && !r.battlePosed && !r.inTunnelTrack &&
                             !r.swimPitch && !r.gamePlaced;
    }
    return visible;
}

void RemoteToons::draw(render::Renderer& renderer, const Visible& visible) {
    for (int i = 0; i < visible.count; i++) {
        Remote& r = toons_[visible.slot[i]];
        C3D_Mtx m;
        Mtx_Identity(&m);
        Mtx_Translate(&m, r.wx, r.wy, r.wz, true);
        Mtx_RotateZ(&m, r.wh * kDegToRad, true);
        bool rental = r.netRental;
        const char* suit = suitMode_ == kSuitNet ? r.netSuit : disguiseCode(suitMode_, r.cogTypes, r.cogParts, &rental);
        r.avatar.setDisguise(suit, rental);
        r.shownSuit = suit;
        r.avatar.draw(renderer, m);
    }
}

int RemoteToons::mapPositions(float* xy, int maxOut) const {
    int n = 0;
    for (const Remote& r : toons_) {
        if (!r.active || n >= maxOut) continue;
        xy[2 * n] = r.wx;
        xy[2 * n + 1] = r.wy;
        n++;
    }
    return n;
}

int RemoteToons::shadowPositions(float* xyzs, const Visible& visible) const {
    for (int n = 0; n < visible.count; ++n) {
        const Remote& r = toons_[visible.slot[n]];
        xyzs[4 * n] = r.wx;
        xyzs[4 * n + 1] = r.wy;
        xyzs[4 * n + 2] = r.wz;
        xyzs[4 * n + 3] = r.look.valid() ? r.look.scale : 1.0f;
    }
    return visible.count;
}

void RemoteToons::addBalloons(ui::Balloons& balloons, const C3D_Mtx& proj, const C3D_Mtx& view,
                              const net::Client& net) const {
    for (const Remote& r : toons_) {
        if (!r.active || r.distSq > kMaxBalloonDistSq) continue;
        // A badge or name without its body can cover a nearer Toon's
        // label. Keep speech from every player, including the entire fade.
        if (!r.showName && !ui::Balloons::showingSpeech(r.phrase, r.phraseAge)) continue;
        if (balloons.full()) return; // addSpeaker would discard the rest of this list.
        float sx, sy, depth;
        // Toon.putOnSuit: SuitBaseNameWithLevel ("name / suit / Level n") at the suit's height + 1.3.
        const SuitInfo* suit = nullptr;
        for (const SuitInfo& info : kSuitTypes)
            if (r.shownSuit && !strcmp(info.code, r.shownSuit)) suit = &info;
        const char* name = r.name;
        if (suit) {
            const int dept = suit->dept == 'c' ? 0 : suit->dept == 'l' ? 1 : suit->dept == 'm' ? 2 : 3;
            snprintf(r.suitLabel, sizeof(r.suitLabel), "%s\n%s\nLevel %d", r.name, suit->name, r.cogLevels[dept] + 1);
            name = r.suitLabel;
        }
        const float tagZ = suit ? suit->height + 1.3f : r.look.nametagHeight;
        if (ui::projectToScreen(proj, view, r.wx, r.wy, r.wz + tagZ, &sx, &sy, &depth)) {
            balloons.addSpeaker(sx, sy, name, r.phrase, r.phraseAge, depth, ui::Balloons::kNameColorToon,
                                false, net.badgePlatformFor(r.doId), !suit);
        }
    }
}

const ToonAvatar* RemoteToons::avatar(u32 doId) const {
    for (const Remote& r : toons_)
        if (r.active && r.doId == doId) return &r.avatar;
    return nullptr;
}

} // namespace tt::world
