#pragma once
#include "world/asset_batch.h"

#include <3ds.h>

#include "net/client.h"
#include "render/model.h"
#include "render/renderer.h"
#include "world/collision.h"

namespace tt::world {
class RemoteToons;

class CogInterior {
public:
    void pumpAssets() {
        assetBatch_.pump();
    }
    // The current floor only. The next floor's room streams behind it.
    bool loadingAssets() const;
    void handleEvent(const net::Event& ev, net::Client& client, uint32_t nowMs);
    void update(net::Client& client, RemoteToons& remotes, float x, float y, float z, uint32_t nowMs);
    // The interior elevator owns B only while it is still accepting riders.
    void handleInput(net::Client& client, uint32_t keysDown);
    void draw(render::Renderer& renderer, uint32_t drawMs) const;
    void shutdown();
    bool active() const { return active_; }
    bool seated() const { return elevatorSeat_ >= 0 || entranceSeat_ >= 0; }
    bool rideCamera(C3D_FVec* eye, C3D_FVec* target, uint32_t nowMs) const;
    uint32_t zoneId() const { return zoneId_; }
    const char* popMessage();
    // DistributedSuitInterior.enterReward: the building is won, leave for its street
    // (extZoneId) and report in at its elevator (DistributedBuilding.setVictorReady).
    bool popVictory(uint32_t* exteriorZone, uint32_t* buildingDoId) {
        if (!victoryZone_) return false;
        *exteriorZone = victoryZone_;
        *buildingDoId = victoryBuilding_;
        victoryZone_ = victoryBuilding_ = 0;
        return true;
    }
    const CollisionWorld* collision() const { return collision_.loaded() ? &collision_ : nullptr; }
    bool spawnPose(float* x, float* y, float* z, float* h);
    bool battleTarget(const net::Client& client, uint32_t* doId, float* x, float* y, float* z, float* h) const;
    bool elevatorOutPoint(float* x, float* y, float* z, float* h) const;
    bool elevatorSeatPose(float* x, float* y, float* z, float* h) const;
    int elevatorCountdown(const net::Client& client, uint32_t nowMs) const { return countdown(client, nowMs); }

private:
    struct Anchor { float x = 0, y = 0, z = 0, h = 0; bool valid = false; };
    BasicAssetBatch<13> assetBatch_;
    int loadedFloor_ = -1;
    void loadFloor(int floor);
    bool active_ = false;
    uint32_t victoryZone_ = 0, victoryBuilding_ = 0;
    uint32_t zoneId_ = 0;
    uint32_t interiorDoId_ = 0;
    int floor_ = -1;
    int numFloors_ = 0;
    char state_[24] = {};
    bool sentElevatorDone_ = false;
    bool sentReserveDone_ = false;
    // One room per module (first, middle, final). The next floor's is read while
    // this one is played, so the scene never goes blank between floors. All
    // three total about 220 KB.
    render::Model rooms_[3];
    int layout_ = 0;
    static int layoutFor(int floor, int floors) { return floor == 0 ? 0 : floor + 1 >= floors ? 2 : 1; }
    const render::Model& room() const { return rooms_[layout_]; }
    // ElevatorUtils' elevatorModelIn/elevatorModelOut, plus the separate leaves
    // needed to reproduce its left/right door intervals.
    render::Model elevatorCab_, elevatorLeft_, elevatorRight_;
    render::Model elevatorFloorLights_[5];
    Anchor elevatorIn_, elevatorOut_;
    Anchor anchorTable_[3][2];
    bool metadataLoaded_ = false;
    CollisionWorld collision_;
    const char* message_ = nullptr;
    char rejectText_[64] = {};
    bool spawned_ = false;
    uint32_t lastStateStartMs_ = 0;
    bool stateInitialized_ = false;
    bool elevatorRidePending_ = false;
    uint32_t elevatorRideDoneMs_ = 0;
    bool boardingLogged_ = false;
    bool inElevatorSphere_ = false;
    bool requestedBoard_ = false;
    uint32_t requestedBoardMs_ = 0;
    int elevatorSeat_ = -1;
    int entranceSeat_ = -1;
    void syncFloor(const net::CogInterior* interior, uint32_t avatar);
    void placeRiders(const net::CogInterior& interior, uint32_t avatar, RemoteToons& remotes) const;
    static bool seatPose(const Anchor& cab, int slot, float* x, float* y, float* z, float* h);
    uint32_t elevatorDoId_ = 0;
    uint32_t seenReject_ = 0;
    net::CogInterior::ReserveDoor reserveDoor_ = net::CogInterior::ReserveDoor::Idle;
    uint32_t reserveDoorMs_ = 0;
    char elevatorState_[20] = {};
    uint32_t elevatorStateStartMs_ = 0;

    bool loadMetadata();
    bool accepting(const net::CogElevator& elevator) const;
    const net::CogElevator* elevator(const net::Client& client) const;
    void drawElevator(render::Renderer& renderer, const Anchor& anchor, float open) const;
    int countdown(const net::Client& client, uint32_t nowMs) const;
};

} // namespace tt::world
