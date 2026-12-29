#include "world/legacy_hq.h"
#include "world/scene_model_preview.h"
#include "world/place.h"

#include "render/quality.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

#include "core/log.h"
#include "core/crash.h"
#include "core/data_paths.h"
#include "core/gpu_sync.h"
#include <new>
// ---- tutorial ----
#include "world/tutorial_zones.h"
// ---- end tutorial ----

namespace tt::world {

namespace {

constexpr u32 kTtcPlayground = 2000;
// Where a toon lands in the TTC playground when there is no better anchor (ground z = 3.3
// on the prop base there; collision snaps to it).
constexpr float kDefaultSpawn[4] = {0.0f, -20.0f, 0.0f, 0.0f};
constexpr float kDegToRad = 3.14159265f / 180.0f;
// Arrival offset in front of a tunnel or door (toward the zone), toon units.
constexpr float kArrivalDistance = 8.0f;

// First entry of each hood's dropPoints (toontown/distributed/HoodMgr.py): where a toon
// lands when teleporting into a playground. x, y, z, h.
struct DropPoint {
    u32 zone;
    float x, y, z, h;
};
const DropPoint kDropPoints[] = {
    {1000, -28.0f, -2.5f, 5.8f, 120.0f},  {2000, -60.0f, -8.0f, 1.3f, -90.0f},
    {3000, 35.0f, -32.0f, 6.2f, 138.0f},   {4000, 86.0f, 44.0f, -13.5f, 121.1f},
    {5000, 0.0f, 0.0f, 0.0f, -10.5f},      {6000, -165.8f, 108.0f, 0.025f, 252.0f},
    {8000, -0.7f, 62.0f, 0.08f, 182.0f},   {9000, 77.0f, 91.0f, 0.0f, 124.4f},
    // Cog HQ courtyards (docs/design/coghq.md).
    // (Codex bakefix: checked against each HQ's collision; docs/design/coghq.md.)
    {10000, 0.0f, 0.0f, 0.0f, 0.0f},         {11000, 64.0f, -128.0f, 0.26f, 36.0f},
    {12000, 102.0f, -437.0f, -23.439f, 0.0f}, {13000, 77.5f, 129.13f, -68.4f, -166.6f},
};

bool exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

} // namespace

PlaceKind placeKind(u32 zoneId) {
    // ---- tutorial ----
    // The Toontorial street (world/tutorial_zones.h): branch 20000 and its one visgroup 20001 are
    // a street, baked as zones/20000.tz like any other branch.
    if (zoneId == kTutorialBranch || zoneId == kTutorialStreet) return PlaceKind::Street;
    // ---- end tutorial ----
    // Cog HQ courtyards and lobbies (10000-13999) are standalone zones, one file each.
    if (zoneId >= 10000 && zoneId < 14000) return PlaceKind::Playground;
    const u32 local = zoneId % 1000;
    if (local < 100) return PlaceKind::Playground;
    if (local >= 500) return PlaceKind::Interior;
    return PlaceKind::Street;
}

float cameraFar(u32 zoneId) {
    // CogHQ.enter (Sellbot) CogHQCameraFar 900; CashbotHQCameraFar 2000; LawbotHQ / BossbotHQ 3000;
    // OZHood (Acorn Acres) and GSHood (Goofy Speedway) SpeedwayCameraFar 8000. Other toon hoods
    // keep DefaultCameraFar 400, which the Old 3DS 440 profile already covers.
    switch (zoneId / 1000) {
    case 6:
    case 8: return 8000.0f;
    case 10: return 3000.0f;
    case 11: return 900.0f;
    case 12: return 2000.0f;
    case 13: return 3000.0f;
    default: return 0.0f;
    }
}

u32 safeZoneOf(u32 zoneId) {
    const u32 hood = hoodOf(zoneId);
    switch (hood) {
    case 11000: return 5000; // Sellbot HQ -> Daisy Gardens
    case 12000: return 9000; // Cashbot HQ -> Donald's Dreamland
    case 13000: return 3000; // Lawbot HQ -> The Brrrgh
    case 10000: return 1000; // Bossbot HQ -> Donald's Dock
    default: return hood;
    }
}

namespace {

bool resolve(u32 zoneId, const char* ext, char* out, size_t outSize, struct stat* info = nullptr) {
    if (zoneId == kTtcPlayground) {
        snprintf(out, outSize, "romfs:/baked/ttc_sz.%s", ext);
        return info ? stat(out, info) == 0 : exists(out);
    }
    const PlaceKind kind = placeKind(zoneId);
    const char* dir = kind == PlaceKind::Interior ? "interiors" : "zones";
    // A street is one file for the whole branch (2100 = Silly Street); its cells
    // (2101..2199) are server zones inside it.
    const u32 fileZone = assetZone(zoneId, kind == PlaceKind::Street);
    snprintf(out, outSize, "sdmc:/3ds/toontown3ds/data/%s/%lu.%s", dir, static_cast<unsigned long>(fileZone), ext);
    return info ? stat(out, info) == 0 : exists(out);
}

bool tzPath(u32 zoneId, char* out, size_t outSize) {
    const PlaceKind kind = placeKind(zoneId);
    if (kind == PlaceKind::Interior) return false;
    const u32 fileZone = assetZone(zoneId, kind == PlaceKind::Street);
    snprintf(out, outSize, "sdmc:/3ds/toontown3ds/data/zones/%lu.tz", static_cast<unsigned long>(fileZone));
    return exists(out);
}

// Only a full CIA has immutable zone files. Validate the next zone's
// scattered model headers while the departure movie is playing. Keep
// collision, interests and all live world state on the main thread.
struct Preview {
    char path[96] = {};
    u32 zoneId = 0;
    char pointsPath[96] = {};
    PlacePoints anchors{};
    bool pointsReady = false;
    data::SnapshotBytes exterior;
    data::SnapshotBytes minimap;
    data::ModelSnapshot room;
    RidePreview rides;
    std::unique_ptr<PlaygroundSounds> sounds;
    std::unique_ptr<HqPrefetch> doors;
    u32 retainedTrolleyZone = 0;
    Zone::Metadata metadata;
    tt::crash::WorkerStack stack;
    Thread worker = nullptr;
};
Preview* pending = nullptr;
SceneModelPreview interior;
u32 requested = 0;

void previewWorker(void* arg) {
    auto& job = *static_cast<Preview*>(arg);
    tt::crash::installForJob(job.stack);
    if (job.room) {
        if (!job.room->readInterior(job.path)) job.room.reset();
        return;
    }
    job.metadata.prepare(job.path);
    // Parse the immutable text file during the movie, after the critical
    // zone headers. Never access the departing Place from the worker.
    if (resolve(job.zoneId, "pts", job.pointsPath, sizeof(job.pointsPath))) {
        if (FILE* f = fopen(job.pointsPath, "r")) {
            job.anchors.read(f);
            job.pointsReady = !ferror(f);
            fclose(f);
        }
    }
    const auto kind = placeKind(job.zoneId);
    if (kind == PlaceKind::Street) {
        char path[96];
        if (resolve(job.zoneId, "tsb", path, sizeof(path))) job.exterior.read(path);
    }
    // Leave texture creation to the main thread after FrameBegin. The
    // renderer resolves interior maps from the previous exterior.
    if (kind != PlaceKind::Interior) {
        const u32 branch = kind == PlaceKind::Street ? job.zoneId - job.zoneId % 100 : job.zoneId;
        char path[80];
        snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%u.tmap", unsigned(branch));
        job.minimap.read(path);
    }
    if (kind == PlaceKind::Playground && job.metadata.matches(job.path)) {
        job.rides.prepare(job.zoneId, job.retainedTrolleyZone);
        if (job.sounds) job.sounds->prepare(job.zoneId);
    }
    if (job.doors && job.pointsReady && !job.doors->preparePreview(job.anchors))
        job.doors.reset();
}

bool previewDone() {
    if (!pending || !pending->worker) return true;
    if (R_FAILED(threadJoin(pending->worker, 0))) return false;
    threadFree(pending->worker);
    pending->worker = nullptr;
    return true;
}

} // namespace

void Place::preview(u32 zoneId, u32 retainedTrolleyZone, bool audioEnabled) {
    if (requested == zoneId || !previewDone()) return;
    interior.cancel();
    delete pending;
    pending = nullptr;
    requested = zoneId;
    if (!zoneId || !tt::data::bundled || !tt::gpu::vblankLive()) return;
    const bool indoor = placeKind(zoneId) == PlaceKind::Interior;
    char roomPath[96]{};
    if (indoor) {
        // Inline TTM payloads fit within the file size. A pooled model
        // could reference a much larger texture set outside the file.
        struct stat st{};
        static const bool pooled = exists("sdmc:/3ds/toontown3ds/data/interiors/textures.ttp");
        if (pooled || !resolve(zoneId, "ttm", roomPath, sizeof(roomPath), &st) || st.st_size <= 0) return;
        if (interior.begin(zoneId, roomPath, size_t(st.st_size))) return;
        // A crowd can leave too little linear space for two complete
        // scenes. Read immutable bytes into ordinary heap instead, then
        // create the model only after the exterior has been retired.
        if (size_t(st.st_size) > data::SnapshotBytes::kMaxInterior) return;
    }
    auto* job = new(std::nothrow) Preview;
    if (!job) return;
    job->zoneId = zoneId;
    job->retainedTrolleyZone = retainedTrolleyZone;
    if (indoor) {
        memcpy(job->path, roomPath, sizeof(roomPath));
        job->room.reset(new(std::nothrow) data::SnapshotBytes);
    } else {
        if (audioEnabled && (zoneId == 1000 || zoneId == 3000 || zoneId == 5000 || zoneId == 6000))
            job->sounds.reset(new(std::nothrow) PlaygroundSounds);
        // Most streets reuse their playground's kit. The Dock uses
        // separate DD_SZ and DD door models on either side of a tunnel.
        if (hoodOf(zoneId) != hoodOf(zoneId_) || zoneId == 1000 || zoneId_ == 1000)
            job->doors.reset(new(std::nothrow) HqPrefetch);
    }
    if (indoor ? bool(job->room) : tzPath(zoneId, job->path, sizeof(job->path)))
        job->worker = threadCreate(previewWorker, job, 32 * 1024, 0x32, 0, false);
    if (job->worker) pending = job;
    else delete job;
}

bool Place::interiorReady(u32 zoneId) { return interior.ready(zoneId); }

void Place::shutdownPreview() {
    interior.cancel();
    if (pending && tt::gpu::joinBounded(pending->worker, "zone preview")) delete pending;
    pending = nullptr; // On exit timeout the worker retains its whole allocation.
    requested = 0;
}

bool Place::available(u32 zoneId) {
    char path[96];
    if (tzPath(zoneId, path, sizeof(path))) return true;
    return resolve(zoneId, "ttm", path, sizeof(path)) && resolve(zoneId, "ttc", path, sizeof(path));
}

void Place::setCamera(const C3D_FVec& eye, const C3D_FVec& target, float fovYDeg) {
    zone_.setCamera(Vec3{eye.x, eye.y, eye.z}, Vec3{target.x, target.y, target.z}, fovYDeg);
}

namespace {
void applyRetain(Zone& zone) {
    if (!zone.loaded()) return;
    // Old 3DS linear heap is 24 MB. A street view's command buffer, toon, UI and
    // audio already sit in it; the old 6/8 and 8/12 MiB retain caps filled the rest
    // (New street free fell to about 6 MB). 4/4 and 5/5 leave the cone resident and
    // a small warm ring. Zone::update also drops non-cone chunks while linear free
    // is under 12 MB, which is the Old 3DS floor. The totals stay 8 and 10 MiB, but
    // a cone's geometry is under 1 MB (the per-file far cap is 810 KB) while the
    // chunk-local near atlases need the texture side: at 4/4 Old kept TTC's tunnel
    // chunks on their far mesh 60 units away with 3.3 MiB of geometry unused, and at
    // 2.5/5.5 an extra 38 KB of TTC awning texture put the Loopy Lane tunnel back on it.
    if (tt::render::activeQuality().new3ds)
        zone.setRetainBudget(3u * 1024u * 1024u, 7u * 1024u * 1024u);
    else
        zone.setRetainBudget(2u * 1024u * 1024u, 6u * 1024u * 1024u);
}
} // namespace

void Place::update(float x, float y, float z, Zone::CellChanged cb, void* user) {
    if (!zone_.loaded()) return;
    applyRetain(zone_);
    if (!zone_.update(Vec3{x, y, z}, cb, user)) TT_LOG("place: %s", zone_.error());
}

void Place::beginStreaming(float x, float y, float z, Zone::CellChanged cb, void* user) {
    if (!zone_.loaded()) return;
    applyRetain(zone_);
    const Vec3 feet{x, y, z};
    if (!zone_.update(feet, cb, user)) TT_LOG("place: %s", zone_.error());
    zone_.warmAround(feet, tt::render::baseQuality().drawDistance * 1.35f);
    if (!zone_.update(feet, cb, user)) TT_LOG("place: %s", zone_.error());
}

bool Place::streamReady() const {
    // The card tracks the chunks that cover most of the screen (v1: the only mesh).
    // Near upgrades and warmAround keep going after this returns, from Place::update.
    return !zone_.loaded() || !zone_.cardPending();
}

float Place::streamProgress() const {
    if (!zone_.loaded() || streamReady()) return 1.0f;
    if (!zone_.loading()) return 0.85f;
    return 0.45f;
}

void Place::finishLoading(float x, float y, float z, Zone::CellChanged cb, void* user) {
    if (!zone_.loaded()) return;
    const u64 t0 = osGetTime();
    beginStreaming(x, y, z, cb, user);
    zone_.finishLoading(Vec3{x, y, z}, cb, user);
    TT_LOG("place: %lu chunks resident in %lu ms", (unsigned long)zone_.numVisible(),
           (unsigned long)(osGetTime() - t0));
}

void Place::draw(render::Renderer& renderer, const C3D_FVec& eye) {
    if (zone_.loaded()) {
        zone_.draw(renderer, Vec3{eye.x, eye.y, eye.z}, tt::render::activeQuality().drawDistance);
        return;
    }
    C3D_Mtx m;
    Mtx_Identity(&m);
    renderer.drawModel(model_, m);
}

void Place::unload() {
    mapPreview_.reset();
    ridePreview_ = {};
    sounds_.reset();
    doors_.reset();
    zone_.unload();
    model_.unload();
    collision_.unload();
    anchors_.clear();
    zoneId_ = 0;
}

bool Place::load(u32 zoneId, data::SnapshotBytes* exterior) {
    if (requested != zoneId) interior.cancel();
    char tz[96];
    if (tzPath(zoneId, tz, sizeof(tz))) {
        unload();
        const u64 t0 = svcGetSystemTick();
        Zone::Metadata* prepared = nullptr;
        if (pending && previewDone() && pending->metadata.matches(tz)) {
            prepared = &pending->metadata;
            TT_LOG("place: prepared metadata for zone %lu", static_cast<unsigned long>(zoneId));
        }
        const bool ok = zone_.load(tz, prepared);
        const bool staged = ok && prepared && pending->pointsReady && pending->zoneId == zoneId;
        if (staged) {
            anchors_ = pending->anchors;
            memcpy(pointsPath_, pending->pointsPath, sizeof(pointsPath_));
        }
        if (ok && prepared && exterior && pending->zoneId == zoneId && exterior->take(pending->exterior))
            TT_LOG("place: prepared street exterior for zone %lu", static_cast<unsigned long>(zoneId));
        if (ok && prepared && pending->zoneId == zoneId && mapPreview_.take(pending->minimap))
            TT_LOG("place: prepared map for zone %lu", static_cast<unsigned long>(zoneId));
        if (ok && prepared && pending->zoneId == zoneId) {
            ridePreview_ = std::move(pending->rides);
            sounds_ = std::move(pending->sounds);
            if (staged) doors_ = std::move(pending->doors);
            if (ridePreview_.trolley)
                TT_LOG("place: prepared trolley for zone %lu", static_cast<unsigned long>(zoneId));
        }
        preview(0); // Release the joined job only after copying its points.
        if (!ok) {
            TT_LOG("place: %s", zone_.error());
            unload();
            return false;
        }
        zoneId_ = zoneId;
        if (staged) {
            if (repairLegacyHq(anchors_.points, anchors_.count)) TT_LOG("place: restored legacy HQ door origins");
            TT_LOG("zone: %d prepared anchor points from %s", anchors_.count, pointsPath_);
        } else {
            loadPoints();
        }
        TT_LOG("place: zone %lu streamed from %s (%d chunks) in %lu ms", static_cast<unsigned long>(zoneId), tz,
               zone_.numChunks(), static_cast<unsigned long>((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000)));
        return true;
    }
    char ttm[96], ttc[96];
    if (!resolve(zoneId, "ttm", ttm, sizeof(ttm)) || !resolve(zoneId, "ttc", ttc, sizeof(ttc))) {
        interior.cancel();
        TT_LOG("place: zone %lu is not installed", static_cast<unsigned long>(zoneId));
        return false;
    }
    unload();
    const u64 t0 = svcGetSystemTick();
    const bool staged = interior.take(zoneId, model_);
    if (staged) TT_LOG("place: prepared interior for zone %lu", static_cast<unsigned long>(zoneId));
    data::ModelSnapshot room;
    if (!staged && pending && pending->zoneId == zoneId && previewDone() &&
        pending->room && pending->room->matches(ttm)) {
        room = std::move(pending->room);
        TT_LOG("place: prepared interior bytes for zone %lu", static_cast<unsigned long>(zoneId));
    }
    preview(0);
    if ((!staged && !data::loadModelSnapshot(model_, ttm, room)) || !collision_.load(ttc)) {
        unload();
        return false;
    }
    if (zoneId == kTtcPlayground) model_.discardBatchIf(legacyTtcDoorMask);
    zoneId_ = zoneId;
    loadPoints();
    TT_LOG("place: zone %lu loaded in %lu ms (%d points)", static_cast<unsigned long>(zoneId),
           static_cast<unsigned long>((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000)), numPoints());
    return true;
}

void Place::loadPoints() {
    anchors_.clear();
    pointsPath_[0] = '\0';
    if (!resolve(zoneId_, "pts", pointsPath_, sizeof(pointsPath_))) {
        pointsPath_[0] = '\0';
        return;
    }
    if (FILE* f = fopen(pointsPath_, "r")) {
        anchors_.read(f);
        fclose(f);
        if (repairLegacyHq(anchors_.points, anchors_.count)) TT_LOG("place: restored legacy HQ door origins");
        TT_LOG("zone: %d anchor points from %s", anchors_.count, pointsPath_);
    }
}

const Place::Point* Place::pointWithPrefix(const char* prefix) const {
    const size_t n = strlen(prefix);
    for (int i = 0; i < numPoints(); i++) {
        if (!strncmp(pointAt(i).name, prefix, n)) return &pointAt(i);
    }
    return nullptr;
}

const Place::Point* Place::buildingPoint(u32 block) const {
    static const char* const kPrefixes[] = {"tb", "sz"};
    char name[16];
    for (const char* prefix : kPrefixes) {
        snprintf(name, sizeof(name), "%s%lu", prefix, static_cast<unsigned long>(block));
        if (const Point* p = point(name)) return p;
        snprintf(name, sizeof(name), "%s%lu:", prefix, static_cast<unsigned long>(block));
        const size_t n = strlen(name);
        for (int i = 0; i < numPoints(); i++) {
            // The DNA root itself, not its door anchors ("..._door_origin", "door_<n>").
            const char* rest = pointAt(i).name + n;
            if (!strncmp(pointAt(i).name, name, n) && !strstr(rest, "door")) return &pointAt(i);
        }
    }
    return nullptr;
}

const Place::Point* Place::buildingDoorPoint(u32 block, int door) const {
    // Toon HQs: "<tb|sz><block>:<DNA root>/door_<door>" (bake_zone.write_points).
    static const char* const kPrefixes[] = {"tb", "sz"};
    char prefix[16];
    char suffix[16];
    snprintf(suffix, sizeof(suffix), "/door_%d", door);
    const size_t suffixLen = strlen(suffix);
    for (const char* p : kPrefixes) {
        snprintf(prefix, sizeof(prefix), "%s%lu:", p, static_cast<unsigned long>(block));
        const size_t n = strlen(prefix);
        for (int i = 0; i < numPoints(); i++) {
            const char* name = pointAt(i).name;
            const size_t len = strlen(name);
            if (!strncmp(name, prefix, n) && len > suffixLen && !strcmp(name + len - suffixLen, suffix)) {
                return &pointAt(i);
            }
        }
    }
    return nullptr;
}

Exit Place::exitAt(float x, float y, float z) const {
    // GravityWalker's event sphere (centre r - 0.1, radius r * 1.04) is slightly bigger than
    // the wall sphere, so a toon pressed against a door still touches its flush trigger.
    return findExit(x, y, z, kToonRadius * 1.04f);
}

u32 Place::nearbyDestination(float x, float y, float z) const {
    // Six extra units give a running Toon about 300 ms of approach.
    return findExit(x, y, z, kToonRadius * 1.04f + 6.0f).targetZone;
}

Exit Place::findExit(float x, float y, float z, float radius) const {
    int hits[8];
    const CollisionWorld& cw = collision();
    const int n = cw.triggersAt(Vec3{x, y, z + kToonRadius - 0.1f}, radius, hits, 8);
    for (int i = 0; i < n && i < 8; i++) {
        const Exit e = resolveExit(zoneId_, kind() == PlaceKind::Interior, cw.trigger(hits[i]));
        if (e.kind != Exit::None) return e;
    }
    return {};
}

void Place::arrival(u32 fromZone, float* x, float* y, float* z, float* h) const {
    // Arrive at the exit that leads back to fromZone: the tunnel named for it, or the door
    // of its block. Works for both .ttc and .tz zones (triggers live in the collision).
    const CollisionWorld& cw = collision();
    const CollTrigger* back = nullptr;
    for (int i = 0; i < cw.numTriggers() && fromZone && !back; i++) {
        const CollTrigger& t = cw.trigger(i);
        if (!strstr(t.name, "trigger") && !tunnelTrigger(t)) continue;
        if (tunnelTrigger(t)) {
            const char* zs = strchr(t.owner + 11, '_');
            // Street tunnels into a Cog HQ name the street's cell (linktunnel_dg_5316): match its branch.
            const u32 target = zs ? static_cast<u32>(strtoul(zs + 1, nullptr, 10)) : 0;
            if (target == fromZone ||
                (target && placeKind(target) == PlaceKind::Street && target - target % 100 == fromZone - fromZone % 100)) {
                back = &t;
            }
        } else if (!strncmp(t.owner, "cogdoor_", 8)) {
            if (static_cast<u32>(strtoul(t.owner + 8, nullptr, 10)) == fromZone) back = &t;
        } else if (placeKind(fromZone) == PlaceKind::Interior &&
                   (!strncmp(t.owner, "sz", 2) || !strncmp(t.owner, "tb", 2)) &&
                   static_cast<u32>(strtoul(t.owner + 2, nullptr, 10)) == fromZone % 100) {
            back = &t;
        }
    }
    if (!back && kind() == PlaceKind::Interior) {
        for (int i = 0; i < cw.numTriggers() && !back; i++) {
            if (strstr(cw.trigger(i).name, "door")) back = &cw.trigger(i);
        }
    }
    if (!back && kind() == PlaceKind::Playground) {
        for (const DropPoint& d : kDropPoints) {
            if (d.zone == zoneId_) {
                *x = d.x;
                *y = d.y;
                *z = d.z;
                *h = d.h;
                return;
            }
        }
    }
    if (!back) {
        *x = kDefaultSpawn[0];
        *y = kDefaultSpawn[1];
        *z = kDefaultSpawn[2];
        *h = kDefaultSpawn[3];
        if (zone_.loaded()) { // streets: the middle of the zone, collision finds the ground
            *x = (boundsMin()[0] + boundsMax()[0]) * 0.5f;
            *y = (boundsMin()[1] + boundsMax()[1]) * 0.5f;
            *z = boundsMax()[2];
            // Land on the floor the fall would reach, so the loading card streams the
            // cone the toon will stand in, not one 50 units up.
            bool found = false;
            const float g = cw.groundHeight(*x, *y, *z, &found);
            if (found) *z = g;
        }
        return;
    }
    // Step out of the exit's open side, facing away from it (upstream walks the toon out of
    // the tunnel mouth / door). The open side is the direction with the longest clear line
    // of sight (camera-mask rays); ties go toward the zone's centre.
    const float cx = (back->min[0] + back->max[0]) * 0.5f, cy = (back->min[1] + back->max[1]) * 0.5f;
    const float cz = back->min[2] + 2.0f;
    const float mx = (boundsMin()[0] + boundsMax()[0]) * 0.5f, my = (boundsMin()[1] + boundsMax()[1]) * 0.5f;
    float dx = 0.0f, dy = 1.0f, bestScore = -1.0f;
    for (int i = 0; i < 8; i++) {
        const float a = i * 3.14159265f / 4.0f;
        const float ux = cosf(a), uy = sinf(a);
        float t = 1.0f;
        const float reach = 40.0f;
        cw.cameraRaycast(Vec3{cx, cy, cz}, Vec3{cx + ux * reach, cy + uy * reach, cz}, &t);
        float toCentre = ux * (mx - cx) + uy * (my - cy);
        toCentre = toCentre > 0 ? 1.0f : 0.0f;
        const float score = t * reach + toCentre * 2.0f;
        if (score > bestScore) {
            bestScore = score;
            dx = ux;
            dy = uy;
        }
    }
    *x = cx + dx * kArrivalDistance;
    *y = cy + dy * kArrivalDistance;
    *z = back->max[2];
    *h = atan2f(-dx, dy) / kDegToRad; // Panda heading: H=0 faces +Y
}

} // namespace tt::world
