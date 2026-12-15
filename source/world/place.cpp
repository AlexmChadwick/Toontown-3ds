#include "world/place.h"

#include "render/quality.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

#include "core/log.h"
#include "world/asset_loader.h"
#include "world/file_ahead.h"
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

void Place::pathFor(u32 zoneId, const char* ext, char* out, size_t outSize) {
    if (zoneId == kTtcPlayground) {
        snprintf(out, outSize, "romfs:/baked/ttc_sz.%s", ext);
        return;
    }
    const PlaceKind kind = placeKind(zoneId);
    const char* dir = kind == PlaceKind::Interior ? "interiors" : "zones";
    // A street is one file for the whole branch (2100 = Silly Street); its cells
    // (2101..2199) are server zones inside it.
    const u32 fileZone = fileZoneOf(zoneId);
    snprintf(out, outSize, "sdmc:/3ds/toontown3ds/data/%s/%lu.%s", dir, static_cast<unsigned long>(fileZone), ext);
}

bool Place::resolve(u32 zoneId, const char* ext, char* out, size_t outSize) const {
    pathFor(zoneId, ext, out, outSize);
    return exists(out);
}

namespace {

// The installed set cannot change while the app runs, so existence answers are kept (main thread
// only; a full table just stats again). tzMemo is per .tz file, availMemo per zone.
struct ExistsMemo {
    u32 key;
    bool yes;
};
ExistsMemo gTzMemo[48];
u32 gTzCount = 0;
ExistsMemo gAvailMemo[48];
u32 gAvailCount = 0;

bool memoFind(const ExistsMemo* memo, u32 count, u32 key, bool& yes) {
    for (u32 i = 0; i < count; ++i)
        if (memo[i].key == key) {
            yes = memo[i].yes;
            return true;
        }
    return false;
}

template <u32 N> void memoStore(ExistsMemo (&memo)[N], u32& count, u32 key, bool yes) {
    bool old;
    if (!memoFind(memo, count, key, old) && count < N) memo[count++] = {key, yes};
}

void tzFile(u32 fileZone, char* out, size_t outSize) {
    snprintf(out, outSize, "sdmc:/3ds/toontown3ds/data/zones/%lu.tz", static_cast<unsigned long>(fileZone));
}

bool tzPath(u32 zoneId, char* out, size_t outSize) {
    if (placeKind(zoneId) == PlaceKind::Interior) return false;
    const u32 fileZone = fileZoneOf(zoneId);
    tzFile(fileZone, out, outSize);
    // Asked by available() on the trigger frame and again by every Place::load (an SD stat each,
    // 15 to 30 ms in Old Azahar).
    bool yes;
    if (memoFind(gTzMemo, gTzCount, fileZone, yes)) return yes;
    yes = exists(out);
    memoStore(gTzMemo, gTzCount, fileZone, yes);
    return yes;
}

// One existence check of a nearby exit's target on the shared loader (probeExitsNear).
struct ExitProbe {
    LoadTicket ticket = kNoTicket;
    u32 zone = 0;
    bool interior = false;
};
ExitProbe gProbe;
u32 gProbeFrame = 0;

} // namespace

bool Place::available(u32 zoneId) {
    // Each answer costs up to three SD stats (about a vblank each in Azahar), and it is asked on
    // the frame a door or tunnel trigger fires and every frame of a boss controller's lobby.
    // probeExitsNear usually has the answer before the trigger fires.
    bool yes;
    if (memoFind(gAvailMemo, gAvailCount, zoneId, yes)) return yes;
    // An interior is baked as a .ttm / .ttc pair, so one stat answers for both (the door trigger
    // frame paid two); Place::load still fails cleanly if the .ttc were missing.
    Place probe;
    char path[96];
    yes = tzPath(zoneId, path, sizeof(path)) || probe.resolve(zoneId, "ttm", path, sizeof(path));
    memoStore(gAvailMemo, gAvailCount, zoneId, yes);
    return yes;
}

void Place::probeExitsNear(float x, float y, float z) const {
    if (gProbe.ticket != kNoTicket) {
        bool yes = false;
        const LoadStatus st = AssetLoader::poll(gProbe.ticket);
        if (st == LoadStatus::Pending) return;
        if (st == LoadStatus::Ready && AssetLoader::takeExists(gProbe.ticket, yes)) {
            if (gProbe.interior) {
                memoStore(gAvailMemo, gAvailCount, gProbe.zone, yes);
            } else {
                memoStore(gTzMemo, gTzCount, fileZoneOf(gProbe.zone), yes);
                // No .tz: available() still checks for a .ttm on the trigger frame.
                if (yes) memoStore(gAvailMemo, gAvailCount, gProbe.zone, true);
            }
            TT_LOG("place: exit %lu %s (checked ahead)", static_cast<unsigned long>(gProbe.zone),
                   yes ? "installed" : "not installed");
        } else {
            AssetLoader::cancel(gProbe.ticket);
        }
        gProbe = {};
    }
    // Every 8th frame: the triggers within kExitProbeRadius of the toon, the first unanswered one.
    if ((++gProbeFrame & 7u) != 0) return;
    const CollisionWorld& cw = collision();
    if (!cw.loaded()) return;
    int hits[8];
    const int n = cw.triggersAt(Vec3{x, y, z + kToonRadius - 0.1f}, kExitProbeRadius, hits, 8);
    for (int i = 0; i < n && i < 8; i++) {
        const Exit e = resolveExit(zoneId_, kind() == PlaceKind::Interior, cw.trigger(hits[i]));
        if (e.kind == Exit::None || !e.targetZone) continue;
        bool yes;
        if (memoFind(gAvailMemo, gAvailCount, e.targetZone, yes)) continue;
        const bool interior = placeKind(e.targetZone) == PlaceKind::Interior;
        char path[96];
        if (interior) {
            pathFor(e.targetZone, "ttm", path, sizeof(path));
        } else {
            if (memoFind(gTzMemo, gTzCount, fileZoneOf(e.targetZone), yes)) continue; // no .tz: trigger asks .ttm
            tzFile(fileZoneOf(e.targetZone), path, sizeof(path));
        }
        gProbe.ticket = AssetLoader::requestExists(path);
        if (gProbe.ticket == kNoTicket) return; // loader full: next round
        gProbe.zone = e.targetZone;
        gProbe.interior = interior;
        return;
    }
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
    zone_.unload();
    model_.unload();
    collision_.unload();
    numPoints_ = 0;
    zoneId_ = 0;
}

bool Place::load(u32 zoneId) {
    char tz[96];
    if (tzPath(zoneId, tz, sizeof(tz))) {
        dropPrefetch();
        const u64 tu = svcGetSystemTick();
        unload();
        const unsigned unloadMs = static_cast<unsigned>((svcGetSystemTick() - tu) / (SYSCLOCK_ARM11 / 1000));
        if (unloadMs) TT_LOG("place: previous place unloaded in %u ms", unloadMs);
        const u64 t0 = svcGetSystemTick();
        if (!zone_.load(tz)) {
            TT_LOG("place: %s", zone_.error());
            unload();
            return false;
        }
        zoneId_ = zoneId;
        loadPoints();
        TT_LOG("place: zone %lu streamed from %s (%d chunks) in %lu ms", static_cast<unsigned long>(zoneId), tz,
               zone_.numChunks(), static_cast<unsigned long>((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000)));
        return true;
    }
    char ttm[96], ttc[96];
    // A model read ahead on the loader already names its file (and fails there if absent).
    const bool ahead = prefetchTicket_ != kNoTicket && prefetchZone_ == zoneId;
    // The trigger's available() already stat'ed both files; a missing one still fails below.
    if (ahead) {
        snprintf(ttm, sizeof(ttm), "%s", prefetchPath_);
        snprintf(ttc, sizeof(ttc), "%.*sttc", static_cast<int>(strlen(ttm) - 3), ttm);
    } else if (!resolve(zoneId, "ttm", ttm, sizeof(ttm)) || !resolve(zoneId, "ttc", ttc, sizeof(ttc))) {
        TT_LOG("place: zone %lu is not installed", static_cast<unsigned long>(zoneId));
        return false;
    }
    unload();
    const u64 t0 = svcGetSystemTick();
    bool modelOk;
    if (ahead) {
        // Read ahead during the departure movie; finishModel falls back to reading here.
        LoadTicket t = prefetchTicket_;
        const bool ready = AssetLoader::poll(t) == LoadStatus::Ready;
        modelOk = AssetLoader::finishModel(t, model_, ttm);
        TT_LOG("place: zone %lu model %s", static_cast<unsigned long>(zoneId), ready ? "read ahead" : "read ahead late");
        prefetchTicket_ = kNoTicket;
        prefetchZone_ = 0;
        prefetchPath_[0] = '\0';
    } else {
        dropPrefetch();
        modelOk = model_.load(ttm);
    }
    // The .ttc was read ahead with the model when the door movie asked (readAll falls back to SD).
    uint8_t* ttcData = nullptr;
    size_t ttcSize = 0;
    bool collisionOk = false;
    if (modelOk) {
        if (file_ahead::readAll(ttc, ttcData, ttcSize))
            collisionOk = collision_.loadFromMemory(ttcData, static_cast<uint32_t>(ttcSize), ttc);
        else
            TT_LOG("collision: cannot open %s", ttc);
        free(ttcData);
    }
    if (!modelOk || !collisionOk) {
        unload();
        return false;
    }
    zoneId_ = zoneId;
    loadPoints();
    TT_LOG("place: zone %lu loaded in %lu ms (%d points)", static_cast<unsigned long>(zoneId),
           static_cast<unsigned long>((svcGetSystemTick() - t0) / (SYSCLOCK_ARM11 / 1000)), numPoints_);
    return true;
}

void Place::prefetch(u32 zoneId) {
    // Small files load() reads on the card frame: every place's .pts, an interior's .ttc (about
    // 45 ms of SD opens in Old Azahar). file_ahead keeps one request per path, so asking again
    // each departure frame only retries a busy loader.
    if (zoneId != zoneId_) {
        char path[96];
        // A playground or street .tz's front block (header, chunk table, vis, floors, triggers,
        // collision: 245 to 500 KB), so load() opens and reads nothing on the card frame. No
        // stat: a missing file is just an absent result.
        if (placeKind(zoneId) != PlaceKind::Interior && fileZoneOf(zoneId) != fileZoneOf(zoneId_)) {
            tzFile(fileZoneOf(zoneId), path, sizeof(path));
            Zone::prefetch(path);
        }
        pathFor(zoneId, "pts", path, sizeof(path));
        file_ahead::request(path);
        if (placeKind(zoneId) == PlaceKind::Interior) {
            pathFor(zoneId, "ttc", path, sizeof(path));
            file_ahead::request(path);
        }
    }
    if (zoneId == prefetchZone_ && (prefetchTicket_ != kNoTicket || !prefetchPath_[0])) return;
    if (zoneId != prefetchZone_) {
        dropPrefetch();
        prefetchZone_ = zoneId; // resolved once per target (each resolve stats the SD card)
        if (zoneId == zoneId_ || placeKind(zoneId) != PlaceKind::Interior) return;
        // No exists() stat: the door trigger that started this already asked available(),
        // and a missing file just fails on the loader (load() then reports it as before).
        snprintf(prefetchPath_, sizeof(prefetchPath_), "sdmc:/3ds/toontown3ds/data/interiors/%lu.ttm",
                 static_cast<unsigned long>(zoneId));
    }
    // Every loader slot busy: try again next frame.
    prefetchTicket_ = AssetLoader::requestModel(prefetchPath_);
}

void Place::dropPrefetch() {
    if (prefetchTicket_ != kNoTicket) AssetLoader::cancel(prefetchTicket_);
    prefetchTicket_ = kNoTicket;
    prefetchZone_ = 0;
    prefetchPath_[0] = '\0';
}

void Place::loadPoints() {
    numPoints_ = 0;
    pointsPath_[0] = '\0';
    // No stat first: a missing file is just a failed open (each one costs about a vblank in Azahar).
    pathFor(zoneId_, "pts", pointsPath_, sizeof(pointsPath_));
    AheadFile ahead(pointsPath_, "r");
    FILE* f = ahead.get();
    if (!f) pointsPath_[0] = '\0';
    if (f) {
        char line[128];
        while (numPoints_ < kMaxPoints && fgets(line, sizeof(line), f)) {
            Point& p = points_[numPoints_];
            // A name longer than Point::name is skipped whole: "%63s" would leave its tail for
            // the first "%f" (a tail starting with a digit read as x).
            char name[128];
            if (sscanf(line, "%127s %f %f %f %f", name, &p.x, &p.y, &p.z, &p.h) == 5 &&
                strlen(name) < sizeof(p.name)) {
                memcpy(p.name, name, strlen(name) + 1);
                numPoints_++;
            }
        }
    }
}

const Place::Point* Place::point(const char* name) const {
    for (int i = 0; i < numPoints_; i++) {
        if (!strcmp(points_[i].name, name)) return &points_[i];
    }
    return nullptr;
}

const Place::Point* Place::pointWithPrefix(const char* prefix) const {
    const size_t n = strlen(prefix);
    for (int i = 0; i < numPoints_; i++) {
        if (!strncmp(points_[i].name, prefix, n)) return &points_[i];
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
        for (int i = 0; i < numPoints_; i++) {
            // The DNA root itself, not its door anchors ("..._door_origin", "door_<n>").
            const char* rest = points_[i].name + n;
            if (!strncmp(points_[i].name, name, n) && !strstr(rest, "door")) return &points_[i];
        }
    }
    return nullptr;
}

void Place::buildingPoints(const Point** out, u32 count) const {
    // Same choice as buildingPoint: "tb<n>", then the first "tb<n>:<root>" (no "door" after the
    // colon), then the same two for "sz". Rank 0..3 in that order; the first point of a rank wins.
    uint8_t rank[256];
    if (count > sizeof(rank)) count = sizeof(rank);
    for (u32 b = 0; b < count; ++b) {
        out[b] = nullptr;
        rank[b] = 4;
    }
    for (int i = 0; i < numPoints_; i++) {
        const char* name = points_[i].name;
        int prefix;
        if (name[0] == 't' && name[1] == 'b') prefix = 0;
        else if (name[0] == 's' && name[1] == 'z') prefix = 1;
        else continue;
        const char* d = name + 2;
        if (*d < '0' || *d > '9' || (d[0] == '0' && d[1] >= '0' && d[1] <= '9')) continue; // as %lu prints
        u32 block = 0;
        for (; *d >= '0' && *d <= '9'; ++d) {
            block = block * 10 + static_cast<u32>(*d - '0');
            if (block >= count) break;
        }
        if (block >= count) continue;
        int r;
        if (*d == '\0') r = prefix * 2;
        else if (*d == ':' && !strstr(d + 1, "door")) r = prefix * 2 + 1;
        else continue;
        if (r < rank[block]) {
            rank[block] = static_cast<uint8_t>(r);
            out[block] = &points_[i];
        }
    }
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
        for (int i = 0; i < numPoints_; i++) {
            const char* name = points_[i].name;
            const size_t len = strlen(name);
            if (!strncmp(name, prefix, n) && len > suffixLen && !strcmp(name + len - suffixLen, suffix)) {
                return &points_[i];
            }
        }
    }
    return nullptr;
}

Exit Place::exitAt(float x, float y, float z) const {
    int hits[8];
    // GravityWalker's event sphere (centre r - 0.1, radius r * 1.04) is slightly bigger than
    // the wall sphere, so a toon pressed against a door still touches its flush trigger.
    const CollisionWorld& cw = collision();
    const int n = cw.triggersAt(Vec3{x, y, z + kToonRadius - 0.1f}, kToonRadius * 1.04f, hits, 8);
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
