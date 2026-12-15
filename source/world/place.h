// The zone the player is in (Toontown's "Place"): its model, collision and anchor
// points, resolved from a zone id, plus the exits (tunnels, doors) that lead elsewhere.
//
// Zone ids (hood/ZoneUtil.py): zoneId % 1000 < 100 playground, >= 500 interior
// (hood + 500 + block), otherwise a street. Files:
//   any zone with a .tz           sdmc:/3ds/toontown3ds/data/zones/<branch>.tz (streamed; preferred)
//   2000 (TTC playground)       romfs:/baked/ttc_sz.{ttm,ttc,pts}
//   streets                     sdmc:/3ds/toontown3ds/data/zones/<branch>.{ttm,ttc,pts} (2132 -> 2100)
//   other playgrounds           sdmc:/3ds/toontown3ds/data/zones/<zone>.{ttm,ttc,pts}
//   interiors                   sdmc:/3ds/toontown3ds/data/interiors/<zone>.{ttm,ttc,pts}
#pragma once

#include <3ds.h>

#include "render/model.h"
#include "render/renderer.h"
#include "world/collision.h"
#include "world/hood.h"
#include "world/place_exit.h"
#include "world/zone.h"

namespace tt::world {

enum class PlaceKind : u8 { Playground, Street, Interior };
PlaceKind placeKind(u32 zoneId);
// The zone a place's baked files are named by: a street cell (2226) reads its branch's
// files (2200.tz, .tap, .tsb, _cogsign.ttm); any other zone is its own.
inline u32 fileZoneOf(u32 zoneId) { return placeKind(zoneId) == PlaceKind::Street ? zoneId - zoneId % 100 : zoneId; }
// ZoneUtil.getSafeZoneId: the hood, with a Cog HQ mapped to its neighbour (HQToSafezone).
u32 safeZoneOf(u32 zoneId);
// Upstream camera far of a Cog HQ hood (ToontownGlobals *HQCameraFar), 0 elsewhere.
float cameraFar(u32 zoneId);

class Place {
public:
    static constexpr int kMaxPoints = 256; // streets: every door and tunnel anchor (up to 177 so far)
    struct Point {
        char name[64]; // e.g. "sz13:toon_landmark_TT_toonhall_DNARoot_door_origin"
        float x, y, z, h;
    };

    // True if this zone's files are present (so a tunnel/door can lead there).
    static bool available(u32 zoneId);
    // Main thread, every frame while walking: checks on the shared loader whether the targets of
    // the door / tunnel triggers within kExitProbeRadius are installed, one at a time, so the
    // trigger frame's available() finds its answer kept instead of stat'ing the SD card.
    static constexpr float kExitProbeRadius = 14.0f;
    void probeExitsNear(float x, float y, float z) const;
    bool load(u32 zoneId);
    // Interiors (one .ttm, not streamed): queue the model on the shared AssetLoader while the
    // departure movie plays, so load() takes it instead of reading it on the card frame.
    // Repeated calls for the same zone are free; another zone cancels the old read.
    void prefetch(u32 zoneId);
    void dropPrefetch();
    void unload();
    u32 zoneId() const { return zoneId_; }
    PlaceKind kind() const { return placeKind(zoneId_); }

    render::Model& model() { return model_; }
    // Streets (and playgrounds baked as .tz) stream per visgroup through a Zone.
    bool streamed() const { return zone_.loaded(); }
    Zone& zone() { return zone_; }
    const CollisionWorld& collision() const { return zone_.loaded() ? zone_.collision() : collision_; }
    const float* boundsMin() const { return zone_.loaded() ? zone_.boundsMin() : model_.boundsMin(); }
    const float* boundsMax() const { return zone_.loaded() ? zone_.boundsMax() : model_.boundsMax(); }
    // Streams chunks for the toon's cell; cb fires when the server cell (street visgroup)
    // changes, with [branch] + vis zones for the interest. Call once per frame.
    // setCamera before update: the draw/triangle cap follows that view (fovYDeg: Renderer::fovY).
    void setCamera(const C3D_FVec& eye, const C3D_FVec& target, float fovYDeg);
    void update(float x, float y, float z, Zone::CellChanged cb, void* user);
    // Queues the draw plan, then a ring of neighbouring chunks. The loader thread
    // does the reads. Call update() until streamReady(). streamReady is the part of
    // the cone that covers most of the screen; near upgrades and the ring continue
    // after the card drops.
    void beginStreaming(float x, float y, float z, Zone::CellChanged cb, void* user);
    bool streamReady() const;
    float streamProgress() const;
    // Blocks until the chunks around (x, y, z) are resident (boss / cogdo arrival).
    void finishLoading(float x, float y, float z, Zone::CellChanged cb, void* user);
    void draw(render::Renderer& renderer, const C3D_FVec& eye);
    const char* pointsPath() const { return pointsPath_; }
    const Point* point(const char* name) const;
    const Point* pointWithPrefix(const char* prefix) const;
    // A building's DNA root ("tb<block>:<node>" on streets, "sz<block>:<node>" in playgrounds),
    // or a plain "tb<block>" / "sz<block>" anchor; nullptr if neither exists.
    const Point* buildingPoint(u32 block) const;
    // buildingPoint(block) for every block below `count`, in one pass over the points (out[block],
    // nullptr where none). Calling buildingPoint 128 times was 7 to 9 ms of a street arrival frame.
    void buildingPoints(const Point** out, u32 count) const;
    // A Toon HQ's outside door <door> (door_0 / door_1) of that block, or nullptr.
    const Point* buildingDoorPoint(u32 block, int door) const;
    int numPoints() const { return numPoints_; }
    const Point& pointAt(int idx) const { return points_[idx]; }

    // The exit the toon at (x, y, z) is standing in (tunnel/door trigger), if any.
    Exit exitAt(float x, float y, float z) const;
    // Where to stand after arriving from `fromZone` (0 = default spawn).
    void arrival(u32 fromZone, float* x, float* y, float* z, float* h) const;

private:
    bool resolve(u32 zoneId, const char* ext, char* out, size_t outSize) const;
    static void pathFor(u32 zoneId, const char* ext, char* out, size_t outSize);
    void loadPoints();

    u32 zoneId_ = 0;
    u32 prefetchZone_ = 0;
    u32 prefetchTicket_ = 0; // LoadTicket
    char prefetchPath_[96] = {};
    render::Model model_;
    CollisionWorld collision_;
    Zone zone_;
    char pointsPath_[96] = {};
    Point points_[kMaxPoints];
    int numPoints_ = 0;
};

} // namespace tt::world
