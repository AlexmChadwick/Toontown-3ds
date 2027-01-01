#include "world/cog_buildings.h"

#include <cstdlib>
#include <cstddef>
#include <cstring>

#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "core/read_snapshot.h"
#include "net/net_platform.h"
#include "render/ui_font.h"
#include "render/placed_bounds.h"
#include "ui/balloons.h"
#include "world/elevator_pose.h"
#include "world/elevator_text.h"
#include "world/place.h"

namespace tt::world {
namespace {
constexpr float kDegToRad = 3.14159265f / 180.0f;
constexpr float kBoardRadius = 5.0f;
const char* kDept[] = {"c", "l", "m", "s"};
}

void CogBuildings::setZone(uint32_t zone, data::SnapshotBytes* exterior) {
    zone_ = zone;
    requestedElevator_ = 0;
    requestMs_ = 0;
    closedBlock_ = UINT32_MAX;
    for (Anchor& a : anchors_) a = Anchor{};

    // Cog buildings and field offices only stand on streets. The Cog landmark, sign and
    // flats load when a building of that department is first seen (ensureModels).
    const bool street = placeKind(zone) == PlaceKind::Street;
    unloadExterior();
    if (street) loadExterior(zone, exterior);
    // ---- cogdo exterior: load geometry and door anchor once per street ----
    cogdoShell_.unload();
    if (street) cogdoShell_.load("sdmc:/3ds/toontown3ds/data/cogdo/shell.ttm");
    FILE* cogdoPoints = street ? fopen("sdmc:/3ds/toontown3ds/data/cogdo/points.bin", "rb") : nullptr;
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
    // ---- end cogdo exterior ----
    kart_.unload();
    if (zone == 10000) kart_.load("sdmc:/3ds/toontown3ds/data/cogbldg/cog_kart.ttm"); // Bossbot HQ
    loadHqElevators(zone);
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
    place.buildingRoots(roots);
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

namespace {
using Building = net::CogBuilding;
using State = net::CogBuildingState;

bool dropping(const Building& b) {
    return b.state == State::BecomingSuit || b.cogdoDrop;
}

// One static facade replaces the other at the stock stash boundary.
// The native street has no separate movable Toon facade for the squash.
bool showsFacade(const Building& b, uint32_t nowMs) {
    if (b.state == State::Suit) return true;
    const int32_t elapsed = int32_t(nowMs - b.stateStartMs);
    if (dropping(b)) return elapsed >= 6800; // 85% of the eight-second drop
    if (b.state == State::BecomingToon || b.state == State::BecomingToonFromCogdo)
        return elapsed < (b.victoryRun ? 7000 : 6000); // doors, optional run, half of the transformation
    return b.state == State::Cogdo || b.suitVictory;
}

} // namespace

void CogBuildings::pumpAssets(const net::Client& client, uint32_t nowMs) {
    if (!numBlocks_) return;
    // Resolve the authoritative slots once per frame, before either eye.
    // cabSlot() admits an elevator only once its owner's facade is published.
    const Block* owned[kMaxHidden];
    uint8_t ownedDept[kMaxHidden];
    int numOwned = 0;
    const bool pending = loading();
    // Index the bounded TSB table, never the arbitrary DNA block number.
    // Resolve overlaps before queuing models or measuring any shared flats.
    uint8_t owner[kMaxAnchors] = {};
    static_assert(kMaxHidden < 256, "zero is the empty entry");
    for (int n = 0; n < net::kMaxCogBuildings; ++n) {
        const Building& b = client.cogBuildingSlot(n);
        if (!b.active || b.state == State::Unknown) continue;
        const Block* bk = findBlock(b.block);
        if (!bk) continue;
        auto& slot = owner[bk - blocks_];
        if (!slot || newerCogOwner(b, client.cogBuildingSlot(slot - 1))) slot = uint8_t(n + 1);
    }
    for (int index = 0; index < numBlocks_; ++index) {
        if (!owner[index]) continue;
        const int n = owner[index] - 1;
        const Building& b = client.cogBuildingSlot(n);
        const Block* bk = &blocks_[index];
        if (!showsFacade(b, nowMs)) {
            // Give the bounded batch the drop interval to read from SD.
            if (dropping(b)) ensureModels(b.cogdoDrop ? kFieldOffice : deptIndex(b.track), *bk);
            continue;
        }
        const int dept = facadeDept(b);
        if (numOwned >= numHidden_ || hidden_[numOwned] != bk || hiddenDept_[numOwned] != dept)
            ensureModels(dept, *bk);
        visibleSlots_[numOwned] = static_cast<uint8_t>(n);
        ownedDept[numOwned] = dept;
        owned[numOwned++] = bk;
    }
    if (loading()) {
        const uint64_t now = osGetTime();
        if (!pending) exteriorStart_ = now;
        if (!AssetLoader::available() || now - exteriorStart_ >= 2500) {
            TT_LOG("cog buildings: finishing delayed models on zone %lu", static_cast<unsigned long>(zone_));
            exteriorModels_.finishNow();
        } else {
            exteriorModels_.pump();
        }
    }
    // Never hide a Toon block while its replacement is still streaming.
    // Keep previously displayed buildings that are still owned, and restore
    // vacated blocks immediately even if an unrelated takeover is pending.
    int visible = 0;
    for (int i = 0; i < numOwned; ++i) {
        int dept = ownedDept[i];
        if (loading()) {
            int j = 0;
            while (j < numHidden_ && hidden_[j] != owned[i]) ++j;
            if (j == numHidden_) continue;
            // A transfer between two Cog owners must never flash the
            // underlying Toon storefront while the new skin is in flight.
            dept = hiddenDept_[j];
        }
        // Only validate new facades. A failed or incomplete SD bake must
        // never punch holes in the street by hiding the original flats.
        if (visible >= numHidden_ || owned[i] != hidden_[visible] || dept != hiddenDept_[visible]) {
            if (!hasExterior(dept, *owned[i])) continue;
            measureExterior(visible, dept, *owned[i]);
        }
        owned[visible] = owned[i];
        ownedDept[visible] = dept;
        visibleSlots_[visible++] = visibleSlots_[i];
    }
    numOwned = visible;
    bool changed = numOwned != numHidden_;
    for (int i = 0; !changed && i < numOwned; ++i) changed = owned[i] != hidden_[i];
    if (!changed) {
        // A new department on the same block uses the same triangle mask.
        for (int i = 0; i < numOwned; ++i) {
            if (ownedDept[i] == hiddenDept_[i]) continue;
            hiddenDept_[i] = ownedDept[i];
            TT_LOG("cog buildings: replaced exterior on block %u without changing mask", unsigned(owned[i]->block));
        }
        return;
    }
    static uint32_t revisions = 0;
    numHidden_ = numOwned;
    for (int i = 0; i < numOwned; ++i) {
        hidden_[i] = owned[i];
        hiddenDept_[i] = ownedDept[i];
    }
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

void CogBuildings::update(net::Client& client, float x, float y, float z, uint32_t nowMs) {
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
        const int slot = cabSlot(client, e);
        if (slot < 0) continue; // a replaced building, or its facade is not up yet
        // The elevator stands on the suit landmark's door origin, or (field office) on the
        // field office's door, 15.463 along the same suit origin.
        float cab[12];
        cabRows(slot, cab);
        const float dx = x - cab[9], dy = y - cab[10], dz = z - cab[11];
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
        const int slot = e.active ? cabSlot(client, e) : -1;
        if (slot < 0 || hiddenDept_[slot] == kFieldOffice) continue;
        float m[12];
        cabRows(slot, m);
        *x = m[9], *y = m[10], *z = m[11];
        *h = atan2f(-m[3], m[4]) / kDegToRad + 180.0f; // facing into the cab
        return true;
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

// The street's blended cards (lamp glow, leaves, glass) test depth but do not
// write it. A facade submitted after them would paint over every card in front
// of it, so these go first. All Cog blended pieces sit on their own solid
// backing, which the street behind them cannot overwrite.
void CogBuildings::drawFacades(render::Renderer& renderer, const net::Client& client, uint32_t drawMs) const {
    for (int i = 0; i < numHidden_; ++i) {
        const bool office = hiddenDept_[i] == kFieldOffice;
        if (renderer.inView(landmarkBounds_[i])) {
            if (office) drawCogdo(renderer, i);
            else drawSuit(renderer, client, i, drawMs);
        }
        // A neighboring wall can remain visible past the edge of the landmark.
        drawFlats(renderer, *hidden_[i], office);
    }
}

// HQ elevators hang on the zone's own walls and follow them.
void CogBuildings::draw(render::Renderer& renderer, const net::Client& client, uint32_t drawMs) const {
    drawHqElevators(renderer, client, drawMs);
    for (int n = 0; kart_.loaded() && n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        float kx, ky, kz;
        if (!e.active || !e.hasPose || !kartPose(e, drawMs, &kx, &ky, &kz)) continue;
        C3D_Mtx m;
        Mtx_Identity(&m);
        Mtx_Translate(&m, kx, ky, kz, true);
        Mtx_RotateZ(&m, e.h * kDegToRad, true);
        renderer.drawModel(const_cast<render::Model&>(kart_), m);
    }
}

void CogBuildings::shutdown() {
    if (clockBuf_) C2D_TextBufDelete(clockBuf_);
    clockBuf_ = nullptr;
    kart_.unload();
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

int CogBuildings::facadeDept(const Building& b) {
    return b.state == State::Cogdo || b.state == State::BecomingToonFromCogdo ? kFieldOffice : deptIndex(b.track);
}

int CogBuildings::deptIndex(int8_t track) {
    switch (track) { // setSuitData sends ord(dept)
    case 'l': return 1;
    case 'm': return 2;
    case 's': return 3;
    default: return 0;
    }
}

void CogBuildings::loadExterior(uint32_t zone, data::SnapshotBytes* exterior) {
    char path[112];
    if (!exteriorOk_) {
        snprintf(path, sizeof(path), "%ssuit_exterior.bin", kCogDir);
        if (FILE* f = fopen(path, "rb")) {
            char magic[4];
            uint16_t version = 0, count = 0;
            exteriorOk_ = readAll(f, magic, 4) && !memcmp(magic, "TCX1", 4) && readAll(f, &version, 2) &&
                          version == 1 && readAll(f, &count, 2) && count == kDepts;
            for (int d = 0; exteriorOk_ && d < kDepts; ++d)
                exteriorOk_ = readAll(f, signOrigin_[d], 48) && readAll(f, doorOrigin_[d], 48);
            fclose(f);
        }
        if (!exteriorOk_) TT_LOG("cog buildings: %s missing or bad", path);
    }
    snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%lu.tsb", static_cast<unsigned long>(zone));
    tt::data::ReadSnapshot input(path, exterior);
    FILE* f = input.get();
    if (!f) {
        TT_LOG("cog buildings: no %s (Cog buildings keep the Toon look)", path);
        return;
    }
    char magic[4];
    uint16_t version = 0, count = 0;
    bool ok = readAll(f, magic, 4) && !memcmp(magic, "TSB1", 4) && readAll(f, &version, 2) && version == 2 &&
              readAll(f, &count, 2) && count <= kMaxAnchors;
    // u16 offsets index flats_ / boxes_.
    // Two passes: count flats and boxes, then read into exact-size arrays.
    long start = ftell(f);
    int flats = 0, boxes = 0;
    for (int i = 0; ok && i < count; ++i) {
        uint16_t head[6];
        ok = readAll(f, head, 12);
        if (!ok) break;
        flats += head[2];
        boxes += head[3] + head[4];
        ok = fseek(f, 72 + head[2] * 52 + (head[3] + head[4]) * 72, SEEK_CUR) == 0;
    }
    if (flats > 65535 || boxes > 65535) ok = false;
    if (ok) {
        blocks_ = static_cast<Block*>(calloc(count ? count : 1, sizeof(Block)));
        flats_ = static_cast<Flat*>(calloc(flats ? flats : 1, sizeof(Flat)));
        boxes_ = static_cast<Box*>(calloc(boxes ? boxes : 1, sizeof(Box)));
        ok = blocks_ && flats_ && boxes_ && fseek(f, start, SEEK_SET) == 0;
    }
    // TSB2 uses the same little-endian row layout on ARM. Read two
    // contiguous arrays per block instead of thousands of stdio calls.
    static_assert(sizeof(Flat) == 52 && offsetof(Flat, wall) == 48 && offsetof(Flat, door) == 49 &&
                  offsetof(Flat, doorStep) == 50);
    static_assert(sizeof(Box) == 72 && offsetof(Box, lo) == 48 && offsetof(Box, hi) == 60);
    int nf = 0, nb = 0;
    for (int i = 0; ok && i < count; ++i) {
        Block& b = blocks_[i];
        uint16_t pad;
        ok = readAll(f, &b.block, 2) && readAll(f, &b.signBatch, 2) && readAll(f, &b.numFlats, 2) &&
             readAll(f, &b.numHide, 2) && readAll(f, &b.numKeep, 2) && readAll(f, &pad, 2) &&
             readAll(f, b.landmark, 48) && readAll(f, b.lo, 12) && readAll(f, b.hi, 12);
        if (!ok) break;
        const int nBoxes = b.numHide + b.numKeep;
        b.firstFlat = static_cast<uint16_t>(nf);
        b.firstBox = static_cast<uint16_t>(nb);
        ok = b.numFlats <= flats - nf && nBoxes <= boxes - nb &&
             (!b.numFlats || readAll(f, flats_ + nf, b.numFlats * sizeof(Flat))) &&
             (!nBoxes || readAll(f, boxes_ + nb, nBoxes * sizeof(Box)));
        for (int k = 0; ok && k < b.numFlats; ++k) ok = flats_[nf + k].wall < kWalls;
        nf += b.numFlats;
        nb += nBoxes;
    }
    ok = ok && nf == flats && nb == boxes;
    if (!ok) {
        TT_LOG("cog buildings: %s is corrupt, ignored", path);
        unloadExterior();
        return;
    }
    separateFlats(flats_, flats);
    numBlocks_ = count;
    indexBlocks();
    TT_LOG("cog buildings: %s: %d blocks, %d flats, %d boxes", path, count, flats, boxes);
}

void CogBuildings::unloadExterior() {
    exteriorModels_.clear();
    free(blocks_);
    free(flats_);
    free(boxes_);
    blocks_ = nullptr;
    flats_ = nullptr;
    boxes_ = nullptr;
    numBlocks_ = 0;
    numHidden_ = 0;
    hideRevision_ = 0;
    for (render::Model& m : landmarks_) m.unload();
    for (render::Model& m : icons_) m.unload();
    for (render::Model& m : walls_) m.unload();
    for (render::Model& m : cogdoWalls_) m.unload();
    cogdoTried_ = 0;
    testedSheets_ = frontSheets_ = 0;
    for (render::Model& m : lights_) m.unload();
    suitDoor_.unload();
    signs_.unload();
    cab_.unload();
    leftDoor_.unload();
    rightDoor_.unload();
    triedModels_ = 0;
}

void CogBuildings::indexBlocks() {
    memset(blockIndex_, 0, sizeof(blockIndex_));
    for (int i = 0; i < numBlocks_; ++i) {
        const auto id = blocks_[i].block;
        if (id < kMaxBlock && !blockIndex_[id]) blockIndex_[id] = uint8_t(i + 1);
    }
}

const CogBuildings::Block* CogBuildings::findBlock(uint32_t block) const {
    if (!exteriorOk_ || !numBlocks_) return nullptr;
    if (block < kMaxBlock) return blockIndex_[block] ? &blocks_[blockIndex_[block] - 1] : nullptr;
    // TSB stores a full u16. Sparse IDs outside the anchor range remain valid.
    for (int i = 0; i < numBlocks_; ++i)
        if (blocks_[i].block == block) return &blocks_[i];
    return nullptr;
}

bool CogBuildings::blockOwned(const net::Client& client, uint32_t block, uint32_t nowMs) const {
    const Building* owner = client.cogBuildingOwner(block);
    return owner && showsFacade(*owner, nowMs);
}

int CogBuildings::facadeSlot(const Building& b) const {
    const int dept = facadeDept(b);
    for (int i = 0; i < numHidden_; ++i)
        if (hidden_[i]->block == b.block) return hiddenDept_[i] == dept ? i : -1;
    return -1;
}

int CogBuildings::cabSlot(const net::Client& client, const net::CogElevator& e) const {
    const Building* b = client.findCogBuilding(e.buildingDoId);
    if (!b || client.cogBuildingOwner(b->block) != b) return -1;
    if (b->state != State::Suit && (b->state != State::Cogdo || b->cogdoDrop)) return -1;
    return facadeSlot(*b);
}

void CogBuildings::cabRows(int slot, float rows[12]) const {
    const Block& block = *hidden_[slot];
    if (hiddenDept_[slot] != kFieldOffice) {
        elevatorMatrix(block, hiddenDept_[slot], rows);
        return;
    }
    // The field office's elevatorB, at its door along the suit origin (setupCogdo).
    memcpy(rows, block.landmark, sizeof(block.landmark));
    for (int j = 0; j < 3; ++j)
        rows[9 + j] += cogdoDoor_[0] * rows[j] + cogdoDoor_[1] * rows[3 + j] + cogdoDoor_[2] * rows[6 + j];
}

bool CogBuildings::closesDoor(const net::Client& client, uint32_t block, uint32_t nowMs) {
    if (!blockOwned(client, block, nowMs)) return false;
    // The Toon mesh stays up while its replacement loads or if it cannot. Say
    // that its door is shut. The short wait lets a ready facade appear first.
    const bool touching = closedBlock_ == block && nowMs - closedSeenMs_ < 1000;
    if (!touching) {
        closedBlock_ = block;
        closedStartMs_ = nowMs;
        closedNoticed_ = false;
    }
    closedSeenMs_ = nowMs;
    if (!closedNoticed_ && nowMs - closedStartMs_ >= 250 && facadeSlot(*client.cogBuildingOwner(block)) < 0) {
        closedNoticed_ = true;
        message_ = "This building's door is closed right now.";
    }
    return true;
}

// loadElevator: the elevator hangs on the landmark's *_door_origin, at unit scale.
void CogBuildings::elevatorMatrix(const Block& b, int dept, float out[12]) const {
    mul(doorOrigin_[dept], b.landmark, out);
    normalizeAxes(out);
}

void CogBuildings::ensureModels(int dept, const Block& b) {
    char path[112];
    auto queue = [&](render::Model& model) {
        if (!exteriorModels_.load(model, path) && !model.load(path))
            TT_LOG("cog buildings: cannot load %s", path);
    };
    auto once = [&](uint32_t bit, render::Model& m, const char* name) {
        if (triedModels_ & bit) return;
        triedModels_ |= bit;
        snprintf(path, sizeof(path), "%s%s.ttm", kCogDir, name);
        queue(m);
    };
    char name[32];
    if (dept != kFieldOffice && !(triedModels_ & (1u << dept))) {
        snprintf(name, sizeof(name), "suit_landmark_%s", kDept[dept]);
        once(1u << dept, landmarks_[dept], name);
        snprintf(name, sizeof(name), "cog_icon_%s", kDept[dept]);
        once(1u << (4 + dept), icons_[dept], name);
    }
    if (!(triedModels_ & (1u << 8))) {
        triedModels_ |= 1u << 8;
        snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/zones/%lu_cogsign.ttm", static_cast<unsigned long>(zone_));
        queue(signs_);
    }
    once(1u << 17, suitDoor_, "suit_door");
    if (dept == kFieldOffice) {
        for (int k = 0; k < b.numFlats; ++k) {
            const int w = flats_[b.firstFlat + k].wall;
            if (cogdoTried_ & (1u << w)) continue;
            cogdoTried_ |= 1u << w;
            snprintf(path, sizeof(path), "%scogdo_wall_%d.ttm", kCogDir, w);
            queue(cogdoWalls_[w]);
        }
        return;
    }
    once(1u << 9, cab_, "elevator_cab");
    once(1u << 10, leftDoor_, "elevator_left-door");
    once(1u << 11, rightDoor_, "elevator_right-door");
    for (int i = 0; i < 5; ++i) {
        if (triedModels_ & (1u << (12 + i))) continue;
        snprintf(name, sizeof(name), "elevator_floor_light_%d", i + 1);
        once(1u << (12 + i), lights_[i], name);
    }
    for (int k = 0; k < b.numFlats; ++k) {
        const int w = flats_[b.firstFlat + k].wall;
        if (triedModels_ & (1u << (18 + w))) continue;
        snprintf(name, sizeof(name), "suit_wall_%d", w);
        once(1u << (18 + w), walls_[w], name);
    }
}

bool CogBuildings::hasExterior(int dept, const Block& block) const {
    const bool office = dept == kFieldOffice;
    if (office) {
        if (!cogdoShell_.loaded()) return false;
    } else if (!landmarks_[dept].loaded() || !cab_.loaded() || !leftDoor_.loaded() || !rightDoor_.loaded()) {
        return false;
    }
    for (int k = 0; k < block.numFlats; ++k) {
        const Flat& flat = flats_[block.firstFlat + k];
        if (!(office ? cogdoWalls_ : walls_)[flat.wall].loaded() || (flat.door && !suitDoor_.loaded()))
            return false;
    }
    return true;
}

namespace {
// Temporary selection for one revision. Unmeasurable geometry or more
// candidates than fit falls back to the complete test.
struct HideCandidates {
    // Preserve ownership order. Each span has hide boxes followed by keep
    // boxes, in their original order within the block.
    struct Span { u16 block, begin, split, end; };
    CogBuildings* owner;
    Span* spans;
    int count = -1;
    static constexpr int kCapacity = 256;
    u16 ids[kCapacity];
};

// Extremes of the same affine projection as inBox(). The padded batch
// bound includes every original corner and every far-triangle centroid.
bool overlapsBox(const render::BatchBounds& bounds, const float* rows, const float* lo, const float* hi) {
    for (int j = 0; j < 3; ++j) {
        const float x = rows[j], y = rows[3 + j], z = rows[6 + j], t = rows[9 + j];
        const float a = (x < 0 ? bounds.hi : bounds.lo)[0] * x +
                        (y < 0 ? bounds.hi : bounds.lo)[1] * y +
                        (z < 0 ? bounds.hi : bounds.lo)[2] * z + t;
        if (a > hi[j]) return false;
        const float b = (x < 0 ? bounds.lo : bounds.hi)[0] * x +
                        (y < 0 ? bounds.lo : bounds.hi)[1] * y +
                        (z < 0 ? bounds.lo : bounds.hi)[2] * z + t;
        if (b < lo[j]) return false;
    }
    return true;
}
} // namespace

void CogBuildings::zoneDrawHook(void* user, render::Model& model, bool far) {
    CogBuildings& self = *static_cast<CogBuildings*>(user);
    if (model.hiddenRevision() == self.hideRevision_) return;
    if (!self.numHidden_) {
        model.setHidden(0, nullptr, nullptr);
        return;
    }
    const float* lo = model.boundsMin();
    const float* hi = model.boundsMax();
    bool overlap = true;
    for (int k = 0; k < 3; ++k) overlap = overlap && lo[k] <= self.hideHi_[k] + 0.1f && self.hideLo_[k] - 0.1f <= hi[k];
    if (!overlap) {
        model.setHidden(self.hideRevision_, nullptr, nullptr);
        return;
    }
    auto prepare = [](void* user, const render::BatchBounds* region) {
        auto& test = *static_cast<HideCandidates*>(user);
        if (!region) { test.count = -1; return true; }
        const auto& bounds = *region;
        const CogBuildings& self = *test.owner;
        int n = 0;
        test.count = 0;
        for (int h = 0; h < self.numHidden_; ++h) {
            const Block& bk = *self.hidden_[h];
            bool near = true;
            for (int k = 0; k < 3; ++k)
                near = near && bounds.lo[k] <= bk.hi[k] + 0.1f && bk.lo[k] - 0.1f <= bounds.hi[k];
            if (!near) continue;
            const int begin = n;
            int split = n;
            for (int x = 0; x < bk.numHide + bk.numKeep; ++x) {
                if (x == bk.numHide) {
                    if (n == begin) break;
                    split = n;
                }
                const Box& box = self.boxes_[bk.firstBox + x];
                if (!overlapsBox(bounds, box.rows, box.lo, box.hi)) continue;
                if (n == HideCandidates::kCapacity) {
                    test.count = -1;
                    return true;
                }
                test.ids[n++] = u16(bk.firstBox + x);
            }
            if (n == begin) continue;
            if (!bk.numKeep) split = n;
            test.spans[test.count++] = {u16(h), u16(begin), u16(split), u16(n)};
        }
        return test.count != 0;
    };
    HideCandidates::Span spans[kMaxHidden];
    HideCandidates test;
    test.owner = &self;
    test.spans = spans;
    self.hideFar_ = far;
    model.setHidden(self.hideRevision_, &CogBuildings::hideTest, &test, prepare);
}

// bake_cog_exterior.py: three corners in one hide box, not all within 0.4 of the building's
// base (its local z 0; some landmarks reach below the street, so not the box floor) and not all in one keep box. Far meshes cluster their
// corners, so they test the centroid.
bool CogBuildings::hideTest(void* user, const float* a, const float* b, const float* c) {
    const auto& test = *static_cast<const HideCandidates*>(user);
    const CogBuildings& self = *test.owner;
    const float centre[3] = {(a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3};
    const float* pts[3] = {a, b, c};
    const int numPts = self.hideFar_ ? 1 : 3;
    if (self.hideFar_) pts[0] = centre;
    const int count = test.count < 0 ? self.numHidden_ : test.count;
    for (int h = 0; h < count; ++h) {
        const auto* span = test.count < 0 ? nullptr : &test.spans[h];
        const Block& bk = *self.hidden_[span ? span->block : h];
        bool near = true;
        for (int i = 0; i < numPts && near; ++i)
            for (int k = 0; k < 3; ++k) near = near && pts[i][k] >= bk.lo[k] - 0.1f && pts[i][k] <= bk.hi[k] + 0.1f;
        if (!near) continue;
        bool hide = false;
        const int first = span ? span->begin : bk.firstBox;
        const int split = span ? span->split : first + bk.numHide;
        const int end = span ? span->end : split + bk.numKeep;
        for (int x = first; x < split && !hide; ++x) {
            const Box& box = self.boxes_[span ? test.ids[x] : x];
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
        for (int x = split; x < end; ++x) {
            const Box& box = self.boxes_[span ? test.ids[x] : x];
            bool all = true;
            for (int i = 0; i < numPts && all; ++i) all = inBox(box.rows, box.lo, box.hi, pts[i], nullptr);
            // A neighbouring storefront is protected from this block's
            // mask. It may have its own Cog owner later in the list.
            if (all) {
                hide = false;
                break;
            }
        }
        if (hide) return true;
    }
    return false;
}

namespace {
// Parallel Cog pieces closer than kFlatGap would share depth values at street
// range. Pieces move out in kFlatStep units, far below anything visible.
constexpr float kFlatStep = 0.04f, kFlatGap = 0.03f;
constexpr int kFlatSteps = 12;

float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// The unit normal of the side a wall faces (local -Y, also when mirrored).
bool flatNormal(const float* rows, float n[3]) {
    const float *x = rows, *z = rows + 6;
    n[0] = x[1] * z[2] - x[2] * z[1];
    n[1] = x[2] * z[0] - x[0] * z[2];
    n[2] = x[0] * z[1] - x[1] * z[0];
    const float len = sqrtf(dot3(n, n));
    if (!(len > 1e-3f)) return false;
    for (int k = 0; k < 3; ++k) n[k] /= len;
    return true;
}

void pushOut(float* rows, const float n[3], float distance) {
    for (int k = 0; k < 3; ++k) rows[9 + k] += n[k] * distance;
}

// suit_door stands in the middle of its wall, at unit scale.
void flatDoor(const float* rows, int step, float* door) {
    memcpy(door, rows, 12 * sizeof(float));
    for (int j = 0; j < 3; ++j) door[9 + j] += 0.5f * rows[j];
    normalizeAxes(door);
    float n[3];
    if (step && flatNormal(rows, n)) pushOut(door, n, kFlatStep * step);
}

// The door's outline as a wall: origin at its corner, axes 5 wide and 8.5 high.
void doorOutline(const float* door, float* rows) {
    memcpy(rows, door, 12 * sizeof(float));
    for (int k = 0; k < 3; ++k) {
        rows[9 + k] -= 2.5f * door[k];
        rows[k] *= 5.0f;
        rows[6 + k] *= 8.5f;
    }
}

// The distance from wall b to wall a along their common normal: the nearest
// corner, signed, or 0 if they cross. False if they do not cover each other.
bool flatGap(const float* a, const float n[3], const float* b, const float m[3], float* gap) {
    if (dot3(n, m) < 0.9999f) return false;
    const float xx = dot3(a, a), zz = dot3(a + 6, a + 6);
    if (!(xx > 0) || !(zz > 0)) return false;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int c = 0; c < 4; ++c) {
        float d[3];
        for (int k = 0; k < 3; ++k) d[k] = b[9 + k] + (c & 1 ? b[k] : 0) + (c & 2 ? b[6 + k] : 0) - a[9 + k];
        const float at[3] = {dot3(d, a) / xx, dot3(d, a + 6) / zz, -dot3(d, n)};
        for (int k = 0; k < 3; ++k) {
            if (at[k] < lo[k]) lo[k] = at[k];
            if (at[k] > hi[k]) hi[k] = at[k];
        }
    }
    // Neighbours share an edge. Rounding there is not an overlap.
    const float ex = 0.002f / sqrtf(xx), ez = 0.002f / sqrtf(zz);
    if (lo[0] > 1 - ex || hi[0] < ex || lo[1] > 1 - ez || hi[1] < ez) return false;
    *gap = lo[2] > 0 ? lo[2] : hi[2] < 0 ? hi[2] : 0;
    return true;
}
} // namespace

// DNA lets flat buildings run into each other on one facade, and their Cog
// walls are different textures in exactly the same plane. Toon pieces outside
// the block's mask can share it too. Move every wall out by at least one step,
// with overlapping walls on different steps, then each door in front of all the
// walls and earlier doors it covers. Done once per street under the loading
// card. Drawing uses the adjusted rows like any others.
void CogBuildings::separateFlats(Flat* flats, int count) {
    struct Normal { float v[3]; bool valid; };
    auto* normals = static_cast<Normal*>(malloc(sizeof(Normal) * (count ? count : 1)));
    if (!normals) return; // the walls still draw
    for (int i = 0; i < count; ++i) normals[i].valid = flatNormal(flats[i].rows, normals[i].v);
    for (int i = 0; i < count; ++i) {
        Flat& wall = flats[i];
        wall.doorStep = 0;
        const float* n = normals[i].v;
        for (int step = 1; normals[i].valid && step <= kFlatSteps; ++step) {
            pushOut(wall.rows, n, kFlatStep);
            bool clear = true;
            for (int k = 0; k < i && clear; ++k) {
                float gap;
                if (normals[k].valid && flatGap(wall.rows, n, flats[k].rows, normals[k].v, &gap))
                    clear = std::fabs(gap) >= kFlatGap;
            }
            if (clear) break;
        }
    }
    for (int i = 0; i < count; ++i) {
        Flat& own = flats[i];
        const float* n = normals[i].v;
        for (int step = 1; own.door && normals[i].valid && step <= kFlatSteps; ++step) {
            own.doorStep = uint8_t(step);
            float door[12], outline[12];
            flatDoor(own.rows, step, door);
            doorOutline(door, outline);
            bool clear = true;
            for (int k = 0; k < count && clear; ++k) {
                const Flat& other = flats[k];
                const float* m = normals[k].v;
                if (!normals[k].valid || dot3(n, m) < 0.9999f) continue;
                float gap;
                // A wall well in front of the door hides it, as it should.
                if (flatGap(outline, n, other.rows, m, &gap)) clear = gap >= kFlatGap || gap < -kFlatStep * kFlatSteps;
                if (!clear || k >= i || !other.door) continue;
                float there[12], rows[12];
                flatDoor(other.rows, other.doorStep, there);
                doorOutline(there, rows);
                if (flatGap(outline, n, rows, m, &gap)) clear = std::fabs(gap) >= kFlatGap;
            }
            if (clear) break;
        }
    }
    free(normals);
}

void CogBuildings::measureExterior(int slot, int dept, const Block& block) {
    // Every model here is immutable until unloadExterior. Calculate once
    // per ownership change, not once per model for every frame and eye.
    auto add = [](render::BatchBounds& box, const render::Model& model, const float* rows, float travel = 0.0f) {
        if (model.loaded()) render::includePlaced(box, rows, model.posOffset(), model.posScale(), travel);
    };
    auto& landmark = landmarkBounds_[slot];
    landmark = render::emptyBounds();
    const bool office = dept == kFieldOffice;
    add(landmark, office ? cogdoShell_ : landmarks_[dept], block.landmark);
    add(landmark, signs_, block.landmark);
    signFacing_[slot] = render::FlatFacing::sign(signs_, block.signBatch + 2u * dept, block.landmark);
    if (!office) {
        float cab[12];
        elevatorMatrix(block, dept, cab);
        cabPlacement_[slot] = toMtx(cab);
        cabDecalFacing_[slot] = render::FlatFacing::cabDecals(icons_[dept], lights_, cab);
        auto& bounds = cabBounds_[slot];
        bounds = render::emptyBounds();
        add(bounds, cab_, cab);
        add(bounds, icons_[dept], cab);
        // The normalized cab axes move either door at most 3.5 units.
        add(bounds, leftDoor_, cab, 3.5f);
        add(bounds, rightDoor_, cab, 3.5f);
        for (const auto& light : lights_) add(bounds, light, cab);
        for (int k = 0; k < 3; ++k) {
            if (bounds.lo[k] < landmark.lo[k]) landmark.lo[k] = bounds.lo[k];
            if (bounds.hi[k] > landmark.hi[k]) landmark.hi[k] = bounds.hi[k];
        }
    }
    auto sheet = [&](int bit, const render::Model& model) {
        const uint32_t mask = 1u << bit;
        if (!(testedSheets_ & mask)) {
            testedSheets_ |= mask;
            if (render::isFrontSheet(model)) frontSheets_ |= mask;
        }
        return (frontSheets_ & mask) != 0;
    };
    for (int j = block.firstFlat; j < block.firstFlat + block.numFlats && j < kMeasuredFlats; ++j) {
        const auto& flat = flats_[j];
        auto& bounds = flatBounds_[j];
        bounds = render::emptyBounds();
        const auto& wall = (office ? cogdoWalls_ : walls_)[flat.wall];
        const bool oneSided = sheet((office ? kWalls : 0) + flat.wall, wall) &&
                              (!flat.door || sheet(2 * kWalls, suitDoor_));
        measuredOffice_[j] = office;
        facing_[j] = oneSided ? render::FlatFacing::fromRows(flat.rows) : render::FlatFacing{};
        add(bounds, wall, flat.rows);
        if (flat.door) {
            float door[12];
            flatDoor(flat.rows, flat.doorStep, door);
            add(bounds, suitDoor_, door);
        }
    }
}

void CogBuildings::drawFlats(render::Renderer& renderer, const Block& block, bool office) const {
    if (office) renderer.setBaseTint(0.6f, 0.6f, 0.6f, 1.0f);
    for (int j = block.firstFlat; j < block.firstFlat + block.numFlats; ++j) {
        const auto& eye = renderer.eye();
        // Two distributed objects can briefly refer to one block during
        // a handover. Only use bounds measured for the skin being drawn.
        if (j < kMeasuredFlats && measuredOffice_[j] == office &&
            (facing_[j].behind(eye.x, eye.y, eye.z) || !renderer.inView(flatBounds_[j]))) continue;
        const Flat& flat = flats_[j];
        const auto& wall = (office ? cogdoWalls_ : walls_)[flat.wall];
        renderer.drawModel(const_cast<render::Model&>(wall), toMtx(flat.rows));
        if (flat.door) {
            float door[12];
            flatDoor(flat.rows, flat.doorStep, door);
            renderer.drawModel(const_cast<render::Model&>(suitDoor_), toMtx(door));
        }
    }
    if (office) renderer.setBaseTint(1, 1, 1, 1);
}

void CogBuildings::drawSign(render::Renderer& renderer, int slot, const C3D_Mtx& landmark) const {
    const unsigned first = hidden_[slot]->signBatch + 2u * hiddenDept_[slot];
    if (!signs_.loaded() || first + 1 >= signs_.numBatches()) return;
    const auto& eye = renderer.eye();
    if (signFacing_[slot].behind(eye.x, eye.y, eye.z)) return;
    // Both layers share the same placement, quantization and geometry.
    // Keep the baked order and the per-batch command reserve check.
    renderer.setOnlyBatch(first, 2);
    renderer.drawModel(const_cast<render::Model&>(signs_), landmark);
    renderer.setOnlyBatch(-1);
}

void CogBuildings::drawSuit(render::Renderer& renderer, const net::Client& client, int slot, uint32_t drawMs) const {
    const auto& b = client.cogBuildingSlot(visibleSlots_[slot]);
    const Block& bk = *hidden_[slot];
    const int dept = hiddenDept_[slot];
    auto draw = [&](const render::Model& m, const C3D_Mtx& mtx) {
        if (m.loaded()) renderer.drawModel(const_cast<render::Model&>(m), mtx);
    };
    // setupSuitBuilding: suit_landmark_<dept><level> (one model per department), its sign.
    const C3D_Mtx landmark = toMtx(bk.landmark);
    draw(landmarks_[dept], landmark);
    drawSign(renderer, slot, landmark);
    // loadElevator: the cab with the department icon and one light per floor. The
    // doors follow the exterior elevator's state.
    // Keep the silhouette and signs above. Only drop the inset elevator
    // when the whole assembly is clipped or beyond Old 60's fogged range.
    const auto& bounds = cabBounds_[slot];
    if (!renderer.inView(bounds) || !renderer.inDetailRange(bounds)) return;
    const C3D_Mtx& cab = cabPlacement_[slot];
    draw(cab_, cab);
    const auto& eye = renderer.eye();
    const bool showDecals = !cabDecalFacing_[slot].behind(eye.x, eye.y, eye.z);
    if (showDecals) draw(icons_[dept], cab);
    float open = 0.0f;
    int floor = -1;
    if (b.state == State::BecomingToon)
        open = doorProgress(int32_t(drawMs - b.stateStartMs) / 1000.0f, 2.0f);
    // An old skin waiting for its replacement keeps the cab shut.
    for (int n = 0; b.state == State::Suit && n < net::kMaxCogElevators; ++n) {
        const net::CogElevator& e = client.cogElevatorSlot(n);
        if (!e.active || e.buildingDoId != b.doId || cabSlot(client, e) != slot) continue;
        open = elevatorOpen(e.state, e.stateStartMs, drawMs);
        floor = e.floor;
        break;
    }
    for (int side = 0; side < 2; ++side) {
        C3D_Mtx door = cab;
        Mtx_Translate(&door, (side ? -1.0f : 1.0f) * 3.5f * (1.0f - open), 0, 0, true);
        draw(side ? rightDoor_ : leftDoor_, door);
    }
    if (showDecals) {
        float previous = 0;
        for (int i = 0; i < 5 && i < b.numFloors; ++i) {
            const float value = floorLight(i, floor, b.numFloors);
            if (value != previous) renderer.setBaseTint(value, value, value, 1);
            previous = value;
            draw(lights_[i], cab);
        }
    }
    renderer.setBaseTint(1, 1, 1, 1);
}
// setupCogdo: the field office (with elevatorB on its door) 15.463 along the suit origin and its
// "<title> Field Office" sign; libtoontown setup_cogdo_flat_building: a cogdo wall per Toon
// flat, suit_door if it had one. setToCogdo colour scales every piece 0.6 (the field office
// and its sign are baked with it).
void CogBuildings::drawCogdo(render::Renderer& renderer, int slot) const {
    const C3D_Mtx landmark = toMtx(hidden_[slot]->landmark);
    renderer.drawModel(const_cast<render::Model&>(cogdoShell_), landmark);
    drawSign(renderer, slot, landmark);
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
    if (zone == 0) return;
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
        const int slot = cabSlot(client, e);
        if (slot < 0) return false;
        cabRows(slot, rows);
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

bool CogBuildings::hasCountdown(const net::Client& client) const {
    if (!numBlocks_ && !numHq_ && !kart_.loaded()) return false;
    for (int n = 0; n < net::kMaxCogElevators; ++n) {
        const auto& e = client.cogElevatorSlot(n);
        if (e.active && !strcmp(e.state, "waitCountdown") && e.classId != dc::DistributedElevatorInt::kClassId &&
            (!e.buildingDoId || cabSlot(client, e) >= 0))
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
void CogBuildings::drawHqElevators(render::Renderer& renderer, const net::Client& client, uint32_t drawMs) const {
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
        const float open = elevatorOpen(found->state, found->stateStartMs, drawMs, h.openTime, h.closeTime);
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
