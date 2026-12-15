#include "world/cog_buildings.h"

#include <cstdlib>
#include <cstring>

#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "net/net_platform.h"
#include "render/ui_font.h"
#include "ui/balloons.h"
#include "world/asset_loader.h"
#include "world/elevator_text.h"
#include "world/file_ahead.h"
#include "world/place.h"

namespace tt::world {
namespace {
constexpr float kDegToRad = 3.14159265f / 180.0f;
constexpr float kBoardRadius = 5.0f;
const char* kDept[] = {"c", "l", "m", "s"};
constexpr char kShellPath[] = "sdmc:/3ds/toontown3ds/data/cogdo/shell.ttm";
constexpr char kExteriorPath[] = "sdmc:/3ds/toontown3ds/data/cogbldg/suit_exterior.bin";

void tsbPath(char* out, size_t n, uint32_t zone) {
    // Baked per street branch: a tunnel arrives in a cell (2226) and had missed 2200.tsb.
    snprintf(out, n, "sdmc:/3ds/toontown3ds/data/zones/%lu.tsb", static_cast<unsigned long>(fileZoneOf(zone)));
}
}

void CogBuildings::prefetch(uint32_t zone) {
    if (placeKind(zone) != PlaceKind::Street) return;
    if (fileZoneOf(zone) != exteriorZone_) {
        if (!exteriorOk_) file_ahead::request(kExteriorPath);
        char path[96];
        tsbPath(path, sizeof(path), zone);
        file_ahead::request(path);
    }
    if (!cogdoShell_.loaded() && shellTicket_ == kNoTicket) shellTicket_ = AssetLoader::requestModel(kShellPath);
}

void CogBuildings::dropPrefetch() {
    if (shellTicket_ != kNoTicket) AssetLoader::cancel(shellTicket_);
    shellTicket_ = kNoTicket;
}

void CogBuildings::setZone(uint32_t zone) {
    zone_ = zone;
    requestedElevator_ = 0;
    requestMs_ = 0;
    for (Anchor& a : anchors_) a = Anchor{};

    // Cog buildings and field offices only stand on streets. The Cog landmark, sign and
    // flats load when a building of that department is first seen (ensureModels).
    const bool street = placeKind(zone) == PlaceKind::Street;
    const u64 t0 = svcGetSystemTick();
    // The parsed .tsb stays through the street's interiors and its playground, so walking back
    // out reads nothing (it was 50 to 59 ms of each street re-entry frame in Old Azahar). Another
    // street, hood or a Cog HQ frees it. Models and the hidden set are per place as before.
    const uint32_t branch = street ? fileZoneOf(zone) : 0;
    const bool keep = street ? branch == exteriorZone_
                             : zone < 10000 && exteriorZone_ && exteriorZone_ / 1000 == zone / 1000;
    unloadExteriorModels();
    if (!keep) {
        freeExteriorData();
        exteriorZone_ = branch;
        if (street) loadExterior(zone);
    }
    const u64 t1 = svcGetSystemTick();
    // ---- cogdo exterior: geometry and door anchor ----
    // The shell (51 KB linear) is read on the first street and kept through playgrounds and
    // interiors, so walking back out reads nothing (each SD open was 33 to 50 ms of the load
    // frame in Old Azahar). A Cog HQ hood frees it; it draws only on a street's Cog blocks.
    if (zone >= 10000) cogdoShell_.unload();
    else if (street && !cogdoShell_.loaded()) {
        LoadTicket t = shellTicket_; // read ahead during the departure movie, else read here
        AssetLoader::finishModel(t, cogdoShell_, kShellPath, 500);
    }
    dropPrefetch();
    const u64 t2 = svcGetSystemTick();
    // The door anchor is the same for every field office: read it once.
    if (!cogdoPointsRead_) {
        cogdoPointsRead_ = true;
        FILE* cogdoPoints = fopen("sdmc:/3ds/toontown3ds/data/cogdo/points.bin", "rb");
        if (cogdoPoints) {
            char magic[4] = {};
            uint16_t version = 0, count = 0;
            float point[3] = {};
            const bool valid = fread(magic, 1, 4, cogdoPoints) == 4 && !memcmp(magic, "CGP1", 4) &&
                fread(&version, 2, 1, cogdoPoints) == 1 && version == 1 &&
                fread(&count, 2, 1, cogdoPoints) == 1 && count == 5 && fread(point, sizeof(point), 1, cogdoPoints) == 1;
            if (valid && std::isfinite(point[0]) && std::isfinite(point[1]) && std::isfinite(point[2])) {
                memcpy(cogdoDoor_, point, sizeof(point));
            }
            fclose(cogdoPoints);
        }
    }
    // ---- end cogdo exterior ----
    kart_.unload();
    if (zone == 10000) kart_.load("sdmc:/3ds/toontown3ds/data/cogbldg/cog_kart.ttm"); // Bossbot HQ
    const u64 t3 = svcGetSystemTick();
    loadHqElevators(zone);
    TT_LOG("cog buildings: zone %lu tsb %lu shell %lu points %lu thq %lu ms", static_cast<unsigned long>(zone),
           static_cast<unsigned long>((t1 - t0) / CPU_TICKS_PER_MSEC), static_cast<unsigned long>((t2 - t1) / CPU_TICKS_PER_MSEC),
           static_cast<unsigned long>((t3 - t2) / CPU_TICKS_PER_MSEC),
           static_cast<unsigned long>((svcGetSystemTick() - t3) / CPU_TICKS_PER_MSEC));
}

// DistributedCogKart.announceGenerate: it drives up from 10 below its spot as the doors "open"
// (trolleyEnterTrack, 5 s) and away 45 units along heading - 90 as they "close"
// (trolleyExitTrack, 5 s, to z 0.5); gone while closed. False while it is away.
static bool kartPose(const net::CogElevator& e, uint32_t nowMs, float* x, float* y, float* z) {
    const float t = int32_t(nowMs - e.stateStartMs) / 1000.0f / 5.0f;
    const float u = t < 0 ? 0 : t > 1 ? 1 : t;
    *x = e.x, *y = e.y, *z = e.z;
    if (!strcmp(e.state, "opening")) {
        *z = e.z - 10.0f * (1.0f - u);
    } else if (!strcmp(e.state, "closing")) {
        const float a = (e.h - 90.0f) * kDegToRad;
        *x = e.x + 45.0f * std::cos(a) * u, *y = e.y + 45.0f * std::sin(a) * u;
        *z = e.z + (0.5f - e.z) * u;
    } else if (!strcmp(e.state, "closed") || !strcmp(e.state, "off") || !e.state[0]) {
        return false;
    }
    return true;
}

void CogBuildings::syncAnchors(Place& place) {
    place.zone().setDrawHook(&CogBuildings::zoneDrawHook, this);
    const Place::Point* roots[kMaxBlock];
    place.buildingPoints(roots, kMaxBlock);
    for (uint32_t block = 0; block < kMaxBlock; ++block) {
        if (const Place::Point* p = roots[block]) setAnchor(block, p->x, p->y, p->z, p->h);
    }
    for (int i = 0; i < kMaxSpots; ++i) {
        char spot[24];
        snprintf(spot, sizeof(spot), "elevator_origin_%d", i);
        const Place::Point* p = place.point(spot);
        spots_[i] = Spot{};
        if (p) spots_[i] = Spot{p->x, p->y, p->z, true};
    }
}

void CogBuildings::setAnchor(uint32_t block, float x, float y, float z, float h) {
    for (Anchor& a : anchors_) {
        if (a.used && a.block == block) { a.x = x; a.y = y; a.z = z; a.h = h; return; }
    }
    for (Anchor& a : anchors_) if (!a.used) {
        a = Anchor{block, x, y, z, h, true};
        return;
    }
}

void CogBuildings::handleEvent(const net::Event& ev, const net::Client&) {
    if (ev.type == net::EventType::CogBuildingGone) {
        message_ = nullptr;
    }
}

void CogBuildings::update(net::Client& client, float x, float y, float z, uint32_t nowMs) {
    // setToSuit / setToCogdo stash the block's Toon building: collect the Cog-owned blocks this
    // street has exterior data for, and bump the revision the zone draw hook applies when it changes.
    const Block* owned[kMaxHidden] = {};
    int ownedDept[kMaxHidden] = {};
    int numOwned = 0;
    for (int n = 0; n < net::kMaxCogBuildings && numOwned < kMaxHidden; ++n) {
        const net::CogBuilding& b = client.cogBuildingSlot(n);
        if (!b.active || (b.state != net::CogBuildingState::Suit && b.state != net::CogBuildingState::Cogdo)) continue;
        if (const Block* bk = findBlock(b.block)) {
            ownedDept[numOwned] = b.state == net::CogBuildingState::Cogdo ? kFieldOffice : deptIndex(b.track);
            owned[numOwned++] = bk;
        }
    }
    bool changed = numOwned != numHidden_;
    for (int i = 0; !changed && i < numOwned; ++i) changed = owned[i] != hidden_[i] || ownedDept[i] != hiddenDept_[i];
    if (changed) {
        // The Cog pieces load once per street, when a building of that department first shows.
        for (int i = 0; i < numOwned; ++i) {
            ensureModels(ownedDept[i], *owned[i]);
            hiddenDept_[i] = ownedDept[i];
        }
        static uint32_t revisions = 0;
        numHidden_ = numOwned;
        for (int i = 0; i < numOwned; ++i) hidden_[i] = owned[i];
        hideRevision_ = numOwned ? ++revisions : 0;
        if (hideRevision_ == 0 && numOwned) hideRevision_ = ++revisions;
        for (int k = 0; k < 3; ++k) {
            hideLo_[k] = 1e30f;
            hideHi_[k] = -1e30f;
        }
        for (int i = 0; i < numOwned; ++i)
            for (int k = 0; k < 3; ++k) {
                if (owned[i]->lo[k] < hideLo_[k]) hideLo_[k] = owned[i]->lo[k];
                if (owned[i]->hi[k] > hideHi_[k]) hideHi_[k] = owned[i]->hi[k];
            }
        TT_LOG("cog buildings: %d Cog-owned blocks hidden on zone %lu", numOwned, static_cast<unsigned long>(zone_));
    }
    static uint32_t elevatorLogMs = 0;
    if (numHidden_ && nowMs - elevatorLogMs > 10000) { // which elevator state each Cog building shows
        elevatorLogMs = nowMs;
        for (int n = 0; n < net::kMaxCogBuildings; ++n) {
            const net::CogBuilding& b = client.cogBuildingSlot(n);
            if (!b.active || b.state != net::CogBuildingState::Suit) continue;
            const net::CogElevator* found = nullptr;
            for (int k = 0; k < net::kMaxCogElevators && !found; ++k) {
                const net::CogElevator& e = client.cogElevatorSlot(k);
                if (e.active && e.buildingDoId == b.doId) found = &e;
            }
            TT_LOG("cog building block %lu dept %c floors %d: elevator %s", static_cast<unsigned long>(b.block),
                   b.track > 0 ? char(b.track) : '?', int(b.numFloors), found ? found->state : "(none)");
        }
    }
    const uint32_t me = client.avatarId();
    for (int n = 0; n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        if (!e.active) continue;
        // rejectBoard: ElevatorNotifier's line (the interior elevator's is CogInterior's).
        if (rejectSeen_[n].doId != e.doId) {
            rejectSeen_[n] = {e.doId, e.rejectSerial};
        } else if (rejectSeen_[n].serial != e.rejectSerial) {
            rejectSeen_[n].serial = e.rejectSerial;
            if (e.rejectAvatar == client.avatarId() && e.classId != dc::DistributedElevatorInt::kClassId) {
                if (const char* text = elevatorRejectText(e, rejectText_, sizeof(rejectText_))) message_ = text;
                TT_LOG("cog buildings: rejectBoard elevator %lu reason %u", static_cast<unsigned long>(e.doId),
                       unsigned(e.rejectReason));
            }
        }
        bool aboard = false;
        for (uint32_t s : e.slots) aboard |= s == me && me != 0;
        // Facility elevators send the riders their interior zone as they leave.
        if (aboard && e.destZone && e.destZone != lastDest_) {
            pendingDest_ = lastDest_ = e.destZone;
            requestedElevator_ = 0;
        }
        // Cog building elevators: when the doors close with us aboard, go inside
        // (DistributedElevatorExt.getZoneId: the building's interior zone).
        if (aboard && e.buildingDoId && (!strcmp(e.state, "closed") || !strcmp(e.state, "closing"))) {
            if (const net::CogBuilding* b = client.findCogBuilding(e.buildingDoId)) {
                const uint32_t inside = b->interiorZoneId ? b->interiorZoneId : zone_ - zone_ % 100 + 500 + b->block;
                if (inside != lastDest_) pendingDest_ = lastDest_ = inside;
            }
        }
        // Facility elevators stand at the HQ's elevator_origin_<n> anchors; the Bossbot golf
        // karts (DistributedCogKart) where their setPosHpr puts them.
        const bool anchored = e.origin >= 0 && e.origin < kMaxSpots && spots_[e.origin].used;
        if ((anchored || e.hasPose) && !aboard && requestedElevator_ == 0) {
            const float sx = e.hasPose ? e.x : spots_[e.origin].x;
            const float sy = e.hasPose ? e.y : spots_[e.origin].y;
            const float sz = e.hasPose ? e.z : spots_[e.origin].z;
            const float dx = x - sx, dy = y - sy, dz = z - sz;
            if (dx * dx + dy * dy + dz * dz < kBoardRadius * kBoardRadius && client.sendCogElevatorBoard(e.doId)) {
                requestedElevator_ = e.doId;
                requestMs_ = nowMs;
            }
        }
        if (requestedElevator_ && nowMs - requestMs_ > 5000) requestedElevator_ = 0;
        if (e.buildingDoId == 0) continue;
        const net::CogBuilding* b = client.findCogBuilding(e.buildingDoId);
        if (!b) continue;
        Anchor* a = nullptr;
        for (Anchor& candidate : anchors_) if (candidate.used && candidate.block == b->block) a = &candidate;
        if (!a) continue;
        // The elevator stands on the suit landmark's door origin, or (field office) on the
        // field office's door, 15.463 along the same suit origin.
        float targetX = a->x, targetY = a->y, targetZ = a->z;
        if (const Block* bk = findBlock(b->block)) {
            if (b->state == net::CogBuildingState::Cogdo) {
                const float* L = bk->landmark;
                for (int j = 0; j < 3; ++j)
                    (j == 0 ? targetX : j == 1 ? targetY : targetZ) =
                        cogdoDoor_[0] * L[j] + cogdoDoor_[1] * L[3 + j] + cogdoDoor_[2] * L[6 + j] + L[9 + j];
            } else {
                float m[12];
                elevatorMatrix(*bk, deptIndex(b->track), m);
                targetX = m[9], targetY = m[10], targetZ = m[11];
            }
        }
        const float dx = x - targetX, dy = y - targetY, dz = z - targetZ;
        if (dx * dx + dy * dy + dz * dz < kBoardRadius * kBoardRadius &&
            requestedElevator_ == 0 && client.sendCogElevatorBoard(e.doId)) {
            requestedElevator_ = e.doId;
            requestMs_ = nowMs;
        }
        if (requestedElevator_ && nowMs - requestMs_ > 5000) requestedElevator_ = 0;
    }
}

bool CogBuildings::suitElevatorPoint(const net::Client& client, float* x, float* y, float* z, float* h) const {
    for (int n = 0; n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        if (!e.active || e.buildingDoId == 0) continue;
        const net::CogBuilding* b = client.findCogBuilding(e.buildingDoId);
        if (!b || b->state != net::CogBuildingState::Suit) continue;
        if (const Block* bk = findBlock(b->block)) {
            float m[12];
            elevatorMatrix(*bk, deptIndex(b->track), m);
            *x = m[9], *y = m[10], *z = m[11];
            *h = atan2f(-m[3], m[4]) / kDegToRad + 180.0f; // facing into the cab
            return true;
        }
        for (const Anchor& a : anchors_) {
            if (!a.used || a.block != b->block) continue;
            *x = a.x;
            *y = a.y;
            *z = a.z;
            *h = a.h;
            return true;
        }
    }
    return false;
}

bool CogBuildings::blockPoint(uint32_t block, float* x, float* y, float* z, float* h) const {
    for (const Anchor& a : anchors_) {
        if (!a.used || a.block != block) continue;
        *x = a.x, *y = a.y, *z = a.z, *h = a.h;
        return true;
    }
    return false;
}

void CogBuildings::draw(render::Renderer& renderer, const net::Client& client) const {
    drawHqElevators(renderer, client);
    for (int n = 0; kart_.loaded() && n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        float kx, ky, kz;
        if (!e.active || !e.hasPose || !kartPose(e, net::plat::nowMs(), &kx, &ky, &kz)) continue;
        C3D_Mtx m;
        Mtx_Identity(&m);
        Mtx_Translate(&m, kx, ky, kz, true);
        Mtx_RotateZ(&m, e.h * kDegToRad, true);
        renderer.drawModel(const_cast<render::Model&>(kart_), m);
    }
    for (int n = 0; n < net::kMaxCogBuildings; ++n) {
        const net::CogBuilding& b = client.cogBuildingSlot(n);
        if (!b.active) continue;
        // A block without exterior data keeps its Toon look (update() does not hide it).
        const Block* bk = findBlock(b.block);
        if (!bk) continue;
        if (b.state == net::CogBuildingState::Suit) drawSuit(renderer, client, b, *bk);
        else if (b.state == net::CogBuildingState::Cogdo) drawCogdo(renderer, *bk);
    }
}

void CogBuildings::shutdown() {
    if (clockBuf_) C2D_TextBufDelete(clockBuf_);
    clockBuf_ = nullptr;
    cogdoShell_.unload(); // cogdo exterior
    unloadExterior();
    loadHqElevators(0);
}

const char* CogBuildings::popMessage() {
    const char* out = message_;
    message_ = nullptr;
    return out;
}

// ---- street look of a Cog building ----
namespace {
constexpr char kCogDir[] = "sdmc:/3ds/toontown3ds/data/cogbldg/";

// Panda row-vector 3x4 (x axis, y axis, z axis, origin): out = a then b.
void mul(const float* a, const float* b, float* out) {
    float r[12];
    for (int i = 0; i < 4; ++i)
        for (int c = 0; c < 3; ++c)
            r[3 * i + c] = a[3 * i] * b[c] + a[3 * i + 1] * b[3 + c] + a[3 * i + 2] * b[6 + c] + (i == 3 ? b[9 + c] : 0.0f);
    memcpy(out, r, sizeof(r));
}

C3D_Mtx toMtx(const float* rows) {
    C3D_Mtx m;
    Mtx_Identity(&m);
    for (int r = 0; r < 3; ++r) {
        m.r[r].x = rows[r];
        m.r[r].y = rows[3 + r];
        m.r[r].z = rows[6 + r];
        m.r[r].w = rows[9 + r];
    }
    return m;
}

void normalizeAxes(float* rows) {
    for (int i = 0; i < 3; ++i) {
        float* v = rows + 3 * i;
        const float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (n > 1e-6f) v[0] /= n, v[1] /= n, v[2] /= n;
    }
}

bool readAll(FILE* f, void* dst, size_t n) { return fread(dst, 1, n, f) == n; }

// p in the box's frame (rows: box from world).
bool inBox(const float* rows, const float* lo, const float* hi, const float* p, float* localZ) {
    for (int j = 0; j < 3; ++j) {
        const float q = p[0] * rows[j] + p[1] * rows[3 + j] + p[2] * rows[6 + j] + rows[9 + j];
        if (q < lo[j] || q > hi[j]) return false;
        if (j == 2 && localZ) *localZ = q;
    }
    return true;
}
} // namespace

int CogBuildings::deptIndex(int8_t track) {
    switch (track) { // setSuitData sends ord(dept)
    case 'l': return 1;
    case 'm': return 2;
    case 's': return 3;
    default: return 0;
    }
}

void CogBuildings::loadExterior(uint32_t zone) {
    char path[112];
    if (!exteriorOk_) {
        snprintf(path, sizeof(path), "%s", kExteriorPath);
        AheadFile ahead(path, "rb");
        if (FILE* f = ahead.get()) {
            char magic[4];
            uint16_t version = 0, count = 0;
            exteriorOk_ = readAll(f, magic, 4) && !memcmp(magic, "TCX1", 4) && readAll(f, &version, 2) &&
                          version == 1 && readAll(f, &count, 2) && count == kDepts;
            for (int d = 0; exteriorOk_ && d < kDepts; ++d)
                exteriorOk_ = readAll(f, signOrigin_[d], 48) && readAll(f, doorOrigin_[d], 48);
        }
        if (!exteriorOk_) TT_LOG("cog buildings: %s missing or bad", path);
    }
    tsbPath(path, sizeof(path), zone);
    // One read of the whole file (about 85 KB for Loopy Lane), then parse from memory: about 5,000
    // small buffered reads plus a rewind had made this 116 ms of the street load frame in Old Azahar.
    // Read ahead on the loader during the departure movie when there was one.
    uint8_t* data = nullptr;
    size_t fileSize = 0;
    if (!file_ahead::readAll(path, data, fileSize)) {
        TT_LOG("cog buildings: no %s (Cog buildings keep the Toon look)", path);
        return;
    }
    const long size = long(fileSize);
    bool ok = true;
    size_t at = 0;
    auto take = [&](void* dst, size_t n) {
        if (!ok || at + n > size_t(size)) return ok = false;
        memcpy(dst, data + at, n);
        at += n;
        return true;
    };
    char magic[4];
    uint16_t version = 0, count = 0;
    ok = ok && take(magic, 4) && !memcmp(magic, "TSB1", 4) && take(&version, 2) && version == 2 &&
         take(&count, 2) && count <= kMaxAnchors;
    // u16 offsets index flats_ / boxes_.
    // Two passes: count flats and boxes, then read into exact-size arrays.
    const size_t start = at;
    int flats = 0, boxes = 0;
    for (int i = 0; ok && i < count; ++i) {
        uint16_t head[6];
        if (!take(head, 12)) break;
        flats += head[2];
        boxes += head[3] + head[4];
        const size_t skip = 72 + size_t(head[2]) * 52 + size_t(head[3] + head[4]) * 72;
        ok = at + skip <= size_t(size);
        at += skip;
    }
    if (ok) {
        blocks_ = static_cast<Block*>(calloc(count ? count : 1, sizeof(Block)));
        flats_ = static_cast<Flat*>(calloc(flats ? flats : 1, sizeof(Flat)));
        boxes_ = static_cast<Box*>(calloc(boxes ? boxes : 1, sizeof(Box)));
        ok = blocks_ && flats_ && boxes_;
        at = start;
    }
    int nf = 0, nb = 0;
    for (int i = 0; ok && i < count; ++i) {
        Block& b = blocks_[i];
        uint16_t pad;
        ok = take(&b.block, 2) && take(&b.signBatch, 2) && take(&b.numFlats, 2) && take(&b.numHide, 2) &&
             take(&b.numKeep, 2) && take(&pad, 2) && take(b.landmark, 48) && take(b.lo, 12) && take(b.hi, 12);
        b.firstFlat = static_cast<uint16_t>(nf);
        b.firstBox = static_cast<uint16_t>(nb);
        for (int k = 0; ok && k < b.numFlats; ++k, ++nf) {
            uint8_t tail[4] = {};
            ok = take(flats_[nf].rows, 48) && take(tail, 4) && tail[0] < kWalls;
            flats_[nf].wall = tail[0];
            flats_[nf].door = tail[1];
        }
        for (int k = 0; ok && k < b.numHide + b.numKeep; ++k, ++nb)
            ok = take(boxes_[nb].rows, 48) && take(boxes_[nb].lo, 12) && take(boxes_[nb].hi, 12);
    }
    free(data);
    if (!ok) {
        TT_LOG("cog buildings: %s is corrupt, ignored", path);
        freeExteriorData();
        return;
    }
    numBlocks_ = count;
    TT_LOG("cog buildings: %s: %d blocks, %d flats, %d boxes", path, count, flats, boxes);
}

void CogBuildings::unloadExterior() {
    unloadExteriorModels();
    freeExteriorData();
    exteriorZone_ = 0;
}

void CogBuildings::freeExteriorData() {
    free(blocks_);
    free(flats_);
    free(boxes_);
    blocks_ = nullptr;
    flats_ = nullptr;
    boxes_ = nullptr;
    numBlocks_ = 0;
}

void CogBuildings::unloadExteriorModels() {
    numHidden_ = 0;
    hideRevision_ = 0;
    for (render::Model& m : landmarks_) m.unload();
    for (render::Model& m : icons_) m.unload();
    for (render::Model& m : walls_) m.unload();
    for (render::Model& m : cogdoWalls_) m.unload();
    cogdoTried_ = 0;
    for (render::Model& m : lights_) m.unload();
    suitDoor_.unload();
    signs_.unload();
    cab_.unload();
    leftDoor_.unload();
    rightDoor_.unload();
    triedModels_ = 0;
}

const CogBuildings::Block* CogBuildings::findBlock(uint32_t block) const {
    // The kept .tsb of a street is not this place's while we are in its interiors or playground.
    if (!exteriorOk_ || exteriorZone_ != fileZoneOf(zone_)) return nullptr;
    for (int i = 0; i < numBlocks_; ++i)
        if (blocks_[i].block == block) return &blocks_[i];
    return nullptr;
}

bool CogBuildings::blockOwned(const net::Client& client, uint32_t block) const {
    for (int n = 0; n < net::kMaxCogBuildings; ++n) {
        const net::CogBuilding& b = client.cogBuildingSlot(n);
        if (b.active && b.block == block &&
            (b.state == net::CogBuildingState::Suit || b.state == net::CogBuildingState::Cogdo))
            return findBlock(block) != nullptr;
    }
    return false;
}

// loadElevator: the elevator hangs on the landmark's *_door_origin, at unit scale.
void CogBuildings::elevatorMatrix(const Block& b, int dept, float out[12]) const {
    mul(doorOrigin_[dept], b.landmark, out);
    normalizeAxes(out);
}

void CogBuildings::ensureModels(int dept, const Block& b) {
    char path[112];
    auto once = [&](uint32_t bit, render::Model& m, const char* name) {
        if (triedModels_ & bit) return;
        triedModels_ |= bit;
        snprintf(path, sizeof(path), "%s%s.ttm", kCogDir, name);
        if (!m.load(path)) TT_LOG("cog buildings: cannot load %s", path);
    };
    char name[32];
    if (dept != kFieldOffice) {
        snprintf(name, sizeof(name), "suit_landmark_%s", kDept[dept]);
        once(1u << dept, landmarks_[dept], name);
        snprintf(name, sizeof(name), "cog_icon_%s", kDept[dept]);
        once(1u << (4 + dept), icons_[dept], name);
    }
    if (!(triedModels_ & (1u << 8))) {
        triedModels_ |= 1u << 8;
        snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%lu_cogsign.ttm",
                 static_cast<unsigned long>(fileZoneOf(zone_)));
        if (!signs_.load(path)) TT_LOG("cog buildings: cannot load %s", path);
    }
    once(1u << 17, suitDoor_, "suit_door");
    if (dept == kFieldOffice) {
        for (int k = 0; k < b.numFlats; ++k) {
            const int w = flats_[b.firstFlat + k].wall;
            if (cogdoTried_ & (1u << w)) continue;
            cogdoTried_ |= 1u << w;
            snprintf(path, sizeof(path), "%scogdo_wall_%d.ttm", kCogDir, w);
            if (!cogdoWalls_[w].load(path)) TT_LOG("cog buildings: cannot load %s", path);
        }
        return;
    }
    once(1u << 9, cab_, "elevator_cab");
    once(1u << 10, leftDoor_, "elevator_left-door");
    once(1u << 11, rightDoor_, "elevator_right-door");
    for (int i = 0; i < 5; ++i) {
        snprintf(name, sizeof(name), "elevator_floor_light_%d", i + 1);
        once(1u << (12 + i), lights_[i], name);
    }
    for (int k = 0; k < b.numFlats; ++k) {
        const int w = flats_[b.firstFlat + k].wall;
        snprintf(name, sizeof(name), "suit_wall_%d", w);
        once(1u << (18 + w), walls_[w], name);
    }
}

void CogBuildings::zoneDrawHook(void* user, render::Model& model, bool far) {
    CogBuildings& self = *static_cast<CogBuildings*>(user);
    if (!self.numHidden_) {
        model.setHidden(0, nullptr, nullptr);
        return;
    }
    const float* lo = model.boundsMin();
    const float* hi = model.boundsMax();
    bool overlap = true;
    for (int k = 0; k < 3; ++k) overlap = overlap && lo[k] <= self.hideHi_[k] + 0.1f && self.hideLo_[k] - 0.1f <= hi[k];
    self.hideFar_ = far;
    model.setHidden(self.hideRevision_, overlap ? &CogBuildings::hideTest : nullptr, &self);
}

// bake_cog_exterior.py: three corners in one hide box, not all within 0.4 of the building's
// base (its local z 0; some landmarks reach below the street, so not the box floor) and not all in one keep box. Far meshes cluster their
// corners, so they test the centroid.
bool CogBuildings::hideTest(void* user, const float* a, const float* b, const float* c) {
    const CogBuildings& self = *static_cast<const CogBuildings*>(user);
    const float centre[3] = {(a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3};
    const float* pts[3] = {a, b, c};
    const int numPts = self.hideFar_ ? 1 : 3;
    if (self.hideFar_) pts[0] = centre;
    for (int h = 0; h < self.numHidden_; ++h) {
        const Block& bk = *self.hidden_[h];
        bool near = true;
        for (int i = 0; i < numPts && near; ++i)
            for (int k = 0; k < 3; ++k) near = near && pts[i][k] >= bk.lo[k] - 0.1f && pts[i][k] <= bk.hi[k] + 0.1f;
        if (!near) continue;
        bool hide = false;
        for (int x = 0; x < bk.numHide && !hide; ++x) {
            const Box& box = self.boxes_[bk.firstBox + x];
            float top = -1e30f;
            bool all = true;
            for (int i = 0; i < numPts && all; ++i) {
                float z = 0;
                all = inBox(box.rows, box.lo, box.hi, pts[i], &z);
                if (z > top) top = z;
            }
            hide = all && top > 0.4f; // local z 0 is the building's base: the street there stays
        }
        if (!hide) continue;
        for (int x = 0; x < bk.numKeep; ++x) {
            const Box& box = self.boxes_[bk.firstBox + bk.numHide + x];
            bool all = true;
            for (int i = 0; i < numPts && all; ++i) all = inBox(box.rows, box.lo, box.hi, pts[i], nullptr);
            if (all) return false;
        }
        return true;
    }
    return false;
}

void CogBuildings::drawSuit(render::Renderer& renderer, const net::Client& client, const net::CogBuilding& b,
                            const Block& bk) const {
    const int dept = deptIndex(b.track);
    auto draw = [&](const render::Model& m, const C3D_Mtx& mtx) {
        if (m.loaded()) renderer.drawModel(const_cast<render::Model&>(m), mtx);
    };
    // setupSuitBuilding: suit_landmark_<dept><level> (one model per department), its sign.
    const C3D_Mtx landmark = toMtx(bk.landmark);
    draw(landmarks_[dept], landmark);
    if (signs_.loaded() && bk.signBatch + 2u * dept + 1 < signs_.numBatches()) {
        for (int part = 0; part < 2; ++part) {
            renderer.setOnlyBatch(bk.signBatch + 2 * dept + part);
            draw(signs_, landmark);
        }
        renderer.setOnlyBatch(-1);
    }
    // loadElevator: the cab with the department icon and one grey light per floor; the
    // doors follow the exterior elevator's state.
    float rows[12];
    elevatorMatrix(bk, dept, rows);
    const C3D_Mtx cab = toMtx(rows);
    draw(cab_, cab);
    draw(icons_[dept], cab);
    float open = 0.0f;
    for (int n = 0; n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        if (!e.active || e.buildingDoId != b.doId) continue;
        const float age = int32_t(net::plat::nowMs() - e.stateStartMs) / 1000.0f;
        const float t = age < 0 ? 0 : age > 1 ? 1 : age;
        if (!strcmp(e.state, "opening")) open = t;
        else if (!strcmp(e.state, "waitEmpty") || !strcmp(e.state, "waitCountdown")) open = 1.0f;
        else if (!strcmp(e.state, "closing")) open = 1.0f - t;
        break;
    }
    for (int side = 0; side < 2; ++side) {
        C3D_Mtx door = cab;
        Mtx_Translate(&door, (side ? -1.0f : 1.0f) * 3.5f * (1.0f - open), 0, 0, true);
        draw(side ? rightDoor_ : leftDoor_, door);
    }
    renderer.setBaseTint(0.5f, 0.5f, 0.5f, 1.0f); // ElevatorConstants.LIGHT_OFF_COLOR
    for (int i = 0; i < 5 && i < b.numFloors; ++i) draw(lights_[i], cab);
    renderer.setBaseTint(1, 1, 1, 1);
    // libtoontown setup_suit_flat_building: a suit wall per Toon flat, suit_door if it had one.
    for (int k = 0; k < bk.numFlats; ++k) {
        const Flat& fl = flats_[bk.firstFlat + k];
        draw(walls_[fl.wall], toMtx(fl.rows));
        if (!fl.door) continue;
        float d[12];
        memcpy(d, fl.rows, sizeof(d));
        for (int j = 0; j < 3; ++j) d[9 + j] += 0.5f * fl.rows[j];
        normalizeAxes(d);
        draw(suitDoor_, toMtx(d));
    }
}
// setupCogdo: the field office (with elevatorB on its door) 15.463 along the suit origin and its
// "<title> Field Office" sign; libtoontown setup_cogdo_flat_building: a cogdo wall per Toon
// flat, suit_door if it had one. setToCogdo colour scales every piece 0.6 (the field office
// and its sign are baked with it).
void CogBuildings::drawCogdo(render::Renderer& renderer, const Block& bk) const {
    auto draw = [&](const render::Model& m, const C3D_Mtx& mtx) {
        if (m.loaded()) renderer.drawModel(const_cast<render::Model&>(m), mtx);
    };
    const C3D_Mtx landmark = toMtx(bk.landmark);
    draw(cogdoShell_, landmark);
    if (signs_.loaded() && bk.signBatch + 2u * kFieldOffice + 1 < signs_.numBatches()) {
        for (int part = 0; part < 2; ++part) {
            renderer.setOnlyBatch(bk.signBatch + 2 * kFieldOffice + part);
            draw(signs_, landmark);
        }
        renderer.setOnlyBatch(-1);
    }
    renderer.setBaseTint(0.6f, 0.6f, 0.6f, 1.0f);
    for (int k = 0; k < bk.numFlats; ++k) {
        const Flat& fl = flats_[bk.firstFlat + k];
        draw(cogdoWalls_[fl.wall], toMtx(fl.rows));
        if (!fl.door) continue;
        float d[12];
        memcpy(d, fl.rows, sizeof(d));
        for (int j = 0; j < 3; ++j) d[9 + j] += 0.5f * fl.rows[j];
        normalizeAxes(d);
        draw(suitDoor_, toMtx(d));
    }
    renderer.setBaseTint(1, 1, 1, 1);
}
// ---- end street look ----

// ---- Cog HQ elevators ----
void CogBuildings::loadHqElevators(uint32_t zone) {
    for (int t = 0; t < kHqTypes; ++t) {
        hqFrame_[t].unload();
        hqLeft_[t].unload();
        hqRight_[t].unload();
    }
    hqSigns_.unload();
    numHq_ = 0;
    // Only Cog HQ hoods have runtime elevators (bake_hq_elevators.py): a failed open of a
    // missing .thq still cost 16 ms of every Toon hood load frame in Old Azahar.
    if (zone < 10000) return;
    char path[112];
    snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%lu.thq", static_cast<unsigned long>(zone));
    FILE* f = fopen(path, "rb");
    if (!f) return; // no runtime elevators in this zone
    char magic[4];
    uint16_t version = 0, count = 0;
    bool ok = readAll(f, magic, 4) && !memcmp(magic, "THQ1", 4) && readAll(f, &version, 2) && version == 1 &&
              readAll(f, &count, 2) && count <= kMaxHq;
    for (int i = 0; ok && i < count; ++i) {
        HqElevator& e = hq_[i];
        uint8_t head[4];
        float tail[3];
        ok = readAll(f, head, 4) && readAll(f, e.rows, 48) && readAll(f, tail, 12) && head[0] < kHqTypes;
        e.type = head[0];
        e.origin = static_cast<int8_t>(head[1]);
        e.sign = head[2];
        e.width = tail[0];
        e.openTime = tail[1] > 0 ? tail[1] : 1;
        e.closeTime = tail[2] > 0 ? tail[2] : 1;
    }
    fclose(f);
    if (!ok) {
        TT_LOG("cog buildings: %s is corrupt, ignored", path);
        return;
    }
    numHq_ = count;
    static const char* const kTypes[kHqTypes] = {"factory", "mint", "vp", "cfo", "cj", "bb"};
    bool signs = false;
    for (int i = 0; i < numHq_; ++i) {
        const int t = hq_[i].type;
        signs |= hq_[i].sign != 255;
        if (hqFrame_[t].loaded()) continue;
        render::Model* parts[3] = {&hqFrame_[t], &hqLeft_[t], &hqRight_[t]};
        static const char* const kParts[3] = {"frame", "left", "right"};
        for (int k = 0; k < 3; ++k) {
            snprintf(path, sizeof(path), "%shqelev_%s_%s.ttm", kCogDir, kTypes[t], kParts[k]);
            if (!parts[k]->load(path)) TT_LOG("cog buildings: cannot load %s", path);
        }
    }
    if (signs) {
        snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%lu_hqsign.ttm", static_cast<unsigned long>(zone));
        if (!hqSigns_.load(path)) TT_LOG("cog buildings: cannot load %s", path);
    }
    TT_LOG("cog buildings: zone %lu has %d HQ elevator spots", static_cast<unsigned long>(zone), numHq_);
}

// The HQ elevator spot an elevator object stands at: the facility elevators by entrance / mint
// origin, a lobby's boss elevator by class.
const CogBuildings::HqElevator* CogBuildings::hqFor(const net::CogElevator& e) const {
    for (int i = 0; i < numHq_; ++i) {
        const HqElevator& h = hq_[i];
        bool match;
        switch (h.type) {
        case 0: match = e.classId == dc::DistributedFactoryElevatorExt::kClassId && e.origin == h.origin; break;
        case 1:
            match = (e.classId == dc::DistributedMintElevatorExt::kClassId ||
                     e.classId == dc::DistributedLawOfficeElevatorExt::kClassId) && e.origin == h.origin;
            break;
        case 2: match = e.classId == dc::DistributedVPElevator::kClassId; break;
        case 3: match = e.classId == dc::DistributedCFOElevator::kClassId; break;
        case 4: match = e.classId == dc::DistributedCJElevator::kClassId; break;
        default: match = e.classId == dc::DistributedBBElevator::kClassId; break;
        }
        if (match) return &h;
    }
    return nullptr;
}

// getElevatorModel's transform: a suit building's cab, an HQ elevator frame, or a golf kart.
bool CogBuildings::elevatorRows(const net::Client& client, const net::CogElevator& e, uint32_t nowMs,
                                float rows[12]) const {
    if (e.buildingDoId) {
        const net::CogBuilding* b = client.findCogBuilding(e.buildingDoId);
        if (!b) return false;
        const Block* bk = findBlock(b->block);
        if (!bk) return false;
        if (b->state == net::CogBuildingState::Cogdo) {
            // The field office's elevatorB, at its door along the suit origin (setupCogdo).
            memcpy(rows, bk->landmark, sizeof(bk->landmark));
            for (int j = 0; j < 3; ++j)
                rows[9 + j] += cogdoDoor_[0] * rows[j] + cogdoDoor_[1] * rows[3 + j] + cogdoDoor_[2] * rows[6 + j];
            return true;
        }
        if (b->state != net::CogBuildingState::Suit) return false;
        elevatorMatrix(*bk, deptIndex(b->track), rows);
        return true;
    }
    if (e.hasPose) {
        float x, y, z;
        if (!kartPose(e, nowMs, &x, &y, &z)) return false;
        const float a = e.h * kDegToRad, c = std::cos(a), s = std::sin(a);
        const float r[12] = {c, s, 0, -s, c, 0, 0, 0, 1, x, y, z};
        memcpy(rows, r, sizeof(r));
        return true;
    }
    if (const HqElevator* h = hqFor(e)) {
        memcpy(rows, h->rows, sizeof(h->rows));
        return true;
    }
    return false;
}

void CogBuildings::draw2D(const net::Client& client, const C3D_Mtx& proj, const C3D_Mtx& view, C3D_FVec eye,
                          uint32_t nowMs) {
    constexpr float kFontLinePx = 30.0f, kBaseline = 0.8f, kMaxDist = 120.0f; // render/ui_font.h line height
    bool cleared = false;
    for (int n = 0; n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        if (!e.active || strcmp(e.state, "waitCountdown") || e.classId == dc::DistributedElevatorInt::kClassId) continue;
        float m[12];
        if (!elevatorRows(client, e, nowMs, m)) continue;
        // timerTask: str(int(duration - elapsed)).
        const float left = elevatorCountdownSec(e) - int32_t(nowMs - e.stateStartMs) / 1000.0f;
        const int secs = left > 0.0f ? int(left) : 0;
        const float lx = 0.0f, ly = 2.0f, lz = 7.5f;
        float p[3];
        for (int j = 0; j < 3; ++j) p[j] = lx * m[j] + ly * m[3 + j] + lz * m[6 + j] + m[9 + j];
        // TextNode faces -y (DistributedCogKart turns its clock H + 180, facing +y).
        const float facing = e.hasPose ? 1.0f : -1.0f;
        const float vx = eye.x - p[0], vy = eye.y - p[1], vz = eye.z - p[2];
        if ((vx * m[3] + vy * m[4] + vz * m[5]) * facing <= 0.0f) continue;
        if (vx * vx + vy * vy + vz * vz > kMaxDist * kMaxDist) continue;
        const float zLen = std::sqrt(m[6] * m[6] + m[7] * m[7] + m[8] * m[8]);
        const float height = 2.0f * zLen;
        float sx, sy, depth, ux, uy;
        if (!ui::projectToScreen(proj, view, p[0], p[1], p[2], &sx, &sy, &depth, 300.0f) || depth <= 0.0f) continue;
        if (!ui::projectToScreen(proj, view, p[0], p[1], p[2] + height, &ux, &uy, nullptr, 400.0f)) continue;
        const float linePx = std::sqrt((ux - sx) * (ux - sx) + (uy - sy) * (uy - sy));
        if (linePx < 2.0f) continue;
        if (!clockBuf_) clockBuf_ = C2D_TextBufNew(64);
        if (!clockBuf_) return;
        if (!cleared) {
            C2D_TextBufClear(clockBuf_);
            cleared = true;
        }
        char text[8];
        snprintf(text, sizeof(text), "%d", secs);
        C2D_Text t;
        render::textParseSign(&t, clockBuf_, text);
        const float scale = linePx / kFontLinePx;
        float w = 0.0f;
        C2D_TextGetDimensions(&t, scale, scale, &w, nullptr);
        C2D_DrawText(&t, C2D_WithColor, sx - w * 0.5f, sy - kBaseline * kFontLinePx * scale, 0.5f, scale, scale,
                     C2D_Color32f(0.5f, 0.5f, 0.5f, 1.0f));
    }
}

// An HQ elevator model exists while its DistributedElevator does (setupElevator / delete):
// the facility elevators by entrance / mint origin, a lobby's boss elevator by class.
void CogBuildings::drawHqElevators(render::Renderer& renderer, const net::Client& client) const {
    for (int i = 0; i < numHq_; ++i) {
        const HqElevator& h = hq_[i];
        const net::CogElevator* found = nullptr;
        for (int n = 0; n < net::kMaxCogElevators && !found; ++n) {
            const net::CogElevator& e = client.cogElevatorSlot(n);
            if (e.active && hqFor(e) == &h) found = &e;
        }
        if (!found) continue;
        // ElevatorUtils: doors at (0, 0, 0) open, (+-width, 0, 0) closed; waitEmpty forces
        // them open, opening / closing slide over ElevatorData's open / close time.
        const float age = int32_t(net::plat::nowMs() - found->stateStartMs) / 1000.0f;
        float open = 0.0f;
        if (!strcmp(found->state, "opening")) open = age / h.openTime;
        else if (!strcmp(found->state, "waitEmpty") || !strcmp(found->state, "waitCountdown")) open = 1.0f;
        else if (!strcmp(found->state, "closing")) open = 1.0f - age / h.closeTime;
        open = open < 0 ? 0 : open > 1 ? 1 : open;
        const C3D_Mtx frame = toMtx(h.rows);
        if (hqFrame_[h.type].loaded()) renderer.drawModel(const_cast<render::Model&>(hqFrame_[h.type]), frame);
        for (int side = 0; side < 2; ++side) {
            const render::Model& door = side ? hqRight_[h.type] : hqLeft_[h.type];
            if (!door.loaded()) continue;
            C3D_Mtx m = frame;
            Mtx_Translate(&m, (side ? -1.0f : 1.0f) * h.width * (1.0f - open), 0, 0, true);
            renderer.drawModel(const_cast<render::Model&>(door), m);
        }
        if (h.sign != 255 && hqSigns_.loaded() && h.sign < hqSigns_.numBatches()) {
            C3D_Mtx identity;
            Mtx_Identity(&identity);
            renderer.setOnlyBatch(h.sign);
            renderer.drawModel(const_cast<render::Model&>(hqSigns_), identity);
            renderer.setOnlyBatch(-1);
        }
    }
}
// ---- end Cog HQ elevators ----

} // namespace tt::world
