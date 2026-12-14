#include "core/gpu_sync.h"
#include "world/trolley.h"
#include "ui/balloons.h"
#include "render/ui_font.h"
#include "world/toon_avatar.h"

#include <cmath>

#include "core/log.h"
#include "world/collision.h"

namespace tt::world {

namespace {

constexpr float kDegToRad = 3.14159265f / 180.0f;
constexpr float kCountdownSec = 10.0f; // TrolleyConstants.TROLLEY_COUNTDOWN_TIME
constexpr float kSphereRadius = 15.756f;
// The parked car in station space (DistributedTrolley enter track ends at (15, 14, -1)).
constexpr float kCarZ = -1.0f;

struct Station {
    u32 hood;
    float x, y, z, h;
};
// DNA placement of prop_trolley_station per playground (trolley.md 1.3).
const Station kStations[] = {
    {2000, -120.945f, -77.5626f, 0.525f, 128.0f}, {1000, -25.0f, -90.0f, 5.67f, 180.0f},
    {5000, 8.37f, 222.32f, 10.0f, 0.0f},          {4000, -54.0463f, 55.8937f, 6.5f, 45.0f},
    {3000, 52.5f, 55.8f, 6.15f, -70.0f},          {9000, 64.0f, -105.2f, 0.0f, -180.0f},
};

} // namespace

void TrolleyRide::setZone(u32 zoneId) {
    has_ = false;
    seat_ = -1;
    inSphere_ = requested_ = false;
    if (zoneId % 1000 != 0) return; // playgrounds only
    for (const Station& s : kStations) {
        if (s.hood != zoneId) continue;
        has_ = true;
        hood_ = s.hood;
        px_ = s.x, py_ = s.y, pz_ = s.z, ph_ = s.h;
        sphereY_ = s.hood == 5000 ? 13.88f : 14.88f;
    }
    // The car (196 KB linear) stays resident through its hood's streets and interiors, so coming
    // back to the playground reads nothing (95 ms of the TTC load frame in Old Azahar). Another
    // hood, a Cog HQ or the Toontorial frees it.
    const u32 hood = zoneId < 10000 ? zoneId - zoneId % 1000 : 0;
    if (carHood_ && carHood_ != hood) {
        ::tt::gpu::frameSync();
        car_.unload();
        carHood_ = 0;
    }
    if (has_ && !carHood_) {
        char path[80];
        snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%lu_trolley.ttm", static_cast<unsigned long>(hood_));
        car_.load(path); // absent on older SD sets: the car stays baked into the zone then
        carHood_ = hood_;
    }
}

void TrolleyRide::carPos(const net::Client& client, u32 nowMs, float* x, float* y, float* z, bool* visible) const {
    // DistributedTrolley: parked at (15.751, 14.1588, -0.9846); enter (-20,14,-1)->(15,14,-1) in
    // 2 s easeOut; leave (15,14,-1)->(50,14,-1) in 5 s easeIn; gone while Off.
    *x = 15.751f, *y = 14.1588f, *z = -0.984615f;
    *visible = true;
    const net::Trolley* t = client.trolley();
    if (!t) return;
    const float el = static_cast<s32>(nowMs - t->stateStartMs) / 1000.0f;
    if (t->state == net::TrolleyState::Entering) {
        float f = el / 2.0f;
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        f = 1.0f - (1.0f - f) * (1.0f - f); // easeOut
        *x = -20.0f + 35.0f * f, *y = 14.0f, *z = -1.0f;
    } else if (t->state == net::TrolleyState::Leaving) {
        float f = el / 5.0f;
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        f = f * f; // easeIn
        *x = 15.0f + 35.0f * f, *y = 14.0f, *z = -1.0f;
    } else if (t->state == net::TrolleyState::Off) {
        *visible = false;
    }
}

void TrolleyRide::draw(render::Renderer& renderer, const net::Client& client, u32 nowMs) {
    if (!has_ || !car_.loaded()) return;
    bool visible;
    carPos(client, nowMs, &carX_, &carY_, &carZ_, &visible);
    const net::Trolley* t = client.trolley();
    leaveSec_ = t && t->state == net::TrolleyState::Leaving ? static_cast<s32>(nowMs - t->stateStartMs) / 1000.0f : -1.0f;
    if (!visible) return;
    float wx, wy, wz;
    toWorld(carX_, carY_, carZ_, &wx, &wy, &wz);
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, wx, wy, wz, true);
    Mtx_RotateZ(&m, (ph_ + 90.0f) * kDegToRad, true); // station H, then the car's own H 90
    renderer.drawModel(car_, m);
}

void TrolleyRide::toWorld(float sx, float sy, float sz, float* wx, float* wy, float* wz) const {
    const float c = cosf(ph_ * kDegToRad), s = sinf(ph_ * kDegToRad);
    *wx = px_ + sx * c - sy * s;
    *wy = py_ + sx * s + sy * c;
    *wz = pz_ + sz;
}

void TrolleyRide::seatPose(float* x, float* y, float* z, float* h) const {
    // DistributedTrolley.fillSlot: the toon ends sitting at (-3.9, -4.5 + 3i, 3.0) in car space, H 90.
    const int i = seat_ < 0 ? 0 : seat_;
    // Car space is rotated H 90 in the station: car-space (cx, cy) is station (-cy, cx) from the car.
    const float cx = -3.9f, cy = -4.5f + 3.0f * i;
    toWorld(carX_ - cy, carY_ + cx, carZ_ + 3.0f, x, y, z); // rides with the car
    *h = ph_ + 90.0f + 90.0f;
}

void TrolleyRide::exitPose(int seat, float* x, float* y, float* z, float* h) const {
    toWorld(21.0f - 3.0f * seat, -5.0f, 0.02f, x, y, z);
    *h = ph_ - 90.0f;
}

void TrolleyRide::camera(C3D_FVec* eye, C3D_FVec* target) const {
    // Trolley.py: enterBoarding puts the camera (parented to the car) at (-35, 0, 8), H -90, level;
    // enterTrolleyLeaving eases it to (0, 18.55, 3.75), H -180, over 3 s while the car pulls out.
    float cx = -35.0f, cy = 0.0f, cz = 8.0f, h = -90.0f;
    if (leaveSec_ >= 0.0f) {
        float f = leaveSec_ / 3.0f;
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        f = f * f * (3.0f - 2.0f * f); // easeInOut
        cx += (0.0f - cx) * f, cy += (18.55f - cy) * f, cz += (3.75f - cz) * f, h += (-180.0f - h) * f;
    }
    const float fx = -sinf(h * kDegToRad), fy = cosf(h * kDegToRad); // Panda H forward, car space
    // Car space is rotated H 90 in the station: car-space (x, y) is station (-y, x) from the car.
    float ex, ey, ez, tx, ty, tz;
    toWorld(carX_ - cy, carY_ + cx, carZ_ + cz, &ex, &ey, &ez);
    toWorld(carX_ - (cy + fy * 10.0f), carY_ + (cx + fx * 10.0f), carZ_ + cz, &tx, &ty, &tz);
    *eye = FVec3_New(ex, ey, ez);
    *target = FVec3_New(tx, ty, tz);
}

void TrolleyRide::draw2D(const net::Client& client, const C3D_Mtx& proj, const C3D_Mtx& view, u32 nowMs) {
    const net::Trolley* t = client.trolley();
    if (!has_ || !t || t->state != net::TrolleyState::WaitCountdown) return;
    // timerTask: str(int(duration - elapsed)), starting from '10'.
    const float left = kCountdownSec - static_cast<s32>(nowMs - t->stateStartMs) / 1000.0f;
    const int secs = left > 0.0f ? static_cast<int>(left) : 0;
    if (!clockBuf_) clockBuf_ = C2D_TextBufNew(16);
    if (!clockBuf_) return;
    if (secs != clockShown_) {
        char text[8];
        snprintf(text, sizeof(text), "%d", secs);
        C2D_TextBufClear(clockBuf_);
        render::textParseSign(&clockText_, clockBuf_, text);
        C2D_TextOptimize(&clockText_);
        clockShown_ = secs;
    }
    constexpr float kScale = 3.02f, kFontLinePx = 30.0f, kBaseline = 0.8f; // render/ui_font.h line height
    float wx, wy, wz, sx, sy, depth, ux, uy;
    toWorld(15.86f, 13.82f, 11.68f, &wx, &wy, &wz);
    if (!ui::projectToScreen(proj, view, wx, wy, wz, &sx, &sy, &depth, 300.0f) || depth <= 0.0f) return;
    if (!ui::projectToScreen(proj, view, wx, wy, wz + kScale, &ux, &uy, nullptr, 400.0f)) return;
    const float linePx = std::sqrt((ux - sx) * (ux - sx) + (uy - sy) * (uy - sy));
    if (linePx < 2.0f) return;
    const float scale = linePx / kFontLinePx;
    float w = 0.0f;
    C2D_TextGetDimensions(&clockText_, scale, scale, &w, nullptr);
    C2D_DrawText(&clockText_, C2D_WithColor, sx - w * 0.5f, sy - kBaseline * kFontLinePx * scale, 0.5f, scale, scale,
                 C2D_Color32f(0.9f, 0.1f, 0.1f, 1.0f));
}

int TrolleyRide::countdown(const net::Client& client, u32 nowMs) const {
    const net::Trolley* t = client.trolley();
    if (!t || t->state != net::TrolleyState::WaitCountdown) return -1;
    const float left = kCountdownSec - static_cast<s32>(nowMs - t->stateStartMs) / 1000.0f;
    return left > 0 ? static_cast<int>(left) : 0;
}

void TrolleyRide::update(net::Client& client, float x, float y, float z, int hp, u32 nowMs) {
    if (!has_ || seat_ >= 0) return;
    const net::Trolley* t = client.trolley();
    float cx, cy, cz;
    toWorld(16.19f, sphereY_, 3.57f, &cx, &cy, &cz);
    // GravityWalker's event sphere (AGENTS.md): centre r - 0.1 above the feet, radius r * 1.04.
    const float r = kToonRadius;
    const float dx = x - cx, dy = y - cy, dz = z + r - 0.1f - cz;
    const bool inside = dx * dx + dy * dy + dz * dz < (kSphereRadius + r * 1.04f) * (kSphereRadius + r * 1.04f);
    const bool waiting = t && (t->state == net::TrolleyState::WaitEmpty || t->state == net::TrolleyState::WaitCountdown);
    if (requested_ && nowMs - requestMs_ > 5000) requested_ = false; // no answer: allow another try
    if (inside && !inSphere_ && waiting && !requested_ && z >= pz_ + kCarZ) {
        if (hp <= 0) {
            message_ = "You may not board the trolley until your Laff meter is smiling."; // TrolleyHFAMessage
        } else if (client.sendTrolleyBoard()) {
            requested_ = true;
            requestMs_ = nowMs;
            TT_LOG("trolley: requestBoard");
        }
    }
    inSphere_ = inside;
}

void TrolleyRide::hopOff(net::Client& client) {
    if (seat_ >= 0 && client.sendTrolleyExit()) TT_LOG("trolley: requestExit");
}

void TrolleyRide::handleEvent(const net::Event& ev, net::Client& client, u32 nowMs) {
    (void)nowMs;
    using net::EventType;
    const u32 me = client.avatarId();
    switch (ev.type) {
    case EventType::TrolleyFill:
        if (ev.doId == me) {
            seat_ = ev.arg;
            seatSinceMs_=nowMs;
            requested_ = false; // Trolley.enterBoarded shows only the Hop off button (bottom panel)
            TT_LOG("trolley: seated in %d", seat_);
        }
        break;
    case EventType::TrolleyEmpty:
        if (ev.doId == me && seat_ >= 0) {
            exitSeat_ = seat_;
            seat_ = -1;
            TT_LOG("trolley: off");
        }
        break;
    case EventType::TrolleyReject:
        requested_ = false; // Trolley.handleRejectBoard: no message
        break;
    case EventType::TrolleyMinigameZone:
        if (seat_ >= 0) {
            mgZone_ = ev.doId;
            mgGame_ = static_cast<u16>(ev.arg);
            mgPending_ = true;
            TT_LOG("trolley: off to minigame %u in zone %lu", unsigned(mgGame_), static_cast<unsigned long>(mgZone_));
        }
        break;
    case EventType::TrolleyGone:
        seat_ = -1;
        break;
    default:
        break;
    }
}

bool TrolleyRide::popMinigame(u32* zone, u16* gameId) {
    if (!mgPending_) return false;
    mgPending_ = false;
    seat_ = -1;
    *zone = mgZone_;
    *gameId = mgGame_;
    return true;
}

void TrolleyRide::applyAnimation(ToonAvatar& avatar,u32 nowMs) const {
    if(!seated()) return;
    const float age=clipElapsed(nowMs,seatSinceMs_);
    if(age<22/24.0f) { avatar.playAction(kAnimSitStart,ClipMode::Once);avatar.seek(age); }
    else { avatar.playAction(kAnimSit,ClipMode::Loop);avatar.seek(age-22/24.0f); }
}

} // namespace tt::world
