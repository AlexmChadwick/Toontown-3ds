#include "core/gpu_sync.h"
#include "world/suits.h"

#include "core/memory.h"
#include "world/suit_assets.h"

#include <algorithm> // cogdo: bounded external actor scale
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "core/log.h"
#include "core/nearest.h"
#include "ui/projection.h"
#include "world/file_ahead.h"
#include "world/suit_tables.h"

namespace tt::world {

namespace {

constexpr float kDegToRad = 3.14159265f / 180.0f;
constexpr float kNametagMaxDistance = 90.0f;
constexpr const char* kModelPath = "romfs:/baked/suit_placeholder.ttm";
constexpr const char* kGraphDir = "sdmc:/3ds/toontown3ds/data/zones/";
constexpr const char* kSuitDir = "sdmc:/3ds/toontown3ds/data/suit/";

// Department index in "clms" order: tint of the stand-in box and nametag colour (ABGR).
int deptIndex(char dept) {
    switch (dept) {
    case 'c': return 0;
    case 'l': return 1;
    case 'm': return 2;
    case 's': return 3;
    default: return 0;
    }
}
constexpr float kDeptTint[4][3] = {{0.85f, 0.30f, 0.30f}, {0.30f, 0.40f, 0.85f}, {0.30f, 0.75f, 0.45f}, {0.75f, 0.35f, 0.75f}};
constexpr u32 kDeptNameColor[4] = {0xFF3030B0, 0xFFB04030, 0xFF408020, 0xFF903090};

const SuitInfo* findType(const char* code) {
    for (const SuitInfo& s : kSuitTypes) {
        if (!strcmp(s.code, code)) return &s;
    }
    return nullptr;
}

float suitWidth(float height) { return 0.6f + 0.12f * height; }

// DistributedSuit enables its floor ray on these legs only (WalkToStreet, WalkFromStreet,
// FromSuitBuilding, ToSuitBuilding): plain Walk legs keep the DNA point heights.
bool raycastLeg(u8 type) {
    return type == kLegWalkToStreet || type == kLegWalkFromStreet || type == kLegFromSuitBuilding ||
           type == kLegToSuitBuilding;
}

} // namespace

bool SuitActors::init() {
    loadDepartments();
    if (!model_.load(kModelPath)) {
        TT_LOG("suits: no %s, cogs stay invisible", kModelPath);
        return false;
    }
    return true;
}

// departments.ttx: TTX1 with four tables (c, l, m, s) of three textures (blazer, sleeve, legs).
void SuitActors::loadDepartments() {
    char path[96];
    snprintf(path, sizeof(path), "%sdepartments.ttx", kSuitDir);
    FILE* f = fopen(path, "rb");
    if (!f) return;
    struct {
        char magic[4];
        u16 version, numTextures, counts[4];
        u32 mapOffset, texOffset, reserved[2];
    } h;
    static_assert(sizeof(h) == 32, "TTX1 header");
    u16 map[12];
    render::TexEntry entries[12];
    bool ok = fread(&h, sizeof(h), 1, f) == 1 && !memcmp(h.magic, "TTX1", 4) && h.version == 1 &&
              h.counts[0] == 3 && h.counts[1] == 3 && h.counts[2] == 3 && h.counts[3] == 3 && h.numTextures <= 12 &&
              fseek(f, h.mapOffset, SEEK_SET) == 0 && fread(map, 2, 12, f) == 12 && fseek(f, h.texOffset, SEEK_SET) == 0 &&
              fread(entries, sizeof(render::TexEntry), h.numTextures, f) == h.numTextures;
    for (int d = 0; ok && d < 4; d++) {
        for (int e = 0; ok && e < 3; e++) {
            const u16 t = map[d * 3 + e];
            ok = t < h.numTextures && render::loadTexture(f, entries[t], &deptTex_[d][e]);
        }
    }
    fclose(f);
    deptLoaded_ = ok;
    TT_LOG("suits: department pack %s", ok ? "loaded" : "missing or bad");
}

// Keep models and all their morph tracks on the same vertex layout, even in
// places that override the camera profile. Longest stem: suitC_skeleton_lose_full.
static void bodyStem(int b, char (&out)[32], bool lose = false) {
    snprintf(out, sizeof(out), "suit%c%s%s_%s", static_cast<char>('A' + b % 3),
             b >= 3 ? "_skeleton" : "", lose ? "_lose" : "", render::baseQuality().cogLod());
}

bool SuitActors::loadBody(int b) {
    if (b < 0 || b >= 6) return false;
    Body& body = bodies_[b];
    if (body.tried) return body.model.loaded();
    body.tried = true;
    char stem[32], path[96];
    bodyStem(b, stem);
    snprintf(path, sizeof(path), "%s%s.ttm", kSuitDir, stem);
    if (!assetBatch_.load(body.model, path)) return false;
    snprintf(path, sizeof(path), "%s%s_neutral.tta", kSuitDir, stem);
    assetBatch_.load(body.neutral, path);
    snprintf(path, sizeof(path), "%s%s_walk.tta", kSuitDir, stem);
    assetBatch_.load(body.walk, path);
    if (b >= 3) loadTies();
    return body.model.loaded();
}

// Suit.py generateCorporateTie for skeletons: skeleton_ties.ttx, one entry per department.
void SuitActors::loadTies() {
    if (tiesLoaded_) return;
    tiesLoaded_ = true;
    char path[96];
    snprintf(path, sizeof(path), "%sskeleton_ties.ttx", kSuitDir);
    FILE* f = fopen(path, "rb");
    if (!f) return;
    struct {
        char magic[4];
        u16 version, numTextures, counts[4];
        u32 mapOffset, texOffset, reserved[2];
    } h;
    static_assert(sizeof(h) == 32, "TTX1 header");
    u16 map[4];
    render::TexEntry entries[4];
    bool ok = fread(&h, sizeof(h), 1, f) == 1 && !memcmp(h.magic, "TTX1", 4) && h.version == 1 &&
              h.counts[0] == 1 && h.counts[1] == 1 && h.counts[2] == 1 && h.counts[3] == 1 && h.numTextures <= 4 &&
              fseek(f, h.mapOffset, SEEK_SET) == 0 && fread(map, 2, 4, f) == 4 && fseek(f, h.texOffset, SEEK_SET) == 0 &&
              fread(entries, sizeof(render::TexEntry), h.numTextures, f) == h.numTextures;
    for (int d = 0; ok && d < 4; d++) ok = map[d] < h.numTextures && render::loadTexture(f, entries[map[d]], &tieTex_[d]);
    fclose(f);
    if (!ok) memset(tieTex_, 0, sizeof(tieTex_));
    TT_LOG("suits: skeleton ties %s", ok ? "loaded" : "missing or bad");
}

SuitActors::Head* SuitActors::head(const char* code) {
    for (Head& h : heads_) {
        if (!h.tried || strcmp(h.code, code)) continue;
        h.usedMs = nowMs_;
        if (h.evicting) {
            if (assetBatch_.pending(&h.model)) return nullptr;
            h.evicting = false;
        }
        return h.model.loaded() ? &h : nullptr;
    }
    // A free slot, else the head no Cog has drawn for the longest (at least 1 s): one session
    // meets far more than a dozen head types (TTC's streets alone show twelve).
    Head* slot = nullptr;
    for (Head& h : heads_) {
        if (!h.tried) {
            slot = &h;
            break;
        }
        if (nowMs_ - h.usedMs >= 1000 && (!slot || h.usedMs < slot->usedMs)) slot = &h;
    }
    if (!slot) return nullptr; // every head drawn within the last second
    char path[96];
    snprintf(path, sizeof(path), "%shead_%s.ttm", kSuitDir, code);
    if (!assetBatch_.load(slot->model, path)) return nullptr;
    if (slot->tried) TT_LOG("suits: head cache full, %s replaces %s", code, slot->code);
    slot->evicting = slot->tried;
    slot->tried = true;
    slot->usedMs = nowMs_;
    snprintf(slot->code, sizeof(slot->code), "%s", code);
    return nullptr;
}

const render::Anim* SuitActors::battleClip(int b, const char* name) {
    if (!name || !*name || b < 0 || b >= 6) return nullptr;
    BattleClip* slot = nullptr;
    u32 oldest = 0;
    for (BattleClip& clip : battleClips_) {
        if (clip.body == b && !strcmp(clip.name, name)) {
            clip.usedMs = nowMs_;
            if (clip.replacing && assetBatch_.pending(&clip.anim)) return nullptr;
            clip.replacing = false;
            return clip.anim.loaded() ? &clip.anim : nullptr;
        }
        const u32 age = clip.body < 0 ? UINT32_MAX : nowMs_ - clip.usedMs;
        if (age >= 1000 && age > oldest) {
            slot = &clip;
            oldest = age;
        }
    }
    if (!slot) return nullptr; // all played in the last second
    char stem[32], path[112];
    bodyStem(b, stem);
    snprintf(path, sizeof(path), "%s%s_%s.tta", kSuitDir, stem, name);
    if (!assetBatch_.load(slot->anim, path)) return nullptr;
    slot->replacing = slot->body >= 0;
    slot->body = b;
    slot->usedMs = nowMs_;
    snprintf(slot->name, sizeof(slot->name), "%s", name);
    return nullptr;
}

bool SuitActors::loadLose(int b) {
    if (b < 0 || b >= 6) return false;
    Body& body = bodies_[b];
    // Background loader (a synchronous load here froze the battle movie ~0.3 s per body at
    // the moment the Cog died); overridePose requests it as soon as the Cog joins a fight.
    if (!body.loseTried) {
        body.loseTried = true;
        char stem[32], path[112];
        bodyStem(b, stem, true);
        snprintf(path, sizeof(path), "%s%s.ttm", kSuitDir, stem);
        assetBatch_.load(body.loseModel, path);
        snprintf(path, sizeof(path), "%s%s_lose.tta", kSuitDir, stem);
        assetBatch_.load(body.loseClip, path);
    }
    const bool ready = body.loseModel.loaded() && body.loseClip.loaded();
    if (ready && body.loseClip.numVertices() != body.loseModel.numVertices() && !body.loseBad) {
        body.loseBad = true;
        TT_LOG("suits: lose clip does not match the lose model for body %d", b);
    }
    return ready && !body.loseBad;
}

// actor transform * species scale * body morph; head at the body clip's attach matrix.
void SuitActors::drawReal(render::Renderer& renderer, const Actor& a, const C3D_Mtx& world) {
    const SuitAsset* info = a.type >= 0 ? findSuitAsset(kSuitTypes[a.type].code) : nullptr;
    const int b = info ? info->body - 'a' + (a.skelecog ? 3 : 0) : -1;
    Body& body = bodies_[b < 0 ? 0 : b];
    render::Tints tints;
    tints.setAll(1.0f, 1.0f, 1.0f);
    for (int i = 0; i < 4 && !a.skelecog; i++) tints.rgba[render::kTintLeg][i] = info ? info->hand[i] : 1.0f; // slot 4: hands
    const int d = deptIndex(a.dept);
    const C3D_Tex* slot[render::kTexSlotCount] = {nullptr, &deptTex_[d][0], &deptTex_[d][1], &deptTex_[d][2],
                                                  tieTex_[d].data ? &tieTex_[d] : nullptr};
    C3D_Mtx m = world;
    // Suit.makeSkeleton: getGeomNode().setScale(scale * 1.0173).
    const float scale = info->scale * (a.skelecog ? 1.0173f : 1.0f);
    Mtx_Scale(&m, scale, scale, scale);
    // Battle clips (world/battle.h kSuitAnim*) play once from clipStartMs and hold their last frame.
    const char* battleName = nullptr;
    switch (a.pose.anim) {
    case 10: battleName = "pie-small-react"; break;
    case 11: battleName = "squirt-small-react"; break;
    case 12: battleName = a.clipArg >= 0 && a.clipArg < 6 && info->attackClips[a.clipArg][0] ? info->attackClips[a.clipArg] : "throw-paper"; break;
    case 13: battleName = "lose"; break;
    case 14: battleName = "sidestep-left"; break;
    default: break;
    }
    // A defeated Cog plays 'lose' on its lose model (Suit.getLoseActor), never on the body.
    const bool losing = a.pose.anim == 13 && loadLose(b < 0 ? 0 : b);
    render::Model& model = losing ? body.loseModel : body.model;
    // Still streaming: hold the body's neutral pose rather than ask for a body 'lose' clip.
    const render::Anim* battle = losing ? &body.loseClip
                                 : battleName && a.pose.anim != 13 ? battleClip(b, battleName) : nullptr;
    const render::Anim& clip = battle ? *battle : a.pose.anim == kSuitWalk && body.walk.loaded() ? body.walk : body.neutral;
    float t = a.animTime;
    if (battle) {
        t = static_cast<s32>(nowMs_ - a.clipStartMs) / 1000.0f;
        const float last = (clip.numFrames() - 1) / clip.fps();
        t = t < 0 ? 0 : t > last ? last : t;
    }
    if (clip.loaded() && clip.numVertices() == model.numVertices()) {
        u32 fa, fb;
        float blend;
        render::sampleClip(clip, t, &fa, &fb, &blend);
        renderer.drawMorph(model, clip, fa, fb, blend, m, &tints, deptLoaded_ ? slot : nullptr);
        if (clip.hasAttach() && !a.skelecog) { // a skelecog has no head of its own
            if (Head* h = head(info->code)) {
                C3D_Mtx attach, hm;
                clip.attach(fa, fb, blend, &attach);
                Mtx_Multiply(&hm, &m, &attach);
                renderer.drawModel(h->model, hm);
            }
        }
    } else {
        renderer.drawModel(body.model, m, &tints, deptLoaded_ ? slot : nullptr);
    }
}

const char* disguiseCode(int index, const uint8_t types[4], const uint32_t parts[4], bool* rental) {
    *rental = false;
    if (index < 0 || index > 3) return nullptr;
    static const uint32_t kPartsPerSuitBitmasks[4] = {131071, 130175, 56447, 56411};
    if ((parts[index] & kPartsPerSuitBitmasks[index]) == kPartsPerSuitBitmasks[index] && types[index] < 8)
        return kSuitTypes[types[index] + 8 * index].code;
    *rental = true;
    static const char* const kRental[4] = {"f", "bf", "sc", "cc"};
    return kRental[index];
}

// rental.ttx (bake_suit.py rental): TTX1 with one table of three textures, slots as departments.ttx.
bool SuitActors::loadRental() {
    if (rentalTried_) return rentalLoaded_;
    rentalTried_ = true;
    char path[96];
    snprintf(path, sizeof(path), "%srental.ttx", kSuitDir);
    FILE* f = fopen(path, "rb");
    if (!f) {
        TT_LOG("suits: no rental.ttx, rental suits keep the Sellbot cloth");
        return false;
    }
    struct {
        char magic[4];
        u16 version, numTextures, counts[4];
        u32 mapOffset, texOffset, reserved[2];
    } h;
    static_assert(sizeof(h) == 32, "TTX1 header");
    u16 map[3];
    render::TexEntry entries[3];
    bool ok = fread(&h, sizeof(h), 1, f) == 1 && !memcmp(h.magic, "TTX1", 4) && h.version == 1 && h.counts[0] == 3 &&
              h.numTextures == 3 && fseek(f, h.mapOffset, SEEK_SET) == 0 && fread(map, 2, 3, f) == 3 &&
              fseek(f, h.texOffset, SEEK_SET) == 0 && fread(entries, sizeof(render::TexEntry), 3, f) == 3;
    int loaded = 0;
    for (; ok && loaded < 3; loaded++) ok = map[loaded] < 3 && render::loadTexture(f, entries[map[loaded]], &rentalTex_[loaded]);
    fclose(f);
    if (!ok) {
        for (int i = 0; i + 1 < loaded; i++) {
            tt::mem::LinearGuard g;
            C3D_TexDelete(&rentalTex_[i]);
        }
    }
    rentalLoaded_ = ok;
    TT_LOG("suits: rental pack %s", ok ? "loaded" : "bad");
    return ok;
}

bool SuitActors::drawDisguise(render::Renderer& renderer, const char* code, bool rental, const C3D_Mtx& world,
                              bool walk, float t, C3D_Mtx* head) {
    const SuitAsset* info = code ? findSuitAsset(code) : nullptr;
    const SuitInfo* type = code ? findType(code) : nullptr;
    if (!info || !type || !loadBody(info->body - 'a')) return false;
    Body& body = bodies_[info->body - 'a'];
    const render::Anim& clip = walk && body.walk.loaded() ? body.walk : body.neutral;
    if (!clip.loaded() || clip.numVertices() != body.model.numVertices() || !clip.hasAttach()) return false;
    const bool rentalCloth = rental && type->dept == 's' && loadRental();
    render::Tints tints;
    tints.setAll(1.0f, 1.0f, 1.0f);
    // The rental glove texture is a flat grey (mean 209 / 255) over the hand colour.
    const float glove = rentalCloth ? 209.0f / 255.0f : 1.0f;
    for (int i = 0; i < 4; i++) tints.rgba[render::kTintLeg][i] = info->hand[i] * (i < 3 ? glove : 1.0f);
    const int d = deptIndex(type->dept);
    const C3D_Tex* const* cloth = nullptr;
    const C3D_Tex* rentalSlots[3] = {&rentalTex_[0], &rentalTex_[1], &rentalTex_[2]};
    const C3D_Tex* deptSlots[3] = {&deptTex_[d][0], &deptTex_[d][1], &deptTex_[d][2]};
    if (rentalCloth) cloth = rentalSlots;
    else if (deptLoaded_) cloth = deptSlots;
    const C3D_Tex* slot[render::kTexSlotCount] = {};
    if (cloth) slot[1] = cloth[0], slot[2] = cloth[1], slot[3] = cloth[2];
    C3D_Mtx m = world;
    Mtx_Scale(&m, info->scale, info->scale, info->scale);
    u32 fa, fb;
    float blend;
    render::sampleClip(clip, t, &fa, &fb, &blend);
    renderer.drawMorph(body.model, clip, fa, fb, blend, m, &tints, cloth ? slot : nullptr);
    C3D_Mtx attach;
    clip.attach(fa, fb, blend, &attach);
    Mtx_Multiply(head, &m, &attach);
    Mtx_Scale(head, 1.0f / info->scale, 1.0f / info->scale, 1.0f / info->scale);
    return true;
}

void SuitActors::shutdown() {
    assetBatch_.clear();
    for (Actor& a : actors_) {
        a.legs.clear();
        a.active = false;
    }
    graph_.unload();
    graphBranch_ = 0;
    ::tt::gpu::frameSync();
    model_.unload();
    for (BattleClip& clip : battleClips_) {
        clip.anim.unload();
        clip.body = -1;
        clip.replacing = false;
    }
    for (Body& b : bodies_) {
        b.model.unload();
        b.neutral.unload();
        b.walk.unload();
        b.loseModel.unload();
        b.loseClip.unload();
        b.loseTried = b.loseBad = false;
        b.tried = false;
    }
    for (Head& h : heads_) {
        h.model.unload();
        h.tried = h.evicting = false;
    }
    if (deptLoaded_) {
        for (auto& d : deptTex_)
            for (C3D_Tex& t : d) {
                tt::mem::LinearGuard g;
                C3D_TexDelete(&t);
            }
    }
    deptLoaded_ = false;
    if (rentalLoaded_) {
        for (C3D_Tex& t : rentalTex_) {
            tt::mem::LinearGuard g;
            C3D_TexDelete(&t);
        }
    }
    rentalTried_ = rentalLoaded_ = false;
}

namespace {
// Hood/ZoneUtil: playgrounds are zone % 1000 < 100, streets hood + n * 100 (+ 1..99 per
// visgroup), interiors >= 500 (no suits indoors).
u32 streetBranch(u32 zoneId) {
    const u32 inHood = zoneId % 1000;
    return inHood >= 100 && inHood < 500 ? zoneId - zoneId % 100 : 0;
}

void graphPath(char* out, size_t n, u32 branch) {
    snprintf(out, n, "%s%lu.tsp", kGraphDir, static_cast<unsigned long>(branch));
}
} // namespace

void SuitActors::prefetch(u32 zoneId) const {
    const u32 branch = streetBranch(zoneId);
    if (!branch || branch == graphBranch_) return;
    char path[96];
    graphPath(path, sizeof(path), branch);
    file_ahead::request(path);
}

void SuitActors::setZone(u32 zoneId) {
    branch_ = streetBranch(zoneId);
    // Read the street's path graph behind the loading card, not on the
    // first Cog generate after arrival (an SD read inside a play frame).
    if (branch_) ensureGraph(branch_);
}

bool SuitActors::ensureGraph(u32 branch) {
    if (branch == 0) return false;
    if (graphBranch_ == branch) return graph_.loaded();
    // One street at a time: every cog of the old graph has gone with its interest.
    for (Actor& a : actors_) {
        a.legs.clear();
        a.needBuild = a.active;
    }
    graph_.unload();
    graphBranch_ = branch;
    char path[96];
    graphPath(path, sizeof(path), branch);
    // Read ahead during the departure movie when there was one (SuitGraph::load reads the same way).
    uint8_t* data = nullptr;
    size_t size = 0;
    graphFailed_ = !(file_ahead::readAll(path, data, size) && graph_.loadFromMemory(data, size));
    free(data);
    if (graphFailed_) TT_LOG("suitpath: bad or missing %s", path);
    if (!graphFailed_) {
        TT_LOG("suits: street %lu graph: %d points, %d edges, %d battle cells", static_cast<unsigned long>(branch),
               graph_.numPoints(), graph_.numEdges(), graph_.numCells());
    }
    return !graphFailed_;
}

float SuitActors::heightOf(const Actor& a) { return a.type >= 0 ? kSuitTypes[a.type].height : 5.0f; }

// DistributedSuit.setPathEndpoints: genPath + SuitBase.makeLegList.
void SuitActors::buildPath(Actor& a) {
    a.legs.clear();
    a.needBuild = false;
    if (a.pathMax == 0 || !graph_.loaded()) return; // maxPathLen 0: the suit has no path yet
    uint16_t path[kMaxSuitPathPoints];
    const int n = graph_.genPath(a.pathStart, a.pathEnd, a.pathMin, a.pathMax, path, kMaxSuitPathPoints);
    if (n < 2 || !a.legs.build(graph_, path, n)) {
        TT_LOG("suits: cog %lu: no path %u -> %u (min %u max %u)", static_cast<unsigned long>(a.doId),
               unsigned(a.pathStart), unsigned(a.pathEnd), unsigned(a.pathMin), unsigned(a.pathMax));
        return;
    }
    TT_LOG("suits: cog %lu: path %u -> %u: %d points, %d legs, %.1f s", static_cast<unsigned long>(a.doId),
           unsigned(a.pathStart), unsigned(a.pathEnd), n, a.legs.numLegs(), double(a.legs.duration()));
}

void SuitActors::refresh(Actor& a, const net::Suit& s, const net::Client& client, u32 nowMs) {
    // Identity: type, level and the nametag text.
    const SuitInfo* info = s.hasDna ? findType(s.name) : nullptr;
    a.type = info ? static_cast<int>(info - kSuitTypes) : -1;
    a.dept = info ? info->dept : s.dept;
    a.skelecog = s.skelecog != 0;
    if (info) {
        // TTLocalizer.SuitBaseNameWithLevel; makeSkeleton renames the cog "Skelecog".
        snprintf(a.label, sizeof(a.label), "%s Level %d", a.skelecog ? "Skelecog" : info->name,
                 info->baseLevel + s.levelDist + 1);
    } else {
        snprintf(a.label, sizeof(a.label), "Cog");
    }
    a.zone = s.zoneId;

    // Path: the planner's street (or the one the player is on) names the graph.
    u32 branch = client.suitPlannerZone(s.spDoId);
    if (branch == 0) branch = branch_;
    ensureGraph(branch);
    if (!a.haveEndpoints || s.pathStart != a.pathStart || s.pathEnd != a.pathEnd || s.pathMinLen != a.pathMin ||
        s.pathMaxLen != a.pathMax) {
        a.pathStart = s.pathStart;
        a.pathEnd = s.pathEnd;
        a.pathMin = s.pathMinLen;
        a.pathMax = s.pathMaxLen;
        a.haveEndpoints = true;
        a.needBuild = true;
    }
    if (a.needBuild) buildPath(a);
    a.posIndex = s.pathIndex;
    a.posMs = s.pathPosMs;

    if (s.pathState != a.state || a.mode == Mode::Hidden) enterState(a, s.pathState, nowMs);
}

// DistributedSuit.resumePath: the local path state machine.
void SuitActors::enterState(Actor& a, s8 state, u32 nowMs) {
    if (state == a.state && a.mode != Mode::Hidden) return;
    if (a.mode == Mode::Walk) evaluate(a, nowMs, nullptr); // the pose to freeze or fly away from
    const bool shown = a.poseValid && a.pose.visible;
    a.state = state;
    a.modeSinceMs = nowMs;
    switch (state) {
    case 1:
        a.mode = Mode::Walk;
        break;
    case 2:
    case 4:
        if (shown) {
            a.baseX = a.pose.x, a.baseY = a.pose.y, a.baseZ = a.pose.groundZ, a.baseH = a.pose.h;
            a.mode = state == 2 ? Mode::FlyAway : Mode::DanceFly;
        } else {
            a.mode = Mode::Hidden;
        }
        break;
    default: // 0 stop, 3 in battle (no-op upstream): stay where we are
        a.mode = shown ? Mode::Frozen : Mode::Hidden;
        break;
    }
}

void SuitActors::handleEvent(const net::Event& ev, const net::Client& client, u32 nowMs) {
    using net::EventType;
    if (ev.type == EventType::SuitGone) {
        for (Actor& a : actors_) {
            if (a.active && a.doId == ev.doId) {
                a.legs.clear();
                a.active = false;
            }
        }
        return;
    }
    if (ev.type == EventType::SuitPlannerUp) {
        // The planner arrived after its cogs: they may have used the wrong street.
        for (Actor& a : actors_) {
            if (!a.active) continue;
            const net::Suit* s = client.findSuit(a.doId);
            if (s && !s->tutorial) refresh(a, *s, client, nowMs); // ---- tutorial: world/tutorial.* walks it
        }
        return;
    }
    if (ev.type != EventType::SuitSpawn && ev.type != EventType::SuitUpdate) return;
    const net::Suit* s = client.findSuit(ev.doId);
    if (!s) return;
    // ---- tutorial ----
    // The tutorial Flunky has no path: world/tutorial.* walks DistributedTutorialSuit's loop
    // and poses it with setExternal.
    if (s->tutorial) return;
    // ---- end tutorial ----
    Actor* actor = nullptr;
    for (Actor& a : actors_) {
        if (a.active && a.doId == ev.doId) actor = &a;
    }
    if (!actor) {
        for (Actor& a : actors_) {
            if (!a.active && !actor) actor = &a;
        }
        if (!actor) return;
        actor->~Actor(); // (a leftover pose must not leak into the new cog)
        new (actor) Actor();
        actor->active = true;
        actor->doId = ev.doId;
    }
    refresh(*actor, *s, client, nowMs);
    evaluate(*actor, nowMs, nullptr);
}

// The cog's pose at nowMs. collision (may be null) lifts the door legs onto the floor.
void SuitActors::evaluate(Actor& a, u32 nowMs, const CollisionWorld* collision) {
    switch (a.mode) {
    case Mode::Hidden:
        a.pose.visible = false;
        a.poseValid = true;
        return;
    case Mode::Frozen:
    case Mode::External: // the level runtime sets the pose (setExternal)
        return; // pose stays
    case Mode::Walk: {
        if (a.legs.numLegs() > 0 && graph_.loaded()) {
            const int idx0 = a.posIndex < a.legs.numLegs() ? a.posIndex : a.legs.numLegs() - 1;
            const float elapsed = static_cast<s32>(nowMs - a.posMs) / 1000.0f + a.legs.startTime(idx0);
            const int idx = a.legs.legIndexAtTime(elapsed, a.legIndex);
            a.legIndex = idx;
            const SuitLeg& leg = a.legs.leg(idx);
            samplePose(graph_, leg, elapsed - leg.startTime, &a.pose);
            a.legType = leg.type;
            if (collision && a.pose.visible && raycastLeg(leg.type)) {
                bool found = false;
                const float g = collision->groundHeight(a.pose.x, a.pose.y, a.pose.z + 2.0f, &found, 10.0f);
                if (found) a.pose.z = a.pose.groundZ = g;
            }
        } else {
            // No path to replay (no graph, or the search failed): stand on the battle cell of
            // our zone (docs/design/combat.md section 3, "Fallback that keeps battles working").
            a.pose.visible = false;
            a.legType = kLegOff;
            for (int i = 0; graph_.loaded() && i < graph_.numCells(); i++) {
                const SuitCell& c = graph_.cell(i);
                if (c.zone != a.zone) continue;
                a.pose.x = c.x, a.pose.y = c.y, a.pose.z = a.pose.groundZ = c.z;
                a.pose.h = 0.0f;
                a.pose.alpha = 1.0f;
                a.pose.anim = kSuitNeutral;
                a.pose.visible = true;
                break;
            }
        }
        a.poseValid = true;
        return;
    }
    case Mode::FlyAway:
    case Mode::DanceFly: {
        float t = static_cast<s32>(nowMs - a.modeSinceMs) / 1000.0f;
        if (a.mode == Mode::DanceFly) t -= kSuitVictoryDance; // DanceThenFlyAway: victory dance first
        flyAwayPose(a.baseX, a.baseY, a.baseZ, a.baseH, t, &a.pose);
        a.poseValid = true;
        return;
    }
    }
}

void SuitActors::update(float dt, u32 nowMs, const CollisionWorld* collision) {
    nowMs_ = nowMs;
    for (Actor& a : actors_) {
        if (!a.active) continue;
        a.walkerCulled = false;
        a.animTime += dt;
        if (a.needBuild) buildPath(a);
        evaluate(a, nowMs, collision);
    }
}

void SuitActors::selectStreetWalkers(const render::Renderer& renderer, float playerX, float playerY, bool stereo) {
    const render::Quality& q = render::activeQuality();
    if (!branch_ || q.new3ds) return;

    // Leave four of the twelve head slots for the battle. Only ordinary path
    // walkers compete; battle poses are Frozen and scripted actors are External.
    int nearest[kMaxHeads - net::kBattleSuits];
    tt::nearestIndices(kMax, [&](int i) {
        Actor& a = actors_[i];
        if (!a.active || a.mode != Mode::Walk || !a.poseValid || !a.pose.visible || a.pose.alpha <= 0) return false;
        a.walkerCulled = true;
        if (stereo) return true; // shared list, let each eye cull individual meshes
        const float h = heightOf(a);
        return renderer.inView(FVec3_New(a.pose.x, a.pose.y, a.pose.z + h * 0.5f), h);
    }, [&](int i) {
        const SuitPose& p = actors_[i].pose;
        const float dx = p.x - playerX, dy = p.y - playerY;
        return dx * dx + dy * dy;
    }, q.drawDistance * q.drawDistance, nearest);
    for (int i : nearest)
        if (i >= 0) actors_[i].walkerCulled = false;
}

// Body, its neutral clip or the head still in the asset batch. The head is queued here, with the
// body, rather than after the body's first drawn frame (a headless frame followed).
bool SuitActors::assetsStreaming(int b, const char* headCode) {
    const Body& body = bodies_[b];
    if (assetBatch_.pending(&body.model) || assetBatch_.pending(&body.neutral)) return true;
    if (!headCode) return false;
    head(headCode);
    for (const Head& h : heads_)
        if (h.tried && !strcmp(h.code, headCode)) return assetBatch_.pending(&h.model);
    return false;
}

void SuitActors::draw(render::Renderer& renderer) {
    if (!model_.loaded()) return;
    C3D_Mtx m;
    for (Actor& a : actors_) {
        a.streaming = false;
        if (!a.active || a.walkerCulled || !a.poseValid || !a.pose.visible || a.pose.alpha <= 0.0f) continue;
        const SuitAsset* info = a.type >= 0 ? findSuitAsset(kSuitTypes[a.type].code) : nullptr;
        const int b = info ? info->body - 'a' + (a.skelecog ? 3 : 0) : -1;
        const bool bodyReady = info && loadBody(b);
        // A Cog whose parts are still streaming draws nothing (no shadow or nametag either) rather
        // than the coloured placeholder box; the box stays for parts that failed to load.
        if (info && (bodyReady || assetBatch_.pending(&bodies_[b].model)) &&
            assetsStreaming(b, a.skelecog ? nullptr : info->code)) {
            a.streaming = true;
            continue;
        }
        if (bodyReady) {
            Mtx_Identity(&m);
            Mtx_Translate(&m, a.pose.x, a.pose.y, a.pose.z, true);
            Mtx_RotateZ(&m, a.pose.h * kDegToRad, true);
            // ---- cogdo: model-space scale from CogdoMazeGameGlobals.SuitData ----
            const float s = a.externalScale * a.battleScale;
            Mtx_Scale(&m, s, s, s);
            // ---- end cogdo ----
            const float f = a.flash;
            renderer.setBaseTint(1.0f, 1.0f - f * 0.6f, 1.0f - f * 0.6f, 1.0f); // hit flash
            drawReal(renderer, a, m);
            continue;
        }
        const float h = heightOf(a), w = suitWidth(h);
        const float* tint = kDeptTint[deptIndex(a.dept)];
        const float f = a.flash;
        renderer.setBaseTint(tint[0] + (1.0f - tint[0]) * f, tint[1] * (1.0f - f), tint[2] * (1.0f - f), 1.0f);
        Mtx_Identity(&m);
        Mtx_Translate(&m, a.pose.x, a.pose.y, a.pose.z, true);
        Mtx_RotateZ(&m, a.pose.h * kDegToRad, true);
        const float s = a.externalScale * a.battleScale; // cogdo, boss battle entrance
        Mtx_Scale(&m, w * s, w * s, h * s);
        renderer.drawModel(model_, m);
    }
    renderer.setBaseTint(1.0f, 1.0f, 1.0f, 1.0f);
}

void SuitActors::addBalloons(ui::Balloons& balloons, const C3D_Mtx& proj, const C3D_Mtx& view) const {
    for (const Actor& a : actors_) {
        if (!a.active || a.walkerCulled || a.streaming || !a.poseValid || !a.pose.visible || a.pose.alpha < 0.5f) continue;
        // MovieUtil.createSuitDeathTrack hides the Cog (and its nametag) for its lose actor.
        if (a.pose.anim == 13) continue;
        float sx, sy, depth;
        // Avatar.py nametag height: the cog's height + 0.5.
        if (ui::projectToScreen(proj, view, a.pose.x, a.pose.y, a.pose.z + heightOf(a) + 0.5f, &sx, &sy, &depth) &&
            depth < kNametagMaxDistance) {
            balloons.addSpeaker(sx, sy, a.label, nullptr, 99.0f, depth, kDeptNameColor[deptIndex(a.dept)]);
        }
    }
}

int SuitActors::shadowPositions(float* xyzs, int maxOut) const {
    int n = 0;
    for (const Actor& a : actors_) {
        if (!a.active || a.walkerCulled || a.streaming || !a.poseValid || !a.pose.visible || n >= maxOut) continue;
        xyzs[4 * n] = a.pose.x;
        xyzs[4 * n + 1] = a.pose.y;
        xyzs[4 * n + 2] = a.pose.groundZ;
        xyzs[4 * n + 3] = suitWidth(heightOf(a)) * 0.9f;
        n++;
    }
    return n;
}

int SuitActors::count() const {
    int n = 0;
    for (const Actor& a : actors_) n += a.active && a.poseValid && a.pose.visible;
    return n;
}

u32 SuitActors::touching(float x, float y, float z) const {
    for (const Actor& a : actors_) {
        if (!a.active || !a.poseValid || !a.pose.visible || a.mode != Mode::Walk || a.legType != kLegWalk) continue;
        const float dx = a.pose.x - x, dy = a.pose.y - y;
        const float reach = kToonRadius + 1.0f; // tube radius ~1 (Suit.py collision tube) + toon sphere
        if (dx * dx + dy * dy < reach * reach && z > a.pose.z - 1.0f && z < a.pose.z + heightOf(a)) return a.doId;
    }
    return 0;
}

bool SuitActors::setExternal(u32 doId, const char* code, int levelDist, float x, float y, float z, float h,
                             bool walking, bool visible, bool skelecog, float externalScale) {
    Actor* actor = nullptr;
    for (Actor& a : actors_)
        if (a.active && a.doId == doId) actor = &a;
    if (!actor) {
        for (Actor& a : actors_)
            if (!a.active && !actor) actor = &a;
        if (!actor) return false;
        actor->~Actor();
        new (actor) Actor();
        actor->active = true;
        actor->doId = doId;
        actor->mode = Mode::External;
        const SuitInfo* info = findType(code);
        actor->type = info ? static_cast<int>(info - kSuitTypes) : -1;
        actor->dept = info ? info->dept : 'c';
        actor->skelecog = skelecog;
        if (info) snprintf(actor->label, sizeof(actor->label), "%s Level %d", skelecog ? "Skelecog" : info->name,
                           info->baseLevel + levelDist + 1);
        else snprintf(actor->label, sizeof(actor->label), "Cog");
    }
    actor->pose.x = x, actor->pose.y = y, actor->pose.z = actor->pose.groundZ = z, actor->pose.h = h;
    actor->externalScale = std::clamp(externalScale, 0.1f, 3.0f); // cogdo source scale
    actor->pose.alpha = 1.0f;
    actor->walkerCulled = false;
    actor->pose.visible = visible;
    actor->pose.anim = walking ? kSuitWalk : kSuitNeutral;
    actor->legType = walking ? kLegWalk : kLegOff;
    actor->poseValid = true;
    return true;
}

void SuitActors::removeExternal(u32 doId) {
    for (Actor& a : actors_)
        if (a.active && a.doId == doId && a.mode == Mode::External) a.active = false;
}

bool SuitActors::pose(u32 doId, float* x, float* y, float* z, float* h) const {
    for (const Actor& a : actors_) {
        if (!a.active || a.doId != doId || !a.poseValid) continue;
        *x = a.pose.x, *y = a.pose.y, *z = a.pose.z, *h = a.pose.h;
        return true;
    }
    return false;
}

void SuitActors::overridePose(u32 doId, float x, float y, float z, float h, bool hidden, float flash, u8 anim,
                              s8 clipArg, u32 clipStartMs, float battleScale) {
    for (Actor& a : actors_) {
        if (!a.active || a.doId != doId) continue;
        a.pose.x = x, a.pose.y = y, a.pose.z = a.pose.groundZ = z, a.pose.h = h;
        a.pose.visible = !hidden;
        a.pose.alpha = 1.0f;
        a.walkerCulled = false;
        a.poseValid = true;
        a.mode = Mode::Frozen; // the battle owns it now; a later setPathState resumes the walk
        a.flash = flash;
        a.pose.anim = anim;
        a.clipArg = clipArg;
        a.clipStartMs = clipStartMs;
        a.battleScale = battleScale;
        if (const SuitAsset* info = a.type >= 0 ? findSuitAsset(kSuitTypes[a.type].code) : nullptr)
            loadLose(info->body - 'a' + (a.skelecog ? 3 : 0)); // ready before the Cog is defeated
    }
}

void SuitActors::drawShowcase(render::Renderer& renderer, const char* code, float x, float y, float z, float h,
                              bool walk, float t) {
    Actor a;
    for (int i = 0; i < kNumSuitTypes; i++)
        if (!strcmp(kSuitTypes[i].code, code)) a.type = i, a.dept = kSuitTypes[i].dept;
    const SuitAsset* info = a.type >= 0 ? findSuitAsset(code) : nullptr;
    if (!info || !loadBody(info->body - 'a')) return;
    a.pose.anim = walk ? kSuitWalk : kSuitNeutral;
    a.animTime = t;
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, x, y, z, true);
    Mtx_RotateZ(&m, h * kDegToRad, true);
    drawReal(renderer, a, m);
}

void SuitActors::logState() const {
    for (const Actor& a : actors_) {
        if (!a.active) continue;
        TT_LOG("suits: %u mode %d state %d legs %d leg %d type %d valid %d vis %d at %.1f,%.1f,%.1f", unsigned(a.doId),
               int(a.mode), int(a.state), a.legs.numLegs(), a.legIndex, int(a.legType), int(a.poseValid),
               int(a.pose.visible), double(a.pose.x), double(a.pose.y), double(a.pose.z));
    }
}

bool SuitActors::firstPosition(float* x, float* y, float* z) const {
    for (const Actor& a : actors_) {
        if (!a.active || !a.poseValid || !a.pose.visible) continue;
        *x = a.pose.x, *y = a.pose.y, *z = a.pose.z;
        return true;
    }
    return false;
}

} // namespace tt::world
