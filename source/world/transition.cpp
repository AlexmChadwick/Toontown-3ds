// Place transitions: tunnels, building doors, teleports, and death.
#include "world/transition.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "world/collision.h"

namespace tt::world {

namespace {

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
constexpr float kToonForwardSpeed = 20.0f; // 16 * 1.25 (ToonSpeedFactor)
constexpr float kPivotAngle = 135.0f;
constexpr float kPivotDur = 2.0f;
// How long the door movie waits for the AI's answer to requestEnter before going in anyway.
constexpr float kDoorReplyTimeout = 2.0f;
constexpr float kPivotLerpDur = 1.3333333f; // 2.0 * (90 / 135)
constexpr float kTunnelCenterOffset = 9.0f;
constexpr float kTunnelCenterInfluence = 0.6f;
constexpr float kPortalMaxScale = 1.17f;

inline float clamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

inline float easeInOut(float t) {
    t = clamp01(t);
    return t * t * (3.0f - 2.0f * t);
}

inline float easeIn(float t) {
    t = clamp01(t);
    return t * t;
}

// Arriving walks out along local -Y. If that ray hits the building at once and +Y is open,
// the baked heading faces into the mesh (the Toon HQ exit dropped the toon into the walls).
void faceDoorOutside(const CollisionWorld& cw, float* h, float x, float y, float z) {
    if (!cw.loaded() || !h) return;
    const float rad = *h * kDegToRad;
    const float fx = -sinf(rad), fy = cosf(rad); // local +Y in world XY
    const Vec3 origin{x, y, z + 2.0f};
    auto along = [&](float dx, float dy) {
        float t = 1.0f;
        constexpr float kReach = 6.0f;
        const bool struck = cw.cameraRaycast(origin, Vec3{x + dx * kReach, y + dy * kReach, origin.z}, &t);
        return struck ? t : 2.0f;
    };
    const float outWay = along(-fx, -fy); // the walk-out direction
    const float inWay = along(fx, fy);
    if (outWay < 0.45f && inWay > outWay + 0.25f) {
        *h += 180.0f;
        if (*h > 180.0f) *h -= 360.0f;
        TT_LOG("transition: door heading flipped so the walk-out is outside the building");
    }
}

inline float wrapDeg(float d) {
    while (d >= 360.0f) d -= 360.0f;
    while (d < 0.0f) d += 360.0f;
    return d;
}

inline float fitDestAngle2Src(float src, float dest) {
    float diff = dest - src;
    while (diff > 180.0f) diff -= 360.0f;
    while (diff < -180.0f) diff += 360.0f;
    return src + diff;
}

// Convert local (lx, ly, lz) in origin (ox, oy, oz, oh) space to world coordinates.
// Panda heading convention: H=0 is +Y, H=90 is -X, H=180 is -Y, H=270 is +X.
inline void localToWorld(float ox, float oy, float oz, float oh,
                         float lx, float ly, float lz, float lh,
                         float* wx, float* wy, float* wz, float* wh) {
    const float rad = oh * kDegToRad;
    const float c = cosf(rad);
    const float s = sinf(rad);
    *wx = ox + lx * c - ly * s;
    *wy = oy + lx * s + ly * c;
    *wz = oz + lz;
    *wh = wrapDeg(oh + lh);
}

// Convert world point (wx, wy, wz) to local coordinates in origin (ox, oy, oz, oh) space.
inline void worldToLocal(float ox, float oy, float oz, float oh,
                         float wx, float wy, float wz,
                         float* lx, float* ly, float* lz) {
    const float dx = wx - ox;
    const float dy = wy - oy;
    const float rad = oh * kDegToRad;
    const float c = cosf(rad);
    const float s = sinf(rad);
    *lx = dx * c + dy * s;
    *ly = -dx * s + dy * c;
    *lz = wz - oz;
}

} // namespace

void Transition::init() {
    portalModel_.load("romfs:/baked/portal.ttm");
    doorModel_.load("romfs:/baked/door_right.ttm");
    // [interior life: door leaves]
    doorModelLeft_.load("romfs:/baked/door_left.ttm");
    doorHoleRight_.load("romfs:/baked/door_hole_right.ttm");
    doorHoleLeft_.load("romfs:/baked/door_hole_left.ttm");
    // [end interior life: door leaves]

    sfxTeleport_ = tt::audio::loadSfx("romfs:/baked/audio/teleport.tsnd");
    sfxDoorOpen_ = tt::audio::loadSfx("romfs:/baked/audio/door_open.tsnd");
    sfxDoorClose_ = tt::audio::loadSfx("romfs:/baked/audio/door_close.tsnd");
    sfxChqDoorOpen_ = tt::audio::loadSfx("romfs:/baked/audio/chq_door_open.tsnd");   // DistributedCogHQDoor
    sfxChqDoorClose_ = tt::audio::loadSfx("romfs:/baked/audio/chq_door_close.tsnd");
    sfxLose_ = tt::audio::loadSfx("romfs:/baked/audio/enc_lose.tsnd");
}

void Transition::shutdown() {
    portalModel_.unload();
    doorModel_.unload();
    // [interior life: door leaves]
    doorModelLeft_.unload();
    doorHoleRight_.unload();
    doorHoleLeft_.unload();
    for (auto& set : hqModels_)
        for (render::Model& m : set) m.unload();
    hqLoaded_[0] = hqLoaded_[1] = nullptr;
    // [end interior life: door leaves]
    reset();
}

bool Transition::takeDoorReject(const char** message) {
    if (!doorRejected_) return false;
    doorRejected_ = false;
    // FADoorCodes.reasonDict (TTLocalizer FADoorCodes_*); None entries show no dialog.
    static const char* const kReasons[] = {
        nullptr,
        "You need gags! Go talk to Tutorial Tom!",
        "Come back here when you have defeated the Flunky!",
        "Go get your reward from HQ Harry!",
        "Wrong door! Take the other door to the playground!",
        "Wrong way! You need to go to the playground!",
        "Walk up to that Flunky to battle him!",
        "Go get your reward from Toon Headquarters!",
        nullptr,
        "Watch out! There's a Cog in there!",
        "You'll get caught going in there as a Toon! You need to complete your Sellbot Disguise first!",
        "You'll get caught going in there as a Toon! You need to complete your Cashbot Disguise first!",
        "You'll get caught going in there as a Toon! You need to complete your Lawbot Disguise first!",
        "You'll get caught going in there as a Toon! You need to complete your Bossbot Disguise first!",
    };
    constexpr unsigned kReasonCount = sizeof(kReasons) / sizeof(kReasons[0]);
    *message = doorRejectCode_ < kReasonCount ? kReasons[doorRejectCode_] : nullptr;
    return true;
}

void Transition::reset() {
    type_ = TransitionType::None;
    phase_ = TransitionPhase::Idle;
    age_ = 0.0f;
    fadeAlpha_ = 0.0f;
    fadeDir_ = 0;
    fromZone_ = 0;
    targetZone_ = 0;
    doorDoId_ = 0;
    toonScale_ = 1.0f;
    toonVisible_ = true;
    doorActive_ = false;
    portalActive_ = false;
    overrideCam_ = false;
}

void Transition::computeTunnelOrigin(const Exit& exit, const Place& place, const Player& player) {
    // The tunnel model's tunnel_origin (bake_zone.write_points "<tunnel>_origin"), which the
    // upstream tunnel tracks are relative to; the DNA root is only a fallback.
    char originName[80];
    snprintf(originName, sizeof(originName), "%s_origin", exit.name);
    const Place::Point* pt = place.point(originName);
    if (!pt) pt = place.point(exit.name);
    if (pt) {
        tunnelOriginX_ = pt->x;
        tunnelOriginY_ = pt->y;
        tunnelOriginZ_ = pt->z;
        tunnelOriginH_ = pt->h;
    } else {
        // Fallback: place tunnel origin slightly in front of player
        tunnelOriginX_ = player.x();
        tunnelOriginY_ = player.y();
        tunnelOriginZ_ = player.z();
        tunnelOriginH_ = player.headingDeg();
    }
}

void Transition::pickDoorTint(const Place& place) {
    for (float& c : doorTint_) c = 1.0f;
    bool any = false, found = false;
    float best = 2.0f * 2.0f; // the door's own point sits on its origin
    for (int i = 0; i < place.numPoints(); i++) {
        const Place::Point& c = place.pointAt(i);
        if (strncmp(c.name, "color:", 6)) continue;
        any = true;
        const Place::Point* door = place.point(c.name + 6);
        if (!door) continue;
        const float dx = door->x - doorOriginX_, dy = door->y - doorOriginY_, dz = door->z - doorOriginZ_;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 <= best) {
            best = d2;
            found = true;
            doorTint_[0] = c.x;
            doorTint_[1] = c.y;
            doorTint_[2] = c.z;
            doorTint_[3] = c.h;
        }
    }
    doorLeaves_ = found || !any;

    // A Toon HQ door ("<tb|sz><block>:toon_landmark_<hq>_DNARoot/door_<n>" on this origin) swings
    // its own leaves (bake_hq_doors.py), and only where door_flat_<n> paints the closed doors.
    hqDoor_ = nullptr;
    for (int i = 0; i < place.numPoints() && !hqDoor_; i++) {
        const Place::Point& p = place.pointAt(i);
        const char* hq = strstr(p.name, ":toon_landmark_");
        const char* door = strstr(p.name, "_DNARoot/door_");
        if (!hq || !door || strchr(door + 14, '_')) continue;
        const float dx = p.x - doorOriginX_, dy = p.y - doorOriginY_;
        if (dx * dx + dy * dy > 0.25f) continue;
        hq += 15;
        const int n = atoi(door + 14);
        for (const HqDoor& d : kHqDoors) {
            if (d.n == n && strlen(d.hq) == size_t(door - hq) && !strncmp(hq, d.hq, door - hq)) hqDoor_ = &d;
        }
    }
    if (!hqDoor_) return;
    doorLeaves_ = false;
    if (!hqDoor_->flat) {
        hqDoor_ = nullptr;
        return;
    }
    if (hqDoor_->n < 0 || hqDoor_->n > 1) {
        hqDoor_ = nullptr;
        return;
    }
    loadHqDoor(*hqDoor_);
}

void Transition::loadHqDoor(const HqDoor& door) {
    if (door.n < 0 || door.n > 1 || hqLoaded_[door.n] == &door) return;
    static const char* const kParts[4] = {"right", "left", "hole_right", "hole_left"};
    for (int k = 0; k < 4; k++) {
        char path[96];
        snprintf(path, sizeof(path), "romfs:/baked/hq_doors/%s_%d_%s.ttm", door.hq, door.n, kParts[k]);
        hqModels_[door.n][k].unload();
        hqModels_[door.n][k].load(path);
    }
    hqLoaded_[door.n] = &door;
}

void Transition::prepareHqDoors(const Place& place) {
    // Four RomFS reads per door took 36 ms of the frame a Toon walked into a Toon HQ (Old Azahar),
    // and of the card-drop frame after arriving through one. Read the place's HQ doors here, on
    // its load frame behind the card. Called before the frame fence: the frame in flight is the
    // card, which draws no door.
    for (int i = 0; i < place.numPoints(); i++) {
        const char* name = place.pointAt(i).name;
        const char* hq = strstr(name, ":toon_landmark_");
        const char* door = strstr(name, "_DNARoot/door_");
        if (!hq || !door || strchr(door + 14, '_')) continue;
        hq += 15;
        const int n = atoi(door + 14);
        for (const HqDoor& d : kHqDoors) {
            if (d.flat && d.n == n && strlen(d.hq) == size_t(door - hq) && !strncmp(hq, d.hq, door - hq))
                loadHqDoor(d);
        }
    }
}

void Transition::computeDoorOrigin(const Exit& exit, const Place& place, const Player& player) {
    const Place::Point* pt = place.point(exit.name);
    if (exit.doorIndex >= 0 && (!strncmp(exit.name, "tb", 2) || !strncmp(exit.name, "sz", 2))) {
        pt = place.buildingDoorPoint(exit.targetZone % 100, exit.doorIndex);
    }
    if (!pt) {
        char originName[80];
        snprintf(originName, sizeof(originName), "%s_door_origin", exit.name);
        pt = place.point(originName);
    }
    if (!pt && !strncmp(exit.name, "cogdoor_", 8)) {
        // Cog HQ doors: bake_coghq names door_origin_<i> after its root without "_DNARoot".
        char stem[64];
        snprintf(stem, sizeof(stem), "%s", exit.name);
        char* root = strstr(stem, "_DNARoot");
        if (root) *root = '\0';
        pt = place.point(stem);
    }
    if (!pt) {
        // Try matching by block prefix: e.g. exit.name "sz19:..." -> search prefix "sz19:"
        const char* colon = strchr(exit.name, ':');
        if (colon) {
            char prefix[16];
            const size_t plen = static_cast<size_t>(colon - exit.name + 1);
            if (plen < sizeof(prefix)) {
                memcpy(prefix, exit.name, plen);
                prefix[plen] = '\0';
                // The block's door nearest the toon: a Toon HQ has two ("<root>/door_0", "/door_1").
                float best = 1e30f;
                for (int i = 0; i < place.numPoints(); i++) {
                    const Place::Point& p = place.pointAt(i);
                    if (strncmp(p.name, prefix, plen)) continue;
                    const float dx = p.x - player.x(), dy = p.y - player.y();
                    if (dx * dx + dy * dy < best) {
                        best = dx * dx + dy * dy;
                        pt = &p;
                    }
                }
            }
        }
    }
    if (!pt && place.kind() == PlaceKind::Interior) pt = place.point("door_origin");
    if (!pt && place.kind() == PlaceKind::Interior) pt = place.point("door_origin_0");
    // Two-door interiors (the kart shop: DistributedKartShopInterior door_origin_1 / _2) have no _0.
    if (!pt && place.kind() == PlaceKind::Interior) pt = place.pointWithPrefix("door_origin");
    if (pt) {
        doorOriginX_ = pt->x;
        doorOriginY_ = pt->y;
        doorOriginZ_ = pt->z;
        doorOriginH_ = pt->h;
        return;
    }

    // Fallback: derive origin from door trigger in collision
    const CollisionWorld& cw = place.collision();
    const CollTrigger* match = nullptr;
    const char* colon = strchr(exit.name, ':');
    char prefix[16] = {0};
    if (colon) {
        const size_t plen = static_cast<size_t>(colon - exit.name + 1);
        if (plen < sizeof(prefix)) {
            memcpy(prefix, exit.name, plen);
            prefix[plen] = '\0';
        }
    }
    for (int i = 0; i < cw.numTriggers() && !match; i++) {
        const CollTrigger& t = cw.trigger(i);
        if (!strstr(t.name, "door") || !strstr(t.name, "trigger")) continue;
        if (!strcmp(t.owner, exit.name) || (prefix[0] && !strncmp(t.owner, prefix, strlen(prefix)))) {
            match = &t;
        }
    }
    if (match) {
        doorOriginX_ = (match->min[0] + match->max[0]) * 0.5f;
        doorOriginY_ = (match->min[1] + match->max[1]) * 0.5f;
        doorOriginZ_ = match->min[2];
        const float cz = match->min[2] + 2.0f;
        float dx = 0.0f, dy = 1.0f, bestScore = -1.0f;
        for (int i = 0; i < 8; i++) {
            const float a = i * 3.14159265f / 4.0f;
            const float ux = cosf(a), uy = sinf(a);
            float t = 1.0f;
            const float reach = 40.0f;
            cw.cameraRaycast(Vec3{doorOriginX_, doorOriginY_, cz},
                             Vec3{doorOriginX_ + ux * reach, doorOriginY_ + uy * reach, cz}, &t);
            if (t > bestScore) {
                bestScore = t;
                dx = ux;
                dy = uy;
            }
        }
        doorOriginH_ = atan2f(-dx, dy) / kDegToRad;
        return;
    }

    // Fallback to player's current position and heading
    doorOriginX_ = player.x();
    doorOriginY_ = player.y();
    doorOriginZ_ = player.z();
    doorOriginH_ = player.headingDeg();
}

void Transition::startTunnelOut(u32 targetZone, const Exit& exit, const Player& player, const Place& place, net::Client* net) {
    reset();
    type_ = TransitionType::Tunnel;
    phase_ = TransitionPhase::Departing;
    fromZone_ = place.zoneId();
    targetZone_ = targetZone;
    age_ = 0.0f;
    fadeAlpha_ = 0.0f;
    fadeDir_ = 0;

    computeTunnelOrigin(exit, place, player);

    // Compute toon start position in tunnel origin space
    float lz;
    worldToLocal(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_,
                 player.x(), player.y(), player.z(),
                 &tunnelStartX_, &tunnelStartY_, &lz);

    tunnelStartAvH_ = fitDestAngle2Src(wrapDeg(player.headingDeg() - tunnelOriginH_), 180.0f);
    tunnelStraightDur_ = fabsf(tunnelStartY_ - (-6.0f)) / kToonForwardSpeed;
    if (tunnelStraightDur_ < 0.1f) tunnelStraightDur_ = 0.1f;
    tunnelDuration_ = tunnelStraightDur_ + kPivotDur;

    TT_LOG("transition: tunnel out start -> zone %lu (start: %.2f, %.2f, dur: %.2f)",
           static_cast<unsigned long>(targetZone), tunnelStartX_, tunnelStartY_, tunnelDuration_);

    if (net) {
        net->sendTunnelOut(tunnelStartX_, tunnelStartY_, tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_);
        net->sendAnimState("run", 1.0f);
    }
}

void Transition::startDoorOut(u32 targetZone, const Exit& exit, const Player& player, const Place& place, u32 doorDoId, net::Client* net) {
    reset();
    type_ = TransitionType::Door;
    phase_ = TransitionPhase::Departing;
    fromZone_ = place.zoneId();
    fromDoor_ = exit.doorIndex;
    targetZone_ = targetZone;
    doorDoId_ = doorDoId;
    age_ = 0.0f;
    fadeAlpha_ = 0.0f;
    fadeDir_ = 0;
    doorActive_ = true;
    doorSwing_ = 0.0f;

    computeDoorOrigin(exit, place, player);
    pickDoorTint(place);

    float lz = 0.0f;
    worldToLocal(doorOriginX_, doorOriginY_, doorOriginZ_, doorOriginH_,
                 player.x(), player.y(), player.z(),
                 &doorStartX_, &doorStartY_, &lz);

    TT_LOG("transition: door out start -> zone %lu (doId %lu, start: %.2f, %.2f)",
           static_cast<unsigned long>(targetZone), static_cast<unsigned long>(doorDoId),
           doorStartX_, doorStartY_);

    doorAwaitReply_ = false;
    exitDoorDoId_ = 0;
    cogHqDoor_ = !strncmp(exit.name, "cogdoor_", 8);
    doorFromX_ = player.x();
    doorFromY_ = player.y();
    doorFromZ_ = player.z();
    doorFromH_ = player.headingDeg();
    if (net && doorDoId_ != 0) {
        net::Client::DoorReply stale;
        while (net->pollDoorReply(stale)) {
            // Answers to earlier doors were never waited on; only this request's reply counts.
        }
        net->sendDoorRequestEnter(doorDoId_);
        doorAwaitReply_ = true;
    }
    if (net) {
        net->sendAnimState("walk", 1.0f);
    }
    tt::audio::playSfx(cogHqDoor_ ? sfxChqDoorOpen_ : sfxDoorOpen_);
}

void Transition::startTeleportOut(u32 targetZone, const Player& player, net::Client* net) {
    reset();
    type_ = TransitionType::Teleport;
    phase_ = TransitionPhase::Departing;
    targetZone_ = targetZone;
    age_ = 0.0f;
    fadeAlpha_ = 0.0f;
    fadeDir_ = 0;
    toonScale_ = 1.0f;
    toonVisible_ = true;

    // Portal hole appears on the ground where the toon is standing
    portalX_ = player.x();
    portalY_ = player.y();
    portalZ_ = player.z();
    portalScale_ = 0.0f;
    portalActive_ = false;

    TT_LOG("transition: teleport out start -> zone %lu", static_cast<unsigned long>(targetZone));

    if (net) {
        net->sendAnimState("TeleportOut", 1.0f);
    }
}

void Transition::startDied(u32 safezoneId, const Player& player, net::Client* net) {
    (void)net;
    reset();
    type_ = TransitionType::Died;
    phase_ = TransitionPhase::Departing;
    targetZone_ = safezoneId;
    age_ = 0.0f;
    fadeAlpha_ = 0.0f;
    fadeDir_ = 0;
    toonScale_ = 1.0f;
    toonVisible_ = true;

    portalX_ = player.x();
    portalY_ = player.y();
    portalZ_ = player.z();

    TT_LOG("transition: died start -> safezone %lu", static_cast<unsigned long>(safezoneId));
    if (net) {
        net->sendAnimState("Died", 1.0f); // Place.enterDied: b_setAnimState('Died')
    }
}

void Transition::startTeleportIn(const Player& player, net::Client* net) {
    reset();
    type_ = TransitionType::Teleport;
    phase_ = TransitionPhase::Arriving;
    age_ = 0.0f;
    fadeAlpha_ = 0.0f;
    fadeDir_ = 0;
    portalX_ = player.x();
    portalY_ = player.y();
    portalZ_ = player.z();
    portalScale_ = 0.0f;
    portalActive_ = true;
    toonVisible_ = false;

    TT_LOG("transition: teleport in start");

    if (net) {
        net->sendAnimState("TeleportIn", 1.0f);
    }
}

namespace {

// The tunnel that leads back to fromZone, matched like Place::arrival: its zone, or (a street
// tunnel into a Cog HQ) the same street branch. Its tunnel_origin ("<tunnel>_origin") first,
// then its DNA root.
const Place::Point* tunnelBackTo(const Place& place, u32 fromZone) {
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < place.numPoints(); i++) {
            const Place::Point& p = place.pointAt(i);
            if (strncmp(p.name, "linktunnel_", 11)) continue;
            const size_t len = strlen(p.name);
            const bool origin = len > 7 && !strcmp(p.name + len - 7, "_origin");
            const char* zs = strchr(p.name + 11, '_');
            const u32 target = zs ? static_cast<u32>(strtoul(zs + 1, nullptr, 10)) : 0;
            if (target && origin == (pass == 0) &&
                (target == fromZone ||
                 (placeKind(target) == PlaceKind::Street && target - target % 100 == fromZone - fromZone % 100))) {
                return &p;
            }
        }
    }
    return nullptr;
}

} // namespace

void Transition::notifyLoaded(u32 loadedZone, Place& place, Player& player, net::Client* net) {
    phase_ = TransitionPhase::Arriving;
    age_ = 0.0f;
    fadeAlpha_ = 1.0f;
    fadeDir_ = -1; // Fade in from black

    TT_LOG("transition: loaded zone %lu (arriving)", static_cast<unsigned long>(loadedZone));

    const Place::Point* tunnelBack = type_ == TransitionType::Tunnel ? tunnelBackTo(place, fromZone_) : nullptr;
    if (type_ == TransitionType::Tunnel && !tunnelBack) {
        // No tunnel here leads back (the Toontorial's linktunnel_tt_0: HoodMgr.addLinkTunnelHooks
        // sends it with how='teleportIn'). Teleport in at the drop point Place::arrival chose;
        // borrowing another tunnel put the camera inside Goofy Speedway's tires.
        TT_LOG("transition: no tunnel back to zone %lu, teleporting in", static_cast<unsigned long>(fromZone_));
        type_ = TransitionType::Teleport;
    }
    if (type_ == TransitionType::Tunnel) {
        const Place::Point* pt = tunnelBack;
        if (pt) {
            tunnelOriginX_ = pt->x;
            tunnelOriginY_ = pt->y;
            tunnelOriginZ_ = pt->z;
            tunnelOriginH_ = pt->h;
        } else {
            tunnelOriginX_ = player.x();
            tunnelOriginY_ = player.y();
            tunnelOriginZ_ = player.z();
            tunnelOriginH_ = player.headingDeg();
        }
        tunnelEndX_ = 0.0f; // Center exit
        tunnelStraightDur_ = 0.55f; // (5.0 - (-6.0)) / 20.0
        tunnelDuration_ = 2.8f + tunnelStraightDur_;

        // Camera placed inside tunnel entrance looking out
        float cx, cy, cz, ch;
        localToWorld(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_,
                     0.0f, 20.0f, 12.0f, 180.0f, &cx, &cy, &cz, &ch);
        camEye_ = FVec3_New(cx, cy, cz);
        camTarget_ = FVec3_New(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_ + 2.0f);
        overrideCam_ = true;

        if (net) {
            net->sendTunnelIn(tunnelEndX_, tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_);
            net->sendAnimState("run", 1.0f);
        }
    } else if (type_ == TransitionType::Door) {
        // Coming out of a building: the exterior door of that block (interior zone = cell -
        // cell % 100 + 500 + block). Going in: the interior's own door_origin.
        const Place::Point* pt = nullptr;
        const bool leavingInterior = fromZone_ % 1000 >= 500 && loadedZone % 1000 < 500;
        if (leavingInterior && fromDoor_ >= 0) pt = place.buildingDoorPoint(fromZone_ % 100, fromDoor_);
        if (leavingInterior && !pt) pt = place.buildingPoint(fromZone_ % 100);
        if (!leavingInterior && fromDoor_ >= 0 && place.kind() == PlaceKind::Interior) {
            char origin[24];
            snprintf(origin, sizeof(origin), "door_origin_%d", fromDoor_);
            pt = place.point(origin);
        }
        if (!pt) {
            // Cog HQ: door_origin_<i> of the door back to fromZone (bake_coghq names it
            // cogdoor_<fromZone>_<i>; the Sellbot courtyard's four lobby doors pair with door 0).
            char prefix[24];
            snprintf(prefix, sizeof(prefix), "cogdoor_%lu_", static_cast<unsigned long>(fromZone_));
            pt = place.pointWithPrefix(prefix);
        }
        if (!pt) pt = place.point("door_origin");
        if (!pt) pt = place.point("door_origin_0");
        if (pt) {
            doorOriginX_ = pt->x;
            doorOriginY_ = pt->y;
            doorOriginZ_ = pt->z;
            doorOriginH_ = pt->h;
            if (leavingInterior) {
                faceDoorOutside(place.collision(), &doorOriginH_, doorOriginX_, doorOriginY_, doorOriginZ_);
            }
        } else {
            doorOriginX_ = player.x();
            doorOriginY_ = player.y();
            doorOriginZ_ = player.z();
            doorOriginH_ = player.headingDeg();
        }
        pickDoorTint(place);
        doorActive_ = true;
        doorSwing_ = 100.0f; // Closes as toon walks out
        tt::audio::playSfx(cogHqDoor_ ? sfxChqDoorClose_ : sfxDoorClose_);

        if (net) {
            net->sendAnimState("walk", 1.0f);
        }
    } else if (type_ == TransitionType::Teleport || type_ == TransitionType::Died) {
        type_ = TransitionType::Teleport; // Died resumes as teleport-in
        portalX_ = player.x();
        portalY_ = player.y();
        portalZ_ = player.z();
        portalScale_ = 0.0f;
        portalActive_ = true;
        toonVisible_ = false; // Hidden until portal opens at t=0.3s

        if (net) {
            net->sendAnimState("TeleportIn", 1.0f);
        }
    }
}

void Transition::update(float dt, Player& player, Place& place, net::Client* net) {
    (void)place;
    (void)net;
    if (phase_ == TransitionPhase::Idle) return;

    age_ += dt;

    // Handle screen fade alpha
    constexpr float kFadeDur = 0.4f;
    if (fadeDir_ > 0) {
        fadeAlpha_ += dt / kFadeDur;
        if (fadeAlpha_ >= 1.0f) {
            fadeAlpha_ = 1.0f;
            phase_ = TransitionPhase::BlackFrame;
            fadeDir_ = 0;
            TT_LOG("transition: ready to load zone %lu", static_cast<unsigned long>(targetZone_));
            return;
        }
    } else if (fadeDir_ < 0) {
        fadeAlpha_ -= dt / kFadeDur;
        if (fadeAlpha_ <= 0.0f) {
            fadeAlpha_ = 0.0f;
            fadeDir_ = 0;
        }
    }

    if (phase_ == TransitionPhase::Departing) {
        switch (type_) {
        case TransitionType::Tunnel: {
            float lx = 0.0f, ly = 0.0f, lz = 0.025f, lh = 180.0f;
            if (age_ < tunnelStraightDur_) {
                const float u = age_ / tunnelStraightDur_;
                lx = tunnelStartX_;
                ly = tunnelStartY_ + u * (-6.0f - tunnelStartY_);
                const float hu = fminf(1.0f, age_ / (tunnelStraightDur_ * 0.8f));
                lh = tunnelStartAvH_ + hu * (180.0f - tunnelStartAvH_);

                // Camera lerps toward (0, 20, 12) looking at tunnel entrance
                float ecx, ecy, ecz, ech;
                localToWorld(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_,
                             0.0f, 20.0f, 12.0f, 180.0f, &ecx, &ecy, &ecz, &ech);
                camEye_ = FVec3_New(ecx, ecy, ecz);
                camTarget_ = FVec3_New(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_ + 2.0f);
                overrideCam_ = true;
            } else if (age_ < tunnelDuration_) {
                const float tp = age_ - tunnelStraightDur_;
                const float up = tp / kPivotDur;
                const float ul = fminf(1.0f, tp / kPivotLerpDur);
                const float targetX = kTunnelCenterOffset + (tunnelStartX_ - kTunnelCenterOffset) * (1.0f - kTunnelCenterInfluence);
                const float curPivotX = (tunnelStartX_ + 14.0f) + ul * (targetX - tunnelStartX_);
                const float theta = -kPivotAngle * up;
                const float rad = theta * kDegToRad;
                lx = -14.0f + curPivotX * cosf(rad);
                ly = -6.0f + curPivotX * sinf(rad);
                lh = 180.0f + theta;
            }

            float wx, wy, wz, wh;
            localToWorld(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_,
                         lx, ly, lz, lh, &wx, &wy, &wz, &wh);
            player.reset(wx, wy, wz, wh);
            if (overrideCam_) player.overrideCamera(camEye_, camTarget_);

            // Start fade out at duration - 0.5s
            if (age_ >= tunnelDuration_ - 0.5f && fadeDir_ == 0 && fadeAlpha_ < 1.0f) {
                fadeDir_ = 1;
            }
            break;
        }

        case TransitionType::Door: {
            if (doorAwaitReply_ && net) {
                net::Client::DoorReply reply;
                while (net->pollDoorReply(reply)) {
                    if (reply.doorDoId != doorDoId_) continue;
                    doorAwaitReply_ = false;
                    if (reply.rejected) {
                        // DistributedDoor.__basicRejectEnter / __faRejectEnter: no movie, back to walk.
                        const u8 code = reply.rejectCode;
                        TT_LOG("transition: door %lu rejected (FADoorCodes %u)",
                               static_cast<unsigned long>(doorDoId_), unsigned(code));
                        player.reset(doorFromX_, doorFromY_, doorFromZ_, doorFromH_);
                        if (net) net->sendAnimState("neutral", 1.0f);
                        reset();
                        doorRejected_ = true;
                        doorRejectCode_ = code;
                        return;
                    }
                    exitDoorDoId_ = reply.otherDoId;
                }
                if (age_ >= kDoorReplyTimeout) {
                    TT_LOG("transition: no door reply after %.1f s, entering", double(kDoorReplyTimeout));
                    doorAwaitReply_ = false;
                }
            }
            // Door swing: opens between 0.4s and 1.0s
            if (age_ >= 0.4f && age_ < 1.0f) {
                doorSwing_ = easeInOut((age_ - 0.4f) / 0.6f) * 100.0f;
            } else if (age_ >= 1.0f) {
                doorSwing_ = (1.0f - easeInOut(fminf(1.0f, age_ - 1.0f))) * 100.0f;
            }

            // Toon walks forward in door space to (1.5, 2.0, 0.025) over 1.0s
            const float u = easeIn(fminf(1.0f, age_ / 1.0f));
            float lx = doorStartX_ + u * (1.5f - doorStartX_);
            float ly = doorStartY_ + u * (2.0f - doorStartY_);
            float lz = 0.025f;
            float lh = 0.0f; // facing into building

            float wx, wy, wz, wh;
            localToWorld(doorOriginX_, doorOriginY_, doorOriginZ_, doorOriginH_,
                         lx, ly, lz, lh, &wx, &wy, &wz, &wh);
            player.reset(wx, wy, wz, wh);

            // Camera follows behind toon at (0, -8, height)
            float cx, cy, cz, ch;
            localToWorld(doorOriginX_, doorOriginY_, doorOriginZ_, doorOriginH_,
                         0.0f, -8.0f, 4.0f, 0.0f, &cx, &cy, &cz, &ch);
            player.overrideCamera(FVec3_New(cx, cy, cz), FVec3_New(wx, wy, wz + 2.0f));

            // Start fade out at 0.5s, once the AI has let us in.
            if (age_ >= 0.5f && !doorAwaitReply_ && fadeDir_ == 0 && fadeAlpha_ < 1.0f) {
                fadeDir_ = 1;
            }
            break;
        }

        case TransitionType::Teleport: {
            if (age_ >= 0.5f && age_ < 0.5f + dt) {
                tt::audio::playSfx(sfxTeleport_);
            }
            if (age_ >= 1.708f) {
                portalActive_ = true;
                if (age_ < 2.0f) {
                    portalScale_ = easeInOut((age_ - 1.708f) / 0.292f) * kPortalMaxScale;
                } else if (age_ < 3.0f) {
                    portalScale_ = kPortalMaxScale;
                } else {
                    portalScale_ = (1.0f - easeInOut(fminf(1.0f, (age_ - 3.0f) / 0.4f))) * kPortalMaxScale;
                }
            }
            if (age_ >= 3.0f) {
                toonVisible_ = false;
                if (fadeDir_ == 0 && fadeAlpha_ < 1.0f) fadeDir_ = 1;
            }
            break;
        }

        case TransitionType::Died: {
            if (age_ >= 2.0f && age_ < 2.0f + dt) {
                tt::audio::playSfx(sfxLose_);
            }
            if (age_ >= 5.333f) {
                const float su = easeInOut(fminf(1.0f, (age_ - 5.333f) / 1.5f));
                toonScale_ = 1.0f - su * 0.99f;
            }
            if (age_ >= 6.433f && fadeDir_ == 0 && fadeAlpha_ < 1.0f) {
                fadeDir_ = 1;
            }
            break;
        }

        default:
            break;
        }
    } else if (phase_ == TransitionPhase::Arriving) {
        switch (type_) {
        case TransitionType::Tunnel: {
            float lx = 0.0f, ly = 0.0f, lz = 0.025f, lh = 0.0f;
            if (age_ < 0.8f) {
                const float curPivotX = tunnelEndX_ + 14.0f;
                const float theta = -kPivotAngle;
                const float rad = theta * kDegToRad;
                lx = -14.0f + curPivotX * cosf(rad);
                ly = -6.0f + curPivotX * sinf(rad);
                lh = theta;
            } else if (age_ < 2.8f) {
                const float up = (age_ - 0.8f) / kPivotDur;
                const float curPivotX = tunnelEndX_ + 14.0f;
                const float theta = -kPivotAngle * (1.0f - up);
                const float rad = theta * kDegToRad;
                lx = -14.0f + curPivotX * cosf(rad);
                ly = -6.0f + curPivotX * sinf(rad);
                lh = theta;
            } else if (age_ < tunnelDuration_) {
                const float us = (age_ - 2.8f) / tunnelStraightDur_;
                lx = tunnelEndX_;
                ly = -6.0f + us * 11.0f; // straight walk to Y = 5.0
                lh = 0.0f;
            } else {
                lx = tunnelEndX_;
                ly = 5.0f;
                lz = 0.025f;
                lh = 0.0f;
                float wx, wy, wz, wh;
                localToWorld(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_,
                             lx, ly, lz, lh, &wx, &wy, &wz, &wh);
                player.reset(wx, wy, wz, wh);
                if (net) {
                    net->sendAnimState("neutral", 1.0f);
                }
                TT_LOG("transition: tunnel in complete in zone %lu (pos: %.2f, %.2f, %.2f, h: %.1f)",
                       static_cast<unsigned long>(targetZone_), wx, wy, wz, wh);
                reset();
                return;
            }

            float wx, wy, wz, wh;
            localToWorld(tunnelOriginX_, tunnelOriginY_, tunnelOriginZ_, tunnelOriginH_,
                         lx, ly, lz, lh, &wx, &wy, &wz, &wh);
            player.reset(wx, wy, wz, wh);
            if (overrideCam_) player.overrideCamera(camEye_, camTarget_);
            break;
        }

        case TransitionType::Door: {
            if (exitDoorDoId_ && net && net->knowsDoor(exitDoorDoId_) && net->sendDoorRequestExit(exitDoorDoId_)) {
                TT_LOG("transition: requestExit on door %lu", static_cast<unsigned long>(exitDoorDoId_));
                exitDoorDoId_ = 0;
            }
            // Door swings closed from 100 to 0 degrees over 1.0s
            if (age_ < 1.0f) {
                doorSwing_ = (1.0f - easeInOut(age_ / 1.0f)) * 100.0f;
                // Toon walks forward out of door from (-1.5, 0) to (-1.5, -6)
                const float u = easeInOut(age_ / 1.0f);
                float lx = -1.5f;
                float ly = -u * 6.0f;
                float lz = 0.025f;
                float lh = 179.0f;

                float wx, wy, wz, wh;
                localToWorld(doorOriginX_, doorOriginY_, doorOriginZ_, doorOriginH_,
                             lx, ly, lz, lh, &wx, &wy, &wz, &wh);
                player.reset(wx, wy, wz, wh);

                // Camera at (-1.5, 5.0, height) facing 180
                float cx, cy, cz, ch;
                localToWorld(doorOriginX_, doorOriginY_, doorOriginZ_, doorOriginH_,
                             -1.5f, 5.0f, 4.0f, 180.0f, &cx, &cy, &cz, &ch);
                player.overrideCamera(FVec3_New(cx, cy, cz), FVec3_New(wx, wy, wz + 2.0f));
            } else {
                float lx = -1.5f;
                float ly = -6.0f;
                float lz = 0.025f;
                float lh = 179.0f;
                float wx, wy, wz, wh;
                localToWorld(doorOriginX_, doorOriginY_, doorOriginZ_, doorOriginH_,
                             lx, ly, lz, lh, &wx, &wy, &wz, &wh);
                player.reset(wx, wy, wz, wh);
                if (net) {
                    net->sendAnimState("neutral", 1.0f);
                }
                TT_LOG("transition: door in complete in zone %lu (pos: %.2f, %.2f, %.2f, h: %.1f)",
                       static_cast<unsigned long>(targetZone_), wx, wy, wz, wh);
                reset();
                return;
            }
            break;
        }

        case TransitionType::Teleport: {
            portalActive_ = true;
            if (age_ < 0.3f) {
                portalScale_ = easeInOut(age_ / 0.3f) * kPortalMaxScale;
                toonVisible_ = false;
            } else if (age_ < 0.6f) {
                portalScale_ = kPortalMaxScale;
                toonVisible_ = true;
            } else if (age_ < 0.9f) {
                portalScale_ = (1.0f - easeInOut((age_ - 0.6f) / 0.3f)) * kPortalMaxScale;
                toonVisible_ = true;
            } else if (age_ >= 1.3f) {
                if (net) {
                    net->sendAnimState("neutral", 1.0f);
                }
                TT_LOG("transition: teleport in complete in zone %lu", static_cast<unsigned long>(targetZone_));
                reset();
                return;
            }
            break;
        }

        default:
            reset();
            break;
        }
    }
}

void Transition::applyInput(circlePosition& pad, u32& held, u32& down) {
    if (phase_ == TransitionPhase::Idle) return;

    // Lock player controls during transitions
    pad.dx = 0;
    pad.dy = 0;
    held &= ~(KEY_A | KEY_B);
    down &= ~(KEY_A | KEY_B);
}

bool Transition::applyAnimation(ToonAvatar& toon, float dt) {
    (void)dt;
    if (phase_ == TransitionPhase::Idle) return false;

    if (type_ == TransitionType::Tunnel) {
        toon.play(kAnimRun, 1.0f);
        return true;
    }
    if (type_ == TransitionType::Door) {
        toon.play(kAnimWalk, 1.0f);
        return true;
    }
    if (type_ == TransitionType::Teleport) {
        if (phase_ == TransitionPhase::Departing) {
            toon.playAction(kAnimTeleport, ClipMode::Once);
            toon.seek(age_);
            return true;
        } else if (phase_ == TransitionPhase::Arriving) {
            if (age_ < 0.3f) {
                toon.hold(kAnimTeleport, 81.0f / 24.0f);
            } else {
                toon.playAction(kAnimJump, ClipMode::Once, 1.0f, 0.45f);
                toon.seek(age_ - 0.3f);
            }
            return true;
        }
    }
    if (type_ == TransitionType::Died) {
        toon.play(kAnimLose, 1.0f);
        return true;
    }
    return false;
}

bool Transition::isToonVisible() const {
    if (phase_ == TransitionPhase::Idle) return true;
    return toonVisible_;
}

const char* Transition::toonNetworkState() const {
    if (phase_ == TransitionPhase::Idle) return nullptr;
    if (type_ == TransitionType::Teleport) {
        if (phase_ == TransitionPhase::Departing) return "TeleportOut";
        if (phase_ == TransitionPhase::Arriving) return "TeleportIn";
    }
    if (type_ == TransitionType::Tunnel) return "run";
    if (type_ == TransitionType::Door) return "run"; // LocalAvatar sends "run" for all ground locomotion
    if (type_ == TransitionType::Died) return "Died";
    return nullptr;
}

void Transition::drawWorld(render::Renderer& renderer) {
    if (phase_ == TransitionPhase::Idle) return;

    if (portalActive_ && portalScale_ > 0.001f && portalModel_.loaded()) {
        C3D_Mtx m;
        Mtx_Identity(&m);
        Mtx_Translate(&m, portalX_, portalY_, portalZ_ + 0.035f, true);
        Mtx_Scale(&m, portalScale_, portalScale_, portalScale_);
        renderer.drawModel(portalModel_, m);
    }

    // [interior life: door leaves]
    // Each baked leaf has its hinge at its own origin (bake_transitions.bake_door_leaf zeroes the
    // leaf node). In doors_practical that node sits at the hinge, so the leaf is put back there
    // and then turned about it (LerpHprInterval with other=door origin turns the leaf in place).
    // Dropping the hinge offset pivoted both leaves on the door's centre, about 3 units under the
    // floor, where they crossed like folded flaps. DNADoor.setupDoor scales door_origin by 0.8.
    // DistributedDoor opens only the right leaf for the toon going in (enterOpening, h 100) and
    // only the left one for the toon coming out (exitDoorEnterOpening, h -100), and shows that
    // side's black doorFrameHole over the closed leaf the door's flat paints.
    if (doorActive_ && doorLeaves_ && doorSwing_ > 0.01f) {
        static constexpr float kHingeRight[3] = {3.59133f, 0.0f, 3.91298f}; // door_double_round_ur_right
        static constexpr float kHingeLeft[3] = {-3.57716f, 0.0f, 3.07342f}; // door_double_round_ur_left
        const bool out = phase_ == TransitionPhase::Arriving;
        C3D_Mtx door;
        Mtx_Identity(&door);
        Mtx_Translate(&door, doorOriginX_, doorOriginY_, doorOriginZ_, true);
        Mtx_RotateZ(&door, doorOriginH_ * kDegToRad, true);
        Mtx_Scale(&door, 0.8f, 0.8f, 0.8f);
        render::Model& hole = out ? doorHoleLeft_ : doorHoleRight_;
        if (hole.loaded()) renderer.drawModel(hole, door);
        render::Model& leaf = out ? doorModelLeft_ : doorModel_;
        if (leaf.loaded()) {
            const float* hinge = out ? kHingeLeft : kHingeRight;
            C3D_Mtx m = door;
            Mtx_Translate(&m, hinge[0], hinge[1], hinge[2], true);
            Mtx_RotateZ(&m, (out ? -doorSwing_ : doorSwing_) * kDegToRad, true);
            renderer.setBaseTint(doorTint_[0], doorTint_[1], doorTint_[2], doorTint_[3]); // leaf.setColor(doorColor)
            renderer.drawModel(leaf, m);
            renderer.setBaseTint(1.0f, 1.0f, 1.0f, 1.0f);
        }
    }
    // A Toon HQ's own leaves on door_origin_<n> (unscaled), the same sides as above.
    if (doorActive_ && hqDoor_ && doorSwing_ > 0.01f) {
        const bool out = phase_ == TransitionPhase::Arriving;
        C3D_Mtx door;
        Mtx_Identity(&door);
        Mtx_Translate(&door, doorOriginX_, doorOriginY_, doorOriginZ_, true);
        Mtx_RotateZ(&door, doorOriginH_ * kDegToRad, true);
        render::Model& hole = hqModels_[hqDoor_->n][out ? 3 : 2];
        if (hole.loaded()) renderer.drawModel(hole, door);
        render::Model& leaf = hqModels_[hqDoor_->n][out ? 1 : 0];
        if (leaf.loaded()) {
            const float* hinge = out ? hqDoor_->left : hqDoor_->right;
            C3D_Mtx m = door;
            Mtx_Translate(&m, hinge[0], hinge[1], hinge[2], true);
            Mtx_RotateZ(&m, (out ? -doorSwing_ : doorSwing_) * kDegToRad, true);
            renderer.drawModel(leaf, m);
        }
    }
    // [end interior life: door leaves]
}

void Transition::drawFade(render::Renderer& renderer, bool stereo) {
    if (fadeAlpha_ <= 0.001f) return;

    const u8 a = static_cast<u8>(fminf(1.0f, fadeAlpha_) * 255.0f);
    const u32 black = C2D_Color32(0, 0, 0, a);
    const int eyes = stereo ? 2 : 1;
    for (int e = 0; e < eyes; e++) {
        C2D_SceneBegin(e == 0 ? renderer.topLeft() : renderer.topRight());
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        C2D_DrawRectSolid(0, 0, 0.95f, 400, 240, black);
    }
    C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

} // namespace tt::world
