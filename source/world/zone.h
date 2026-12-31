// TZ01 v1/v2 streaming container. See tools/pipeline/tz.py and docs/design/streets.md.
#pragma once
#include <cstdint>
#include "render/quality.h"
#include "world/collision.h"

namespace tt::render { class Renderer; class Model; }
namespace tt::world {


class Zone {
public:
    static constexpr uint32_t kGeometryBudget = 6u * 1024 * 1024;
    static constexpr uint32_t kTextureBudget = 8u * 1024 * 1024;
    static constexpr int kMaxChunks = 256;
    static constexpr uint32_t kTriangleBudget = 15000;
    // Upgrades stop here so a view is not glued to the 150-draw frame cap.
    // The far set itself may still load up to that cap (older facility bakes).
    static constexpr uint32_t kDrawBudget = 130;
    struct Trigger {
        float min[3], max[3];
        uint32_t kind; // 0 other, 1 door, 2 tunnel (approach volume)
        char name[64], owner[64];
    };
    // Called only after a successful residency change. Zones are unique server ids,
    // including branch + current cell + PVS. Copy if retaining beyond the callback.
    using CellChanged = void (*)(void* user, uint16_t cellZone, const uint16_t* zones, int count);

    Zone() = default;
    ~Zone();
    Zone(const Zone&) = delete;
    Zone& operator=(const Zone&) = delete;
    // Main thread, outside C3D_FrameBegin/End. Chunks and collision are read straight
    // from the open .tz (Model::loadFrom / CollisionWorld::loadFrom); every linear
    // allocation goes through tt::mem::LinearGuard, so it is safe next to the toon loader.
    struct Impl;
    // One optional preview of the immutable destination. No open file,
    // collision pointers, GPU allocations or live jobs cross this boundary.
    class Metadata {
    public:
        Metadata() = default;
        ~Metadata();
        Metadata(const Metadata&) = delete;
        Metadata& operator=(const Metadata&) = delete;
        bool prepare(const char* path);
        bool matches(const char* path) const;
    private:
        friend class Zone;
        Impl* data_ = nullptr;
        uint8_t* collisionBytes_ = nullptr;
        char path_[96] = {};
    };
    bool load(const char* path, Metadata* prepared = nullptr);
    void unload();
    bool loaded() const { return impl_ != nullptr; }
    const char* error() const { return error_; }
    // Eye and look-at for the frame about to be drawn. The next update() spends the
    // 130-draw and 15k-triangle caps on chunks that frame will submit, nearest to the
    // view first. No call keeps the whole-cell budget (host tests). fovYDeg is the
    // world pass's vertical lens (Renderer::fovY); the view cone follows it.
    void setCamera(const Vec3& eye, const Vec3& target, float fovYDeg = render::kTopFovYDeg);
    // Call once before FrameBegin, never per eye.
    // No floor hit keeps the previous PVS (jumping/outside floor cannot unload it).
    // Chunk reads happen on a loader thread; update() swaps finished chunks in, so call
    // it every frame. A chunk changing LOD keeps drawing its old LOD until then.
    // reach: how far below the feet a floor still names the cell (facility levels look far
    // down: DistributedLevel's camera ray onto the zone floors has no length limit).
    bool update(const Vec3& feet, CellChanged callback = nullptr, void* user = nullptr, float reach = kFloorReach);
    bool loading() const; // in-cone chunks are not yet at the planned LOD
    // Wait for the first mesh underfoot, in the close band and in the distant
    // projected-area prefix. Near upgrades of visible far meshes do not block.
    bool cardPending() const;
#ifdef __3DS__
    // Stop starting new chunk reads under the departure card. Returns
    // true once the active read is done. Resume if the trip is abandoned.
    bool pauseReads();
    void resumeReads();
    // After FrameBegin, free the main place's retired meshes from swaps and
    // evictions, and renew its upload allowance.
    void frameFence();
    // The main place, once its frame loop starts: updates share one upload
    // allowance until the next frameFence, across load() and unload() too.
    // Boot and facility rooms never call this and keep a full one per update.
    void paceUploads() { paced_ = true; }
    // Only between frameFence and the first eye. Spread street masks
    // across arrival frames without depending on them for correctness.
    void prepareStreetMask(uint32_t revision);
#endif
    // One line for logs: the cell, then each in-cone or drawn chunk as id:LOD/choice
    // with '*' when the last draw() submitted it ('-' resident only).
    int describePlan(char* out, int capacity) const;
    // Chunks outside the cone keep a resident near mesh until the retain budget
    // evicts it. That mesh is not replaced by the far blob. Inside the cone every
    // chunk that fits is drawn, at least at its far mesh. Near upgrades stop at
    // 130 draws. The submitted set also stops at 150 draws and 15k triangles.
    // A mesh that is in view stays until its replacement is published. A resident
    // near mesh inside lodMust may stay up to the 150-draw cap; lodKeep does not
    // bypass 130. No camera keeps the whole-cell counters inside 15k / 150.
    // Place sets geometry/texture retain to 2/6 MiB on Old and 3/7 MiB on New.
    // Far cover behind the camera may use another 1/2 MiB on Old or 1/1 on New.
    // Optional loads reserve 12 MiB of free linear memory, 8 MiB for cover.
    // Up to two on-screen signs, ranked by letter-texel density, may
    // demote the generic near mesh blocking them. Out-of-cone far textures do
    // not count against that fit. The cap counts the mesh on screen, so a
    // published far stays until its near replacement is published.
    void setRetainBudget(uint32_t geomBytes, uint32_t texBytes);
    // Queue chunks inside `radius` that the draw plan did not take, nearest first,
    // only while they fit in the retain budget and the 12 MiB headroom. Loaded on
    // the existing loader thread. `warming()` stays true until that set is resident
    // or could not fit. A finished warm upload is kept; it is not a cone chunk.
    void warmAround(const Vec3& feet, float radius);
    bool warming() const;
    bool highParked(int index) const; // full-detail mesh held while the far mesh is shown
    uint32_t loadsQueued() const;
    uint32_t detailReloads() const; // full-detail reads from disk (a parked restore does not count)
    // Host builds queue chunk reads and publish them here, so a test can observe a
    // warm upload before it becomes resident. The device publishes inside update()
    // and this returns 0.
    int completeLoads();
#ifndef __3DS__
    // Check admission before the host has a chance to publish queued reads.
    bool withinStreamingBudget() const;
#endif
    // Server zones to show (and report in visibleZones) on top of the current cell's PVS,
    // e.g. the rooms behind an open facility door (otp/level/VisibilityExtender). The next
    // update() replans and calls back when the set changes.
    void setExtraVisible(const uint16_t* zones, int count);
    // Blocks until the current plan is resident (arrival in a new zone).
    void finishLoading(const Vec3& feet, CellChanged callback = nullptr, void* user = nullptr);
    // Renderer performs frustum culling; distance is measured to chunk AABB. placement: a
    // zone -> world 3x4 (rows: x axis, y axis, z axis, origin; a facility room on its floor),
    // with eye then given in zone space; nullptr draws in place.
    void draw(render::Renderer& renderer, const Vec3& eye, float distance = 120.0f,
              const float* placement = nullptr);
    // Called for every chunk model draw() is about to submit, before its batches go out
    // (far: the chunk's far mesh). Street Cog buildings hide the Toon block with it.
    using DrawHook = void (*)(void* user, render::Model& model, bool far);
    void setDrawHook(DrawHook hook, void* user) { drawHook_ = hook; drawHookUser_ = user; }
    int cellAt(const Vec3& feet, float reach = kFloorReach) const; // -1 on miss; XY grid over the floors
    // The same query as a scan of every floor; cellAt() must match it exactly (host tests
    // and benchmarks only).
    int cellAtReference(const Vec3& feet, float reach = kFloorReach) const;
    uint16_t zoneAt(const Vec3& feet, float reach = kFloorReach) const; // 0 on miss
    uint16_t currentZone() const;
    uint16_t branchZone() const;
    int currentCell() const;
    int numChunks() const;
    const float* boundsMin() const;
    const float* boundsMax() const;
    int numVisible() const;
    int visibleZones(uint16_t* out, int capacity) const; // required count incl branch
    uint16_t version() const;
    uint32_t triangles() const;
    uint32_t drawCalls() const;
    int chunkLod(int index) const; // -1 not resident, 0 near, 1 far
    uint32_t geometryBytes() const;
    uint32_t textureBytes() const;
    int numTriggers() const;
    const Trigger* trigger(int index) const;
    // Conservative sphere vs trigger AABB. Debounce entry/exit in game code.
    int triggersAt(const Vec3& point, float radius, int* out, int capacity,
                   bool tunnelsOnly = false) const;
    CollisionWorld& collision() { return collision_; }
    const CollisionWorld& collision() const { return collision_; }

private:
    bool updateStreaming(const Vec3& feet, CellChanged callback, void* user, float reach, bool blocking);
    bool fail(const char* message);
    Impl* impl_ = nullptr;
    DrawHook drawHook_ = nullptr;
    void* drawHookUser_ = nullptr;
#ifdef __3DS__
    struct UploadBudget {
        uint32_t spentUs = 0;
        bool nearUploaded = false;
        bool nearPublished = false;
    } uploads_;
    bool paced_ = false;
#endif
    CollisionWorld collision_;
    char error_[128] = {};
};
} // namespace tt::world
