#include "core/gpu_sync.h"
#include "world/cog_interior.h"
#include "world/elevator_pose.h"
#include "world/elevator_text.h"
#include "world/remote_toons.h"

#include <cstdio>
#include <cstring>
#include <cmath>

#include "core/log.h"

namespace tt::world {
namespace {
constexpr float kRadians = 3.14159265f / 180.0f;
constexpr float kSphereRadius = 5.0f; // ElevatorData[ELEVATOR_NORMAL]['collRadius']
constexpr uint32_t kBoardRetryMs = 5000;
constexpr int kInteriorCountdownSec = 90;

bool stateIs(const char* state, const char* value) {
    return !strcmp(state, value);
}

} // namespace

void CogInterior::handleEvent(const net::Event& ev, net::Client& client, uint32_t) {
    if (ev.type == net::EventType::CogInteriorGone) {
        shutdown();
        return;
    }
    if (ev.type != net::EventType::CogInteriorUp && ev.type != net::EventType::CogInteriorState) return;
    const net::CogInterior* i = client.cogInterior();
    if (!i) return;
    syncFloor(i, client.avatarId());
    if (ev.type == net::EventType::CogInteriorUp) client.sendCogInteriorAvatarJoined(interiorDoId_);
}

void CogInterior::syncFloor(const net::CogInterior* i, uint32_t avatar) {
    if (active_ && interiorDoId_ != i->doId) shutdown();
    active_ = true;
    interiorDoId_ = i->doId;
    const bool newState = !stateInitialized_ || strcmp(state_, i->state) != 0 ||
                          lastStateStartMs_ != i->stateStartMs;
    if (newState && !strcmp(i->state, "Elevator") && strcmp(state_, "Elevator") && floor_ + 1 < i->numFloors) {
        ++floor_;
        spawned_ = false;
        elevatorSeat_ = -1;
        requestedBoard_ = inElevatorSphere_ = false;
        TT_LOG("cog_interior: floor %d/%d", floor_ + 1, int(i->numFloors));
    }
    zoneId_ = i->zoneId;
    if (newState) {
        memcpy(state_, i->state, sizeof(state_) - 1);
        state_[sizeof(state_) - 1] = 0;
        TT_LOG("cog_interior: state %s floor %d", state_, floor_ + 1);
        if (!strcmp(state_, "Reward")) {
            victoryZone_ = i->extZoneId;
            victoryBuilding_ = i->buildingDoId;
            TT_LOG("cog_interior: reward, back to zone %u (building %u)", unsigned(victoryZone_),
                   unsigned(victoryBuilding_));
        }
        sentElevatorDone_ = false;
        sentReserveDone_ = false;
        elevatorRidePending_ = !strcmp(state_, "Elevator");
        // Preserve the existing acknowledgement delay independently of rendering.
        elevatorRideDoneMs_ = i->stateStartMs + 6500;
        stateInitialized_ = true;
    }
    lastStateStartMs_ = i->stateStartMs;
    numFloors_ = i->numFloors;
    if (floor_ >= 0 && floor_ != loadedFloor_) loadFloor(floor_);
    entranceSeat_ = -1;
    if (avatar && stateIs(state_, "Elevator")) {
        for (int n = 0; n < i->numToons && n < 8; ++n)
            if (i->toons[n] == avatar) entranceSeat_ = n;
    }
}

void CogInterior::loadFloor(int floor) {
    loadedFloor_ = floor;
    if (!metadataLoaded_) loadMetadata();
    // DistributedSuitInterior chooses its first, middle and final modules by
    // currentFloor, not a cyclic sequence.
    const int layout = layout_ = layoutFor(floor, numFloors_);
    elevatorIn_ = anchorTable_[layout][0];
    elevatorOut_ = anchorTable_[layout][1];
    auto loadRoom = [&](int module) {
        char path[112];
        snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/cogbldg/floor_%d.ttm", module);
        assetBatch_.load(rooms_[module], path);
    };
    loadRoom(layout);
    assetBatch_.load(elevatorCab_, "sdmc:/3ds/toontown3ds/data/cogbldg/elevator_cab.ttm");
    assetBatch_.load(elevatorLeft_, "sdmc:/3ds/toontown3ds/data/cogbldg/elevator_left-door.ttm");
    assetBatch_.load(elevatorRight_, "sdmc:/3ds/toontown3ds/data/cogbldg/elevator_right-door.ttm");
    for (int light = 0; light < 5; ++light) {
        char lightPath[112];
        snprintf(lightPath, sizeof(lightPath),
                 "sdmc:/3ds/toontown3ds/data/cogbldg/elevator_floor_light_%d.ttm", light + 1);
        assetBatch_.load(elevatorFloorLights_[light], lightPath);
    }
    if (floor + 1 < numFloors_) loadRoom(layoutFor(floor + 1, numFloors_));
    char collisionPath[128];
    snprintf(collisionPath, sizeof(collisionPath),
             "sdmc:/3ds/toontown3ds/data/cogbldg/floor_%d.ttc", layout);
    collision_.unload();
    collision_.load(collisionPath);
}

bool CogInterior::loadMetadata() {
    metadataLoaded_ = true;
    Anchor table[3][2]{};
    FILE* file = fopen("sdmc:/3ds/toontown3ds/data/cogbldg/cogbldg.tcb", "rb");
    char magic[4] = {};
    uint16_t version = 0, count = 0;
    bool ok = file && fread(magic, 1, 4, file) == 4 && !memcmp(magic, "TCB1", 4) &&
              fread(&version, sizeof(version), 1, file) == 1 && version == 1 &&
              fread(&count, sizeof(count), 1, file) == 1 && count == 3;
    for (int floor = 0; ok && floor < 3; ++floor) {
        for (int door = 0; ok && door < 2; ++door) {
            float pose[6] = {};
            ok = fread(pose, sizeof(pose), 1, file) == 1;
            for (float v : pose) ok &= std::isfinite(v);
            if (ok) table[floor][door] = {pose[0], pose[1], pose[2], pose[3], true};
        }
    }
    if (file) fclose(file);
    if (ok) memcpy(anchorTable_, table, sizeof(table));
    else TT_LOG("cog_interior: invalid cogbldg.tcb");
    return ok;
}

const net::CogElevator* CogInterior::elevator(const net::Client& client) const {
    const net::CogInterior* interior = client.cogInterior();
    for (int n = 0; n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        // DistributedElevatorIntAI(air, bldg=the interior): its setBldgDoId is the interior's doId.
        if (e.active && e.classId == dc::DistributedElevatorInt::kClassId &&
            (!interior || e.buildingDoId == interior->doId || e.buildingDoId == interior->buildingDoId))
            return &e;
    }
    return nullptr;
}

bool CogInterior::accepting(const net::CogElevator& e) const {
    // DistributedElevator accepts its sphere only in waitEmpty and waitCountdown. Boarding
    // while it is still opening leaves the AI unable to go opening -> allAboard, and the
    // floor never starts. The server owns the slot limit and final transition.
    return stateIs(e.state, "waitEmpty") || stateIs(e.state, "waitCountdown");
}

int CogInterior::countdown(const net::Client& client, uint32_t nowMs) const {
    if (entranceSeat_ >= 0) return -1;
    const net::CogElevator* e = elevator(client);
    if (!e || !stateIs(e->state, "waitCountdown")) return -1;
    const int left = kInteriorCountdownSec - int(int32_t(nowMs - e->stateStartMs) / 1000);
    return left > 0 ? left : 0;
}

void CogInterior::placeRiders(const net::CogInterior& interior, uint32_t avatar, RemoteToons& remotes) const {
    if (!stateIs(state_, "Elevator")) return;
    // DistributedSuitInterior places every rider by index in the original
    // roster, including gaps. Use the one-frame pose override so the body,
    // shadow and name agree and the next battle can take over immediately.
    for (int slot = 0; slot < interior.numToons && slot < 8; ++slot) {
        const uint32_t id = interior.toons[slot];
        float x, y, z, h;
        if (id && id != avatar && seatPose(elevatorIn_, slot, &x, &y, &z, &h))
            remotes.setBattlePose(id, x, y, z, h, kAnimNeutral, false, 0);
    }
}

void CogInterior::update(net::Client& client, RemoteToons& remotes, float x, float y, float z, uint32_t nowMs) {
    const net::CogInterior* i = client.cogInterior();
    if (!i) {
        if (active_) shutdown();
        return;
    }
    syncFloor(i, client.avatarId());
    if (remotes.count()) placeRiders(*i, client.avatarId(), remotes);
    reserveDoor_ = i->reserveDoor;
    reserveDoorMs_ = i->reserveDoorMs;
    if (!boardingLogged_) {
        for (int n = 0; n < net::kMaxCogElevators; ++n) {
            const net::CogElevator& elevator = client.cogElevatorSlot(n);
            if (!elevator.active) continue;
            for (uint32_t avatar : elevator.slots) {
                if (avatar == client.avatarId() && avatar != 0) {
                    TT_LOG("cog_interior: boarded elevator %lu", static_cast<unsigned long>(elevator.doId));
                    boardingLogged_ = true;
                    break;
                }
            }
            if (boardingLogged_) break;
        }
    }
    // The old outbound cab can survive a floor change by several updates.
    const net::CogElevator* e = stateIs(state_, "Elevator") ? nullptr : elevator(client);
    if (e) {
        elevatorDoId_ = e->doId;
        if (strcmp(elevatorState_, e->state) != 0)
            TT_LOG("cog_interior: elevator %lu state %s", static_cast<unsigned long>(e->doId), e->state);
        memcpy(elevatorState_, e->state, sizeof(elevatorState_) - 1);
        elevatorState_[sizeof(elevatorState_) - 1] = 0;
        elevatorStateStartMs_ = e->stateStartMs;
        if (e->rejectSerial != seenReject_) {
            seenReject_ = e->rejectSerial;
            if (e->rejectAvatar == client.avatarId()) {
                requestedBoard_ = false;
                message_ = elevatorRejectText(*e, rejectText_, sizeof(rejectText_));
                TT_LOG("cog_interior: rejectBoard elevator %lu reason %u", static_cast<unsigned long>(e->doId), unsigned(e->rejectReason));
            }
        }
        for (int slot = 0; slot < 8; ++slot) {
            if (e->slots[slot] == client.avatarId() && client.avatarId()) {
                if (elevatorSeat_ != slot) TT_LOG("cog_interior: fillSlot %d elevator %lu", slot, static_cast<unsigned long>(e->doId));
                elevatorSeat_ = slot;
                requestedBoard_ = false;
            }
        }
        if (elevatorSeat_ >= 0 && e->slots[elevatorSeat_] != client.avatarId()) {
            TT_LOG("cog_interior: emptySlot %d elevator %lu", elevatorSeat_, static_cast<unsigned long>(e->doId));
            elevatorSeat_ = -1;
        }
        if (elevatorOut_.valid && elevatorSeat_ < 0) {
            // DistributedElevator.setupElevator: CollisionSphere(0, 5, 0, 5),
            // with GravityWalker's event sphere inflated by the toon radius.
            const float c = cosf(elevatorOut_.h * kRadians), s = sinf(elevatorOut_.h * kRadians);
            const float cx = elevatorOut_.x - 5.0f * s;
            const float cy = elevatorOut_.y + 5.0f * c;
            const float r = kSphereRadius + kToonRadius * 1.04f;
            const float dx = x - cx, dy = y - cy, dz = z + kToonRadius - 0.1f - elevatorOut_.z;
            // The sphere only collides while the doors are open, so a toon already standing in
            // it "enters" when the elevator starts accepting (Panda fires the enter event then).
            const bool inside = dx * dx + dy * dy + dz * dz < r * r && accepting(*e);
            if (inside && !inElevatorSphere_ && !requestedBoard_ &&
                client.sendCogElevatorBoard(e->doId)) {
                requestedBoard_ = true;
                requestedBoardMs_ = nowMs;
                TT_LOG("cog_interior: requestBoard elevator %lu", static_cast<unsigned long>(e->doId));
            }
            inElevatorSphere_ = inside;
        }
    } else {
        elevatorSeat_ = -1;
        elevatorDoId_ = 0;
        inElevatorSphere_ = false;
        elevatorState_[0] = 0;
    }
    if (requestedBoard_ && nowMs - requestedBoardMs_ >= kBoardRetryMs) requestedBoard_ = false;
    if (elevatorRidePending_ && int32_t(nowMs - elevatorRideDoneMs_) >= 0 && !sentElevatorDone_) {
        sentElevatorDone_ = client.sendCogInteriorElevatorDone(i->doId);
        elevatorRidePending_ = false;
        if (sentElevatorDone_) TT_LOG("cog_interior: elevatorDone floor %d", floor_ + 1);
    } else if (!strcmp(state_, "ReservesJoining") && !sentReserveDone_) {
        sentReserveDone_ = client.sendCogInteriorReserveJoinDone(i->doId);
        if (sentReserveDone_) TT_LOG("cog_interior: reserveJoinDone floor %d", floor_ + 1);
    }
}

void CogInterior::handleInput(net::Client& client, uint32_t keysDown) {
    if (!(keysDown & KEY_B) || elevatorSeat_ < 0 || !elevatorDoId_) return;
    const net::CogElevator* e = elevator(client);
    if (e && accepting(*e) && client.sendCogElevatorExit(elevatorDoId_)) {
        TT_LOG("cog_interior: requestExit elevator %lu", static_cast<unsigned long>(elevatorDoId_));
    } else if (client.sendCogInteriorBuildingExit(elevatorDoId_)) {
        TT_LOG("cog_interior: requestBuildingExit");
    }
}

bool CogInterior::elevatorOutPoint(float* x, float* y, float* z, float* h) const {
    if (!active_ || !elevatorOut_.valid) return false;
    const float c = cosf(elevatorOut_.h * kRadians), s = sinf(elevatorOut_.h * kRadians);
    *x = elevatorOut_.x - 3.0f * s;
    *y = elevatorOut_.y + 3.0f * c;
    *z = elevatorOut_.z;
    *h = elevatorOut_.h;
    return true;
}

bool CogInterior::elevatorSeatPose(float* x, float* y, float* z, float* h) const {
    if (entranceSeat_ >= 0) return seatPose(elevatorIn_, entranceSeat_, x, y, z, h);
    return seatPose(elevatorOut_, elevatorSeat_, x, y, z, h);
}

bool CogInterior::seatPose(const Anchor& cab, int slot, float* x, float* y, float* z, float* h) {
    if (slot < 0 || slot >= 8 || !cab.valid) return false;
    // ElevatorConstants.ElevatorPoints (normal car), local to each cab.
    static constexpr float kPoints[8][3] = {
        {-1.5f, 5, .1f}, {1.5f, 5, .1f}, {-2.5f, 3, .1f}, {2.5f, 3, .1f},
        {-3.5f, 5, .1f}, {3.5f, 5, .1f}, {-4, 3, .1f}, {4, 3, .1f},
    };
    const float c = cosf(cab.h * kRadians), s = sinf(cab.h * kRadians);
    const float* p = kPoints[slot];
    *x = cab.x + p[0] * c - p[1] * s;
    *y = cab.y + p[0] * s + p[1] * c;
    *z = cab.z + p[2];
    *h = cab.h + 180.0f;
    return true;
}

bool CogInterior::rideCamera(C3D_FVec* eye, C3D_FVec* target, uint32_t nowMs) const {
    if (!active_ || !elevatorIn_.valid || !stateIs(state_, "Elevator")) return false;
    const float c = cosf(elevatorIn_.h * kRadians), s = sinf(elevatorIn_.h * kRadians);
    const float z = elevatorIn_.z + rideHeight(lastStateStartMs_, nowMs);
    *eye = FVec3_New(elevatorIn_.x - 14 * s, elevatorIn_.y + 14 * c, z);
    *target = FVec3_New(elevatorIn_.x, elevatorIn_.y, z);
    return true;
}

bool CogInterior::spawnPose(float* x, float* y, float* z, float* h) {
    if (!active_ || spawned_ || floor_ < 0) return false;
    spawned_ = true;
    if (entranceSeat_ >= 0 && elevatorIn_.valid) return false;
    if (elevatorIn_.valid) {
        const float c = cosf(elevatorIn_.h * kRadians), s = sinf(elevatorIn_.h * kRadians);
        *x = elevatorIn_.x - 2.0f * s;
        *y = elevatorIn_.y + 2.0f * c;
        *z = elevatorIn_.z;
        *h = elevatorIn_.h;
    } else {
        *x = 0.0f; *y = -10.0f; *z = 0.0f; *h = 0.0f;
    }
    return true;
}

bool CogInterior::battleTarget(const net::Client& client, uint32_t* doId, float* x, float* y,
                               float* z, float* h) const {
    const net::CogInterior* i = client.cogInterior();
    if (!active_ || !i || !i->numSuits) return false;
    *doId = i->suits[0];
    *x = 0.0f; *y = 4.0f; *z = 0.0f; *h = 180.0f;
    return true;
}

bool CogInterior::loadingAssets() const {
    if (!assetBatch_.loading()) return false;
    for (const render::Model* part : {&room(), &elevatorCab_, &elevatorLeft_, &elevatorRight_})
        if (assetBatch_.pending(part)) return true;
    for (const render::Model& light : elevatorFloorLights_)
        if (assetBatch_.pending(&light)) return true;
    return false;
}

void CogInterior::draw(render::Renderer& renderer, uint32_t drawMs) const {
    // Show the floor complete or not at all, never one piece per frame.
    if (!active_ || loadedFloor_ < 0 || !room().loaded() || loadingAssets()) return;
    C3D_Mtx m;
    Mtx_Identity(&m);
    renderer.drawModel(const_cast<render::Model&>(room()), m);
    drawElevator(renderer, elevatorIn_, entranceOpen(state_, lastStateStartMs_, drawMs));
    using Door = net::CogInterior::ReserveDoor;
    const float out = reserveDoor_ == Door::Idle ? elevatorOpen(elevatorState_, elevatorStateStartMs_, drawMs)
                                                 : reserveDoorOpen(reserveDoor_ == Door::Closing, reserveDoorMs_, drawMs);
    drawElevator(renderer, elevatorOut_, out);
}

void CogInterior::drawElevator(render::Renderer& renderer, const Anchor& a, float open) const {
    if (!a.valid || !elevatorCab_.loaded()) return;
    C3D_Mtx cab;
    Mtx_Identity(&cab);
    Mtx_Translate(&cab, a.x, a.y, a.z, true);
    Mtx_RotateZ(&cab, a.h * kRadians, true);
    renderer.drawModel(const_cast<render::Model&>(elevatorCab_), cab);

    // ElevatorUtils closes left at +3.5 and right at -3.5; open is (0, 0).
    for (int side = 0; side < 2; ++side) {
        render::Model& leaf = side ? const_cast<render::Model&>(elevatorRight_)
                                   : const_cast<render::Model&>(elevatorLeft_);
        if (!leaf.loaded()) continue;
        C3D_Mtx door = cab;
        Mtx_Translate(&door, (side ? -1.0f : 1.0f) * 3.5f * (1.0f - open), 0, 0, true);
        renderer.drawModel(leaf, door);
    }
    for (int i = 0; i < 5; ++i) {
        const float value = floorLight(i, floor_, numFloors_);
        if (!value || !elevatorFloorLights_[i].loaded()) continue;
        renderer.setBaseTint(value, value, value, 1.0f);
        renderer.drawModel(const_cast<render::Model&>(elevatorFloorLights_[i]), cab);
    }
    renderer.setBaseTint(1, 1, 1, 1);
}

void CogInterior::shutdown() {
    assetBatch_.clear();
    loadedFloor_ = -1;
    bool resident = false;
    for (const render::Model& room : rooms_) resident |= room.loaded();
    if (resident) ::tt::gpu::frameSync();
    active_ = false;
    interiorDoId_ = zoneId_ = 0;
    floor_ = entranceSeat_ = -1;
    elevatorIn_ = elevatorOut_ = {};
    reserveDoor_ = net::CogInterior::ReserveDoor::Idle;
    elevatorState_[0] = state_[0] = 0;
    seenReject_ = 0;
    message_ = nullptr;
    sentElevatorDone_ = false;
    sentReserveDone_ = false;
    for (render::Model& room : rooms_) room.unload();
    layout_ = 0;
    collision_.unload();
    spawned_ = false;
    lastStateStartMs_ = 0;
    stateInitialized_ = false;
    elevatorRidePending_ = false;
    boardingLogged_ = false;
    inElevatorSphere_ = false;
    requestedBoard_ = false;
    elevatorSeat_ = -1;
    elevatorDoId_ = 0;
    elevatorCab_.unload();
    elevatorLeft_.unload();
    elevatorRight_.unload();
    for (render::Model& light : elevatorFloorLights_) light.unload();
}

const char* CogInterior::popMessage() {
    const char* out = message_;
    message_ = nullptr;
    return out;
}

} // namespace tt::world
