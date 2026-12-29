// Toontown 3DS - Phase 1 client: TTC playground scene, controllable toon, bottom-screen UI.
#include "core/gpu_sync.h"
#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>
#include <malloc.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "audio/audio.h"
#include "audio/music_preview.h"
#include "core/autotest.h"
#include "core/boot_screen.h"
#include "core/crash.h"
#include "core/config.h"
#include "core/data_paths.h"
#include "core/load_profile.h"
#include "core/log.h"
#include "core/memory.h"
#include "core/profile.h"
#include "core/screenshot.h"
#include "game/front_end.h"
#include "render/ui_font.h"
#include "net/client.h"
#include "net/connection.h"
#include "net/net_platform.h"
#include "render/model.h"
#include "render/quality.h"
#include "render/renderer.h"
#include "render/ui.h"
#include "ui/balloons.h"
#include "ui/hud.h"
#include "ui/top_overlay.h"
#include "ui/sos_tables.h"
#include "ui/map_view.h"
#include "ui/projection.h"
#include "ui/speedchat_data.h"
#include "ui/zone_load_screen.h"
#include "world/asset_loader.h"
#include "world/boat.h"
// ---- cogdo place runtime ----
#include "world/cogdo_runtime.h"
// ---- end cogdo ----
#include "world/boss_battle.h"
#include "world/cchar.h"
#include "world/cog_buildings.h"
#include "world/cog_interior.h"
#include "world/level.h"
#include "world/estate.h"
#include "world/pets.h"
// ---- clerks: compose the existing kart geometry from authoritative DNA ----
#include "world/clerk_kart_preview.h"
// ---- end clerks ----
#include "world/racing.h"
#include "world/racing_autotest.h" // ---- racing2 ----
#include "world/suits.h"
#include "world/suit_tables.h"
#include "game/minigame_session.h"
#include "quest/quest_talk.h"
#include "world/battle.h"
#include "world/battle_fx.h"
#include "world/trolley.h"
#include "world/waterfall.h"
#include "world/anim_props.h"
#include "world/gs_blimp.h"
#include "world/gs_leaderboard.h"
#include "world/cashbot_trains.h"
#include "world/br_snow.h"
#include "world/butterflies.h"
#include "world/dg_flower.h"
#include "world/sky.h"
#include "world/fishing.h"
#include "world/golf.h"
#include "world/place.h"
#include "world/place_handoff.h"
#include "net/pose_broadcast.h"
#include "world/player.h"
#include "world/remote_toons.h"
#include "world/shadow.h"
#include "world/toon_avatar.h"
#include "world/toon_cache.h"
#include "world/toon_dna.h"
#include "game/name_tables.h"
#include "world/toon_dna_tables.h"
#include "world/transition.h"
// ---- tutorial ----
#include "world/tutorial.h"
#include "world/tutorial_reward.h"
#include "world/tutorial_char.h"
#include "ui/lesson_atlas.h"
#include "ui/tutorial_art.h"

namespace {
// DistributedTutorialSuit.enterWalk: makePathTrack over these points at 4.5 units/s, looped. Each
// leg first turns the cog (headsUp) towards its end point, then lerps there.
constexpr float kFlunkyPath[][2] = {{55, 15}, {55, 25}, {25, 25}, {25, 15}, {55, 15}};
constexpr float kFlunkyZ = -0.5f;
constexpr float kFlunkySpeed = 4.5f;
constexpr float kFlunkyReach = 2.4f; // the suit's battle tube plus the toon's sphere (SuitActors::touching)
constexpr int kFlunkyLegs = int(sizeof(kFlunkyPath) / sizeof(kFlunkyPath[0])) - 1;

void flunkyPose(float seconds, float* x, float* y, float* h) {
    float loop = 0.0f;
    for (int i = 0; i < kFlunkyLegs; ++i) {
        loop += hypotf(kFlunkyPath[i + 1][0] - kFlunkyPath[i][0], kFlunkyPath[i + 1][1] - kFlunkyPath[i][1]);
    }
    float d = fmodf(seconds * kFlunkySpeed, loop);
    for (int i = 0; i < kFlunkyLegs; ++i) {
        const float dx = kFlunkyPath[i + 1][0] - kFlunkyPath[i][0];
        const float dy = kFlunkyPath[i + 1][1] - kFlunkyPath[i][1];
        const float len = hypotf(dx, dy);
        if (d <= len || i == kFlunkyLegs - 1) {
            const float u = len > 0.0f ? fminf(d / len, 1.0f) : 0.0f;
            *x = kFlunkyPath[i][0] + dx * u;
            *y = kFlunkyPath[i][1] + dy * u;
            *h = atan2f(-dx, dy) * 180.0f / 3.14159265f; // Panda heading: 0 faces +Y
            return;
        }
        d -= len;
    }
}
} // namespace
// ---- end tutorial ----
#include "world/zone_actors.h"
// [interior life]
#include "world/interior_life.h"
#include "world/trophy_frames.h"
#include "world/water.h"
// [end interior life]

namespace {

// Scenes that own the toon (water checks pause while one runs).
bool featureBusyForWater(bool fishing, bool trolley, bool minigame, bool transition) {
    return fishing || trolley || minigame || transition;
}

using tt::render::Model;

// Street visgroup changes from tt::world::Zone, applied to the network once in zone.
struct StreetCell {
    bool pending = false;
    uint16_t cell = 0;
    uint16_t zones[64] = {};
    int count = 0;
};
StreetCell gStreetCell;
void onStreetCell(void*, uint16_t cell, const uint16_t* zones, int count) {
    gStreetCell.pending = true;
    gStreetCell.cell = cell;
    gStreetCell.count = count < 64 ? count : 64;
    for (int i = 0; i < gStreetCell.count; i++) gStreetCell.zones[i] = zones[i];
}

// APT lifecycle (HOME menu, sleep): keep the log on the SD card and remember that the
// console slept, because sockets do not survive sleep on hardware.
volatile bool gWokeFromSleep = false;
std::atomic<bool> gPacingInterrupted{false};
aptHookCookie gAptCookie;
// citro3d stops counting VBlanks on SUSPEND and resumes only on RESTORE; HOME -> Close goes
// SUSPEND -> EXIT with no RESTORE, so every C3D_FrameSync after that would hang (see
// core/gpu_sync.h). Track it so the exit path skips those waits.
void onApt(APT_HookType hook, void*) {
    if (hook == APTHOOK_ONSUSPEND) tt::gpu::setVblankLive(false);
    if (hook == APTHOOK_ONRESTORE) tt::gpu::setVblankLive(true);
    if (hook == APTHOOK_ONEXIT) {
        tt::gpu::setVblankLive(false);
        TT_LOG("apt: exit requested (HOME Close / power), shutting down");
    }
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP || hook == APTHOOK_ONEXIT) tt::log::flush();
    if (hook == APTHOOK_ONWAKEUP) gWokeFromSleep = true;
    if (hook == APTHOOK_ONWAKEUP || hook == APTHOOK_ONRESTORE)
        gPacingInterrupted.store(true, std::memory_order_relaxed);
}

struct Prop {
    Model* model;
    float x, y, z, headingDeg;
};

constexpr float kDegToRad = 3.14159265f / 180.0f;
constexpr float kViewFovYDeg = 55.0f; // near autotest "view:" lens (Renderer FOV until 7311b93)
constexpr float kSpawnX = 0.0f, kSpawnY = -20.0f; // TTC ground is z=0 here (plaza is raised)
constexpr int kStressCols = 8;
constexpr int kMaxStressToons = 64;
constexpr u32 kStartZone = 2000; // ToontownGlobals.ToontownCentral
constexpr float kFadeSec = 0.4f;  // each half of a zone transition
constexpr float kHideToonCameraDistance = 2.5f;
constexpr float kShadowScale = 0.4f; // ShadowCaster.initializeDropShadow
constexpr float kShadowGray = 0.5f;  // globalDropShadowGrayLevel
constexpr int kMaxMapMarkers = 64;
constexpr float kStressSpacing = 4.0f;

void propMatrix(const Prop& p, C3D_Mtx* out) {
    Mtx_Identity(out);
    Mtx_Translate(out, p.x, p.y, p.z, true);
    Mtx_RotateZ(out, p.headingDeg * kDegToRad, true);
}

void applyToonColors(const tt::ui::State& s, tt::render::Tints& t) {
    using namespace tt::render;
    t.setAll(1.0f, 1.0f, 1.0f);
    auto set = [&](TintSlot slot, int color) {
        for (int i = 0; i < 3; i++) t.rgba[slot][i] = tt::ui::kToonColors[color][i];
    };
    set(kTintHead, s.bodyColor);
    set(kTintArm, s.bodyColor);
    set(kTintLeg, s.bodyColor);
    set(kTintShirt, s.shirtColor);
    set(kTintSleeve, s.shirtColor);
    set(kTintBottom, s.bottomColor);
    // kTintGlove stays white (ToonDNA requires gloveColor 0).
}

} // namespace

// The main thread's stack (libctru's weak default is 32 KB). main() alone keeps a 16 KB frame of
// subsystems, so 32 KB left callees too little: a startup crash (PC 0) after the polish merge.
extern "C" {
u32 __stacksize__ = 256 * 1024;
}

namespace {
// Main-thread work per frame. citro3d's processing time runs until the GPU queue drains, which in
// Azahar includes emulated GPU latency (100+ ms readings at 27 fps), so prefer the profiler's busy
// time (frame total minus the vblank wait).
float frameCpuMs() {
#if TT_PROFILE
    return tt::prof::busyAvgMs();
#else
    return C3D_GetProcessingTime();
#endif
}
} // namespace

// ---- tutorial ----
// QuestParser picks Minnie over Mickey (and the female text variants) for a girl Toon.
static bool localToonFemale(const tt::net::Client& net) {
    tt::world::ToonDna dna;
    return tt::world::parseNetString(net.avatarDna(), tt::net::kDnaSize, &dna) && dna.gender == tt::world::Gender::Female;
}
// ---- end tutorial ----

int main() {
    // Boot order: only what the first frame needs comes before it (gfx, RomFS, log, GPU, the UI
    // font); everything riskier runs behind the loading screen, one named stage at a time, so a
    // failure on real hardware is shown on screen and in log.txt instead of a black screen.
    gfxInitDefault();
    gfxSet3D(false); // the loading screen is 2D; the game turns stereo on when it starts drawing
    tt::crash::screensReady();
    const Result romfsRc = romfsInit();
    tt::log::init();
    tt::crash::installForThisThread(); // a CPU fault on the main thread is shown and logged
    tt::mem::linearLockInit();
    aptHook(&gAptCookie, onApt, nullptr);
    const tt::mem::HeapReport heapRep = tt::mem::heapReport();
    TT_LOG("boot: heaps %u KB + linear %u KB (commit free at start %u KB, %u retries)",
           static_cast<unsigned>(heapRep.heap / 1024), static_cast<unsigned>(heapRep.linear / 1024),
           static_cast<unsigned>(heapRep.remainingAtBoot / 1024), heapRep.allocFailures);

    bool isNew3ds = false;
    if (R_FAILED(APT_CheckNew3DS(&isNew3ds))) {
        isNew3ds = false;
        TT_LOG("boot: could not identify device, using Old 3DS settings");
    }
    // Keep the Old-compatible CIA header. Request the faster clock and L2 only
    // after a positive hardware check. A loader can decline the request.
    if (isNew3ds) {
        osSetSpeedupEnable(true);
        TT_LOG("boot: New 3DS CPU speedup and L2 requested");
    }
    const bool startHighRate = tt::config::highFrameRate();
    tt::render::setActiveQuality(isNew3ds, startHighRate);
    {
        const tt::render::Quality& q = tt::render::activeQuality();
        TT_LOG("render: %s profile far %.0f draw %.0f lod %.0f/%.0f must %.0f fog %.0f-%.0f cogs %s",
               q.new3ds ? "New 3DS" : "Old 3DS", double(q.farPlane), double(q.drawDistance), double(q.lodNear),
               double(q.lodKeep), double(q.lodMust), double(q.fogStart), double(q.fogEnd), q.cogLod());
    }
    TT_LOG("boot: %s, romfs %08lx", isNew3ds ? "New 3DS" : "Old 3DS", static_cast<unsigned long>(romfsRc));

    // 64 Toons can submit over 1,900 draws in stereo, exceeding 512 KiB.
    if (!C3D_Init(3 * C3D_DEFAULT_CMDBUF_SIZE)) {
        tt::crash::panic("Graphics could not start (C3D_Init)", "Not enough graphics memory.", nullptr);
    }
    C3D_FrameRate(60.0f); // The GPU wrapper selects one or two vblanks per frame.
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    tt::render::loadUiFont(); // before any panel parses text
    tt::boot::begin();
    tt::boot::stage("Starting up", 0.05f);
    // stage() and fatal paths flush explicitly. Batch the asset read logs
    // between milestones instead of forcing an SD write for each model.
    tt::log::setFlushEveryLine(false);
    if (R_FAILED(romfsRc)) {
        tt::boot::showFatal("The game files are missing.", "The built-in RomFS could not be opened.\nPlease reinstall toontown.cia with FBI.");
        return 1;
    }
    if (heapRep.heap < tt::mem::kMinHeap || heapRep.linear < tt::mem::kMinLinear) {
        char detail[160];
        snprintf(detail, sizeof(detail), "Got %u MB + %u MB, needs %u MB + %u MB.\nClose other software (HOME > Close)\nand try again.",
                 static_cast<unsigned>(heapRep.heap >> 20), static_cast<unsigned>(heapRep.linear >> 20),
                 static_cast<unsigned>(tt::mem::kMinHeap >> 20), static_cast<unsigned>(tt::mem::kMinLinear >> 20));
        tt::boot::showFatal("Not enough memory to start.", detail);
        return 1;
    }

    const bool bundled = tt::data::init();
    TT_LOG("boot: game data %s", bundled ? "bundled" : "development");
    if (heapRep.heap >= tt::mem::kHeapBudget) {
        tt::boot::stage("Packing the trolley", 0.10f);
        const u64 start = osGetTime();
        const size_t cached = tt::data::preloadTravel();
        TT_LOG("boot: travel cache %lu bytes in %lu ms", (unsigned long)cached, (unsigned long)(osGetTime() - start));
    }
    tt::boot::stage("Tuning up the sound", 0.12f);
    if (FILE* t = fopen("sdmc:/3ds/toontown3ds/panic_test", "r")) { // test runs: prove the panic screen
        fclose(t);
        svcBreak(USERBREAK_PANIC);
    }
    // Audio: silent (not fatal) if the DSP is unavailable, e.g. no sdmc:/3ds/dspfirm.cdc on hardware.
    tt::audio::init();
    if (bundled && heapRep.heap >= tt::mem::kHeapBudget) tt::audio::preloadBattleOpening();
    // Playground music per hood (toontown/safezone/*SafeZoneLoader.py musicFile): TTC is in
    // RomFS, the others on the SD set (tools/pipeline/bake_hoods.py).
    auto musicPath = [](char (&path)[80], u32 zone, tt::world::PlaceKind kind) {
        const unsigned long hood = tt::world::hoodOf(zone);
        if (kind != tt::world::PlaceKind::Playground) {
            snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/audio/%s_%lu.tsnd",
                     kind == tt::world::PlaceKind::Interior ? "in" : "st", hood);
        } else if (hood == 2000) {
            snprintf(path, sizeof(path), "romfs:/baked/audio/ttc_nbrhood.tsnd");
        } else {
            snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/data/audio/%lu.tsnd", hood);
        }
    };
    auto changesTrack = [](u32 from, u32 to) {
        return tt::world::hoodOf(from) != tt::world::hoodOf(to) ||
               tt::world::placeKind(from) != tt::world::placeKind(to);
    };
    auto playHoodMusic = [&](u32 zone) {
        char path[80];
        musicPath(path, zone, tt::world::PlaceKind::Playground);
        tt::audio::stopMusic(300);
        tt::audio::playMusic(path, true, 300);
    };
    // Streets play the hood's town music (TownLoader.musicFile), interiors its activity
    // music (activityMusicFile); docs/design/audio.md. Falls back to the playground track.
    auto playPlaceMusic = [&](u32 zone) {
        const tt::world::PlaceKind kind = tt::world::placeKind(zone);
        if (kind == tt::world::PlaceKind::Playground) {
            playHoodMusic(zone);
            return;
        }
        char path[80];
        musicPath(path, zone, kind);
        if (!tt::audio::musicPrepared(path)) {
            FILE* f = fopen(path, "rb");
            if (!f && kind == tt::world::PlaceKind::Interior) { // DG's interiors share the street track
                musicPath(path, zone, tt::world::PlaceKind::Street);
                f = fopen(path, "rb");
            }
            if (!f) {
                playHoodMusic(zone);
                return;
            }
            fclose(f);
        }
        tt::audio::stopMusic(300);
        tt::audio::playMusic(path, true, 300);
    };
    // Playground ambience: random one-shots (birds, gulls, wind) from *SafeZoneLoader.
    tt::audio::SfxId ambient[4] = {tt::audio::kInvalidSfx, tt::audio::kInvalidSfx, tt::audio::kInvalidSfx,
                                   tt::audio::kInvalidSfx};
    int numAmbient = 0;
    float ambientTimer = 6.0f;
    auto loadAmbient = [&](u32 zone, tt::world::PlaygroundSounds* sounds = nullptr) {
        for (int i = 0; i < numAmbient; i++) tt::audio::freeSfx(ambient[i]);
        numAmbient = 0;
        if (tt::world::placeKind(zone) != tt::world::PlaceKind::Playground) return;
        const auto list = tt::world::PlaygroundSounds::ambient(zone);
        for (int i = 0; i < list.count; i++) {
            const auto id = tt::audio::loadSfx(list.paths[i], sounds ? &sounds->outside[i] : nullptr);
            if (id != tt::audio::kInvalidSfx) ambient[numAmbient++] = id;
        }
    };
    loadAmbient(2000);
    const tt::audio::SfxId sfxDecompress = tt::audio::loadSfx("sdmc:/3ds/toontown3ds/data/audio/toon_decompress.tsnd");
    float squishAge = -1.0f; // Toon.enterSquish / stunToon after a factory stomper (world/level.*)
    float zapStunAge = -1.0f; // stunToon after a goon's zap
    const tt::audio::SfxId sfxChatOpen = tt::audio::loadSfx("romfs:/baked/audio/sc_open.tsnd");
    const tt::audio::SfxId sfxWalk = tt::audio::loadSfx("romfs:/baked/audio/footstep_walk.tsnd");
    const tt::audio::SfxId sfxRun = tt::audio::loadSfx("romfs:/baked/audio/footstep_run.tsnd");
    const tt::audio::SfxId sfxClick = tt::audio::loadSfx("romfs:/baked/audio/gui_click.tsnd");
    tt::audio::VoiceHandle footsteps = tt::audio::kNoVoice;
    tt::world::ToonAnim footstepAnim = tt::world::kAnimNeutral;

    C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    tt::boot::stage("Painting the scenery", 0.25f);
    tt::render::Renderer renderer;
    tt::ui::Ui ui;
    if (!renderer.init() || !ui.init()) {
        tt::boot::showFatal("Graphics could not start.", "The 3D renderer failed to set up.\nDetails are in sdmc:/3ds/toontown3ds/log.txt");
        return 1;
    }

    tt::boot::stage("Building Toontown Central", 0.4f);
    // Toontown Central playground assembled from DNA (tools/pipeline/bake_zone.py).
    // The zone we're in (starts in the Toontown Central playground).
    static tt::world::Place place;
    place.load(kStartZone);
    tt::world::Player player;
    player.setCollision(&place.collision());
    player.setCameraHeight(tt::world::toonHeight(tt::world::defaultToonDna()));
    player.reset(kSpawnX, kSpawnY, 0.0f, 0.0f);
    // Let the zone reader work during setup instead of starting at the
    // first movement tick with no ground or scenery resident.
    place.setCamera(player.cameraEye(), player.cameraTarget(), renderer.fovY());
    place.beginStreaming(player.x(), player.y(), player.z(), onStreetCell, nullptr);
    // These synchronous reads otherwise land on the first playable frame.
    static tt::world::Sky sky;
    sky.setZone(kStartZone, false);
    ui.setMapZone(kStartZone);

    tt::boot::stage("Dressing up the toons", 0.6f);
    // Toon parts/clothing shared by every toon (SD set, RomFS boot set fallback).
    static tt::world::ToonCache toonCache;
    if (!toonCache.init(heapRep.heap >= tt::mem::kHeapBudget)) {
        tt::boot::showFatal("Not enough memory for toons.", "The toon cache could not be allocated.");
        return 1;
    }
    tt::world::AssetLoader::init(); // background .ttm/.tta loads (classic characters, boat)
    if (!toonCache.initFallback()) TT_LOG("boot: default toon failed to load");
    // Local toon: default dog until the server tells us our real DNA.
    static tt::world::ToonLook localLook;
    toonCache.acquire(tt::world::defaultToonDna(), tt::world::ToonLod::High, &localLook);
    bool localLookFromServer = false;
    tt::world::ToonAvatar localToon;
    toonCache.reserveLocalStream(&localToon);
    localToon.setLook(&localLook, &toonCache.fallback());
    tt::ui::TailorPanel& tailor = ui.tailor();
    tailor.setPreview(&toonCache, &localLook);
    static tt::world::RemoteToons remoteToons;
    remoteToons.init(&toonCache);
    // NPCs and treasures of the playground (anchors from the zone's .pts sidecar).
    tt::boot::stage("Waking up the neighbors", 0.75f);
    static tt::world::ZoneActors zoneActors;
    zoneActors.init(&toonCache, place);
    // Mickey and friends (DistributedCCharBase), walking their playground's graph.
    static tt::world::CCharActors cchars;
    static tt::world::BoatActor boat; // Donald's Dock ship (DistributedBoat) with Donald aboard
    cchars.setZone(kStartZone);
    // Fishing spots at the playground ponds (docs/design/fishing.md).
    static tt::world::Fishing fishing;
    cchars.setBoat(&boat);
    remoteToons.setBoat(&boat);
    // Cogs walking the street's suit paths (DistributedSuit); a box stands in for the model.
    static tt::world::SuitActors suits;
    suits.init();
    suits.setZone(kStartZone);
    tt::world::ToonAvatar::disguiseSuits = &suits; // Cog-suit disguises draw their bodies here
    // [interior life]
    static tt::world::InteriorLife interiorLife;
    interiorLife.init();
    // [end interior life]
    static tt::world::TrophyFrames trophies; // rescued buildings' trophy frames (setSavedBy)
    trophies.init(&toonCache);
    Model dropShadow; // otp/avatar/ShadowCaster.py: drop_shadow at scale 0.4, black, gray level 0.5
    dropShadow.load("romfs:/baked/drop_shadow.ttm");
    u32 lastExitZone = 0;
    tt::world::ToonAnim loggedAnim = tt::world::kAnimNeutral;
    // Place transitions: tunnels, building doors, teleports, and death.
    tt::world::Transition transition;
    transition.init();
    unsigned hoodsAvailable = 0;
    for (int i = 0; i < tt::ui::kNumTeleportHoods; i++) {
        if (tt::world::Place::available(tt::ui::kTeleportHoods[i])) hoodsAvailable |= 1u << i;
    }       // exit trigger we're standing in (toast/zone change once per entry)
    const char* toast = nullptr;
    float toastAge = 99.0f;
    // Match the HUD's cached text, including a full sender and Whisper.
    char toastBuf[160];
    static_assert(sizeof(toastBuf) >= tt::net::kWhisperTextLen + tt::net::kNameLen + sizeof(" whispers: "));
    char infoTimeBuf[24]; // the info panel's "Time: N" line (trolley, Cog elevator)
    const tt::audio::SfxId sfxTreasure = tt::audio::loadSfx("romfs:/baked/audio/treasure_grab.tsnd");
    u32 grabRequested = 0;
    u32 lastTouchedTreasure = 0;
    // Gag shop (docs/design/shop.md): walking into a clerk's tube sends avatarEnter once per contact.
    tt::ui::ShopPanel& shop = ui.shop();
    // ---- clerks: service panels share the existing bottom-screen lifecycle ----
    tt::ui::ServiceClerkPanel &serviceClerks = ui.serviceClerks();
    u32 lastTouchedServiceClerk = 0;
    static tt::world::ClerkKartPreview clerkKartPreview;
    // ---- end clerks ----
    u32 lastTouchedClerk = 0;
    u32 lastTouchedTailor = 0;
    u32 lastTouchedQuestNpc = 0;
    // Talking to quest-giving NPC toons (ToonTasks; quest/quest_talk.*, ui/quest_panel.*).
    static tt::quest::Talk talk;
    // ---- tutorial ----
    static tt::world::TutorialFlow tutorial;
    static tt::world::TutorialChar tutorialChar; // tutorial_mickey's Mickey / Minnie
    static u32 tutorialSpeaker = 0; // the NPC saying the running QuestScript's lines (0 = Tom's room)
    static bool tutorialSaidSpeedChat = false;
    static bool tutorialBlockerPlayed = false; // Flippy's movie ran on this street visit
    static u32 lastTouchedBlocker = 0, blockerZone = 0;
    // ---- end tutorial ----
    tt::ui::Hud hud;
    hud.init();
    tt::boot::stage("Almost there!", 0.9f);

    // Multiplayer: Open Toontown server from sdmc:/3ds/toontown3ds/server.txt.
    const tt::config::Settings settings = tt::config::load();
    static tt::net::Connection netConn;
    static tt::net::Client net;
    // Platform badges: we report N3DS unless platform.txt / platform= overrides it (debug).
    if (settings.platform[0]) {
        const uint8_t p = tt::net::platformFromName(settings.platform);
        TT_LOG("platform: override '%s' -> %s", settings.platform, tt::net::platformName(p));
        net.setOwnPlatform(p);
    }
    bool netStarted = false;
    bool netConnReady = false;
    // Starts the client; manual = the front end picks/creates the toon.
    auto startNet = [&](bool manual) {
        if (netStarted) return net.connect() || net.inZone();
        if (!netConnReady) netConnReady = netConn.init();
        if (!netConnReady) return false;
        tt::net::ClientConfig cfg;
        cfg.host = settings.host;
        cfg.port = static_cast<uint16_t>(settings.port);
        cfg.playToken = settings.token;
        cfg.manualAvatar = manual;
        cfg.badges = settings.badges;
        cfg.groups = settings.groups;
        netStarted = net.start(netConn, cfg);
        return netStarted;
    };
    tt::net::PoseBroadcast motion;
    bool boatRider = false;
    const char* sentState = nullptr;
    static tt::world::ToonAvatar stressToons[kMaxStressToons];
    for (int i = 0; i < kMaxStressToons; i++) {
        stressToons[i].setLook(&localLook, &toonCache.fallback());
        stressToons[i].play(static_cast<tt::world::ToonAnim>(i % tt::world::kAnimCount), 1.0f);
        stressToons[i].update(i * 0.37f); // desynchronize
    }

    // Map markers: built from each zone's baked anchors when the zone changes (ui/map_view.h).
    tt::ui::MapMarker placeMarkerList[kMaxMapMarkers];
    int numPlaceMarkers = 0;
    // The last playground / street the Map showed (its minimap file, markers and where we stood).
    u32 mapOutsideFile = 0;
    float mapOutsideX = 0, mapOutsideY = 0, mapOutsideH = 0, mapOutsideMin[2] = {}, mapOutsideMax[2] = {};
    tt::ui::MapMarker mapOutsideMarkers[kMaxMapMarkers];
    int mapOutsideCount = 0;
    u32 placeMarkersZone = 0;

    fishing.init(&player, &net);
    // Street cog battles (world/battle.*, docs/design/combat.md); the panel is ui/battle_panel.*.
    static tt::world::Battle battle;
    static tt::world::BattleFx battleFx;
    battleFx.init();
    battle.setFx(&battleFx);
    struct FxToons { const tt::net::Client* net; const tt::world::ToonAvatar* local; const tt::world::RemoteToons* remote; };
    static FxToons fxToons{&net, &localToon, &remoteToons};
    battleFx.setToonLookup([](void* user, uint32_t doId) -> const tt::world::ToonAvatar* {
        const FxToons& t = *static_cast<FxToons*>(user);
        return doId == t.net->avatarId() ? t.local : t.remote->avatar(doId);
    }, &fxToons);
    static tt::world::ToonClipSet battleClips; // the local toon's battle clips, loaded per fight
    // The playground trolley and the minigame it leads to (docs/design/trolley.md).
    static tt::world::TrolleyRide trolley;
    static tt::world::Waterfall waterfall;
    static tt::world::AnimProps animProps; // looping street props, TTC HQ periscope / telescope
    static tt::world::GsBlimp gsBlimp;
    static tt::world::GsLeaderBoards gsBoards;
    static tt::world::CashbotTrains cashbotTrains;
    static tt::world::BrSnow brSnow;
    gsBoards.init();
    static tt::world::Butterflies butterflies;
    static tt::world::DGFlower dgFlower;
    static tt::world::Water water; // swimming in Donald's Dock / Acorn Acres (world/water.*)
    trolley.setZone(kStartZone);
    waterfall.setZone(kStartZone);
    animProps.setZone(kStartZone);
    gsBlimp.setZone(kStartZone);
    gsBoards.setZone(kStartZone);
    cashbotTrains.setZone(kStartZone);
    brSnow.setZone(kStartZone);
    butterflies.setZone(kStartZone);
    dgFlower.setZone(kStartZone);
    static tt::game::MinigameSession minigame;
    static tt::world::GolfSession golf;
    static tt::world::CogBuildings cogBuildings;
    static tt::world::CogInterior cogInterior;
    static tt::world::Level level; // facility levels: the Sellbot factory (world/level.*)
    static tt::world::Estate estate;
    static tt::world::Pets pets;
    static tt::world::Racing racing;
    cogBuildings.setZone(kStartZone);
    cogBuildings.syncAnchors(place);
    tt::world::BattleView battleView;
    tt::world::TutorialReward tutorialReward; // ---- tutorial ---- Movie.playTutorialReward
    bool tutorialRewardTom = false;
    fishing.setZone(place);
    // The per-zone systems follow whatever place is loaded. Transitions sync them on load; the
    // boss / cogdo / level exits load their return place directly (a sad Toon leaving the VP
    // reached Daisy Gardens with Sellbot's walk graphs: Daisy stood at 0,0,0).
    u32 systemsZone = place.zoneId();
    auto syncZoneSystems = [&](bool streamProps = false, tt::data::SnapshotBytes* exterior = nullptr) {
        const u32 zone = place.zoneId();
        const u32 assets = tt::world::assetZone(zone, place.kind() == tt::world::PlaceKind::Street);
        systemsZone = zone;
        if (streamProps && heapRep.heap >= tt::mem::kHeapBudget) transition.prepareHqDoors(place);
        cchars.setZone(zone);
        fishing.setZone(place);
        trolley.setZone(zone, &place.ridePreview());
        waterfall.setZone(zone);
        // Stage the pet shop and telescopes while the player is covered,
        // using the same reveal gate as the streets.
        animProps.setZone(assets, streamProps && place.kind() != tt::world::PlaceKind::Interior);
        gsBlimp.setZone(zone);
        gsBoards.setZone(zone);
        cashbotTrains.setZone(zone);
        brSnow.setZone(zone);
        // At 60 Hz, loading all six wing sets can exceed one frame even on New 3DS.
        // Spread the work under the card and finish any remainder before reveal.
        butterflies.setZone(zone, streamProps && tt::gpu::highFrameRate());
        dgFlower.setZone(zone);
        cogBuildings.setZone(assets, exterior);
        cogBuildings.syncAnchors(place);
        suits.setZone(zone);
    };
    // ---- tutorial ----
    // enterTutorial already moved our Astron interest to the dynamic shop zone.  Load its
    // canonical bake before that interest generates Tutorial Tom and the interior objects.
    auto loadTutorialPlace = [&](u32 networkZone) {
        const u32 canonical = net.tutorialZones().toCanonical(networkZone);
        if (!tt::world::TutorialZones::isTutorialPlace(canonical) || place.zoneId() == canonical) return;
        tt::gpu::fenceForZoneLoad();
        if (!place.load(canonical)) {
            TT_LOG("tutorial: missing bake for canonical zone %lu", static_cast<unsigned long>(canonical));
            return;
        }
        cchars.setZone(canonical);
        fishing.setZone(place);
        suits.setZone(canonical);
        systemsZone = canonical; // the tutorial keeps its own subset
        float x, y, z, h;
        place.arrival(0, &x, &y, &z, &h);
        player.setCollision(&place.collision());
        player.reset(x, y, z, h);
        TT_LOG("tutorial: loaded canonical zone %lu for server zone %lu", static_cast<unsigned long>(canonical),
               static_cast<unsigned long>(networkZone));
    };
    // ---- end tutorial ----
    tt::ui::State uiState;
    uiState.highFrameRate = startHighRate;
    tt::gpu::setHighFrameRate(uiState.highFrameRate);
    tt::gpu::takeFramePacing();
    TT_LOG("display: %d fps target", uiState.highFrameRate ? 60 : 30);
    tt::ui::Balloons balloons;
    balloons.init();
    const char* myPhrase = nullptr;
    float myPhraseAge = 99.0f;
    int pendingSpeech = -1;
    // A MY TASKS phrase waiting for the net block (static: main()'s frame is kept small).
    static tt::ui::ChatMenu::TaskPhrase pendingTask;
    static char myTaskPhrase[tt::quest::kScLen];
    bool hasPendingTask = false;
    tt::render::Tints tints;
    bool stereoActive = false;

    tt::autotest::Runner autotest;
    const bool profileRun = autotest.begin();
    const char* shotName = nullptr;
    enum class ZonePhase : u8 { Idle, PrepareCard, Cover, Streaming };
    ZonePhase zonePhase = ZonePhase::Idle;
    tt::world::PlaceHandoff handoff;
    // Keep the latest snapshot. Closing a small SD file at the instant the
    // loading card drops can cost several vblanks.
    static char latestLoadProfile[640]{};
    u32 zoneDest = 0, zoneFrom = 0;
    u32 musicDestination = 0;
    bool rewardMusic = false;
    auto cancelRewardMusic = [&]() {
        if (rewardMusic) tt::audio::cancelPreparedMusic();
        rewardMusic = false;
    };
    u64 zoneT0 = 0, zoneStreamT0 = 0;
    float zoneAx = 0, zoneAy = 0, zoneAz = 0, zoneAh = 0;
    bool zoneShotArmed = false;
    static tt::ui::ZoneLoadScreen zoneLoad;
    bool releaseZoneCard = false; // zoneLoad.release() after the next play frame's fence
    auto abandonZoneLoad = [&]() {
        if (zonePhase == ZonePhase::Idle && !releaseZoneCard) return;
        place.zone().resumeReads();
        animProps.finishLoading(true);
        butterflies.finishLoading(true);
        // The card is no longer referenced once GX completes. Leave the
        // refresh wait to the next frameBegin, as on normal zone changes.
        ::tt::gpu::fenceForZoneLoad();
        zoneLoad.release();
        releaseZoneCard = false;
        zonePhase = ZonePhase::Idle;
        TT_LOG("travel: abandoned load card, controls released");
    };
    bool autotestGrabbed = false;
    bool autotestClerk = false, autotestBoarded = false, autotestBoardedTrolley = false, autotestBought = false;
    unsigned netInBps = 0, netOutBps = 0;
    uint32_t lastBytesIn = 0, lastBytesOut = 0;

    // Front end (title / pick / make a toon) unless the scripted autotest runs, which goes
    // straight into the world with automatic login (when online).
    static tt::game::FrontEnd frontEnd;
    frontEnd.init(&toonCache);
    frontEnd.setServer(settings.host, settings.port, settings.online);
    bool inFrontEnd = !autotest.active() || autotest.frontEndScript();
    u64 entryStart = 0; // keep drawing the menu until the foreground is ready
    bool releaseFrontEndArt = false; // FrontEnd::releaseArt at the next frame fence
    const u64 sceneryStart = osGetTime();
    // Initial Central bypasses syncZoneSystems. Use only time already spent
    // waiting for the foreground. The doors never delay entry to the world.
    if (bundled && heapRep.heap >= tt::mem::kHeapBudget) transition.prepareHqDoors(place);
    while (!place.streamReady() && osGetTime() - sceneryStart < 4000 && tt::gpu::vblankLive()) {
        place.update(player.x(), player.y(), player.z(), onStreetCell, nullptr);
        transition.pumpHqDoors();
        svcSleepThread(1000000);
    }
    TT_LOG("boot: TTC foreground ready=%d wait=%lu ms", int(place.streamReady()),
           static_cast<unsigned long>(osGetTime() - sceneryStart));
    if (!inFrontEnd && settings.online) startNet(false);
    // Front-end music: ToontownStart's tt_theme (title, connecting, Pick-A-Toon) and MakeAToon.music
    // (create_a_toon) from the SD set; the playground track if they are missing.
    tt::game::MenuMusic frontEndMusic;
    bool preparingIntro = false;
    bool preparingCentral = false;
    constexpr const char* titleMusic = "sdmc:/3ds/toontown3ds/data/audio/fe_theme.tsnd";
    constexpr const char* createMusic = "sdmc:/3ds/toontown3ds/data/audio/fe_create.tsnd";
    const bool menuPreviews = bundled && heapRep.heap >= tt::mem::kHeapBudget;
    auto startingZone = [&]() {
        return netStarted && net.inZone() && !net.inTutorial() ? net.zoneId() : kStartZone;
    };
    u64 themeRequest = 0;
    auto playFrontEndMusic = [&](bool entering = false) {
        using Track = tt::game::MenuTrack;
        const auto music = frontEnd.music();
        if (themeRequest) {
            if (tt::game::waitForTheme(music.playing, entering, tt::audio::musicPrepared(titleMusic),
                                       osGetTime() - themeRequest)) return;
            themeRequest = 0;
        }
        if (frontEndMusic.playing != music.playing) {
            tt::audio::stopMusic(300);
            if (!tt::audio::playMusic(music.playing == Track::Create ? createMusic : titleMusic, true, 300))
                playHoodMusic(2000);
        }
        // Pick and Entering play the same theme but need different previews.
        // Consume the incoming track before replacing its ticket.
        if (menuPreviews && frontEndMusic.preview != music.preview) {
            if (music.preview == Track::World) {
                char path[80];
                const u32 dest = startingZone();
                musicPath(path, dest, tt::world::placeKind(dest));
                tt::audio::prepareMusic(path);
            } else if (music.preview == Track::None) {
                tt::audio::cancelPreparedMusic();
            } else {
                tt::audio::prepareMusic(music.preview == Track::Create ? createMusic : titleMusic);
            }
        }
        frontEndMusic = music;
    };
    if (inFrontEnd) playFrontEndMusic();
    else playHoodMusic(2000);

    u64 lastTick = svcGetSystemTick();
    u64 fpsTick = lastTick;
    tt::render::DetailPressure pressure;
    tt::gpu::FramePacing pacing;
    auto applyRateProfile = [&](bool constrained) {
        const auto& active = tt::render::activeQuality();
        const float far = tt::render::fogDisabled(active) ? active.drawDistance : 0;
        tt::render::setActiveQuality(isNew3ds, uiState.highFrameRate, constrained);
        tt::render::setPlaceFar(far);
    };
    float fps = 0.0f;
    tt::render::FrameStats lastStats;
    float lastCmdBufUsage = 0.0f;

    TT_LOG("boot: heap %u KB used, linear %lu KB free, vram %lu KB free",
           static_cast<unsigned>(mallinfo().uordblks / 1024),
           static_cast<unsigned long>(tt::mem::linearFreeBytes() / 1024),
           static_cast<unsigned long>(vramSpaceFree() / 1024));

    tt::prof::init();
    tt::boot::stage("Here we go!", 1.0f);
    tt::boot::end();
    renderer.linkOutputs(bottom);
    while (aptMainLoop()) {
        if (tt::crash::panicking()) { // another thread's report is on screen: stop drawing over it
            svcSleepThread(100 * 1000 * 1000);
            continue;
        }
        tt::prof::frameBegin();
        tt::prof::logWindow(autotest.active() ? autotest.label() : "play", profileRun);
        const u64 now = svcGetSystemTick();
        float dt = static_cast<float>(now - lastTick) / SYSCLOCK_ARM11;
        lastTick = now;
        if (dt > 0.1f) dt = 0.1f; // after HOME menu / sleep
        // Zone handoffs can update twice before drawing another frame.
        // Count submissions, including loading screens and boss draws.
        const bool secondElapsed = now - fpsTick >= SYSCLOCK_ARM11;
        if (secondElapsed) {
            pacing = tt::gpu::takeFramePacing();
            fps = pacing.submitted * static_cast<float>(SYSCLOCK_ARM11) / (now - fpsTick);
        }

        hidScanInput();
        tt::world::Input in;
        in.held = hidKeysHeld();
        in.down = hidKeysDown();
        hidCircleRead(&in.pad);
        if (isNew3ds) hidCstickRead(&in.cstick);
        if (zonePhase != ZonePhase::Idle) {
            // The loading screen owns this frame. Don't walk into the next tunnel under it.
            in.held = in.down = 0;
            in.pad.dx = in.pad.dy = 0;
            in.cstick.dx = in.cstick.dy = 0;
        }
        touchPosition touch;
        hidTouchRead(&touch);
        const bool pacingInterrupted = gPacingInterrupted.exchange(false, std::memory_order_relaxed);
        // Runner::apply clears the preceding frame's capture request below.
        const bool playing = !pacingInterrupted && !autotest.pendingShot() && !ui.book().isOpen() &&
                             zonePhase == ZonePhase::Idle && !releaseZoneCard && transition.idle();
        if (pressure.trackFrame(inFrontEnd ? 0 : place.zoneId(), playing) && tt::render::baseQuality().constrained)
            applyRateProfile(false);
        if (secondElapsed) {
            const bool pacingEligible = pressure.endWindow();
            if (!profileRun)
                tt::prof::notePacing(pacingEligible, now - fpsTick, uiState.highFrameRate ? 60u : 30u,
                                     pacing.submitted, pacing.intervals, pacing.missed, pacing.longest);
            fpsTick = now;
            if (tt::render::baseQuality().fast && pacingEligible &&
                pressure.observe(pacing.intervals, pacing.missed)) {
                applyRateProfile(true);
                TT_LOG("render: reducing distant detail after sustained late frames");
            }
        }
        if (autotest.active() && secondElapsed) {
            TT_LOG("pacing: [%s] target %u starts %lu late %lu longest %lu vblanks submitted %lu",
                   autotest.label(), uiState.highFrameRate ? 60u : 30u, (unsigned long)pacing.intervals,
                   (unsigned long)pacing.missed, (unsigned long)pacing.longest, (unsigned long)pacing.submitted);
            TT_LOG("stats: [%s] fps %.1f cpu %.2f gpu %.2f cmdbuf %.0f%% skipped %lu draws %lu tris %lu uniforms %lu texbinds %lu vbo %lu",
                   autotest.label(), fps, frameCpuMs(), C3D_GetDrawingTime(), lastCmdBufUsage * 100.0f,
                   static_cast<unsigned long>(lastStats.modelsSkipped),
                   static_cast<unsigned long>(lastStats.drawCalls), static_cast<unsigned long>(lastStats.triangles),
                   static_cast<unsigned long>(lastStats.uniformUploads),
                   static_cast<unsigned long>(lastStats.textureBinds),
                   static_cast<unsigned long>(lastStats.bufferBinds));
            TT_LOG("stats: [%s] heap %uK linfree %luK vramfree %luK toons %d remote %d pos %.1f,%.1f,%.1f h %.0f",
                   autotest.label(), static_cast<unsigned>(mallinfo().uordblks / 1024),
                   static_cast<unsigned long>(tt::mem::linearFreeBytes() / 1024),
                   static_cast<unsigned long>(vramSpaceFree() / 1024), uiState.stressToons, remoteToons.count(),
                   player.x(), player.y(), player.z(), player.headingDeg());
        }
        tt::prof::lap(tt::prof::kInput);
        if (inFrontEnd) {
            // START no longer quits from the front end (a stray press ended the whole game on
            // hardware); HOME closes the app, and the book's Options page has Quit Toontown.
            if (netStarted) net.update(tt::net::plat::nowMs());
            tt::prof::lap(tt::prof::kNet);
            autotest.apply(dt, in.pad, in.held, in.down, touch, uiState.stressToons);
            if (autotest.pendingShot()) shotName = autotest.pendingShot();
            // Keep the regular APT, networking, audio and frame loop alive
            // during a cold return from a previous Toon's street or interior.
            if (entryStart && netStarted && (!net.inZone() || startingZone() != place.zoneId()))
                entryStart = 0;
            const auto action = entryStart ? tt::game::Action::EnterWorld
                                           : frontEnd.update(in.down, in.held, touch, dt);
            playFrontEndMusic(action == tt::game::Action::StartOffline || action == tt::game::Action::EnterWorld);
            if (action == tt::game::Action::StartOnline) {
                if (startNet(true)) {
                    frontEnd.setNet(&net);
                } else {
                    TT_LOG("net: could not start the network");
                }
            } else if (action == tt::game::Action::StartOffline || action == tt::game::Action::EnterWorld) {
                if (action == tt::game::Action::StartOffline && netStarted) {
                    net.disconnect();
                    netStarted = false;
                }
                // The picker and offline play start a new session. A previous
                // Toon may have left a street or interior in memory.
                const u32 start = startingZone();
                if (!entryStart) {
                    const bool reload = place.zoneId() != start;
                    if (reload) {
                        tt::gpu::fenceForZoneLoad();
                        player.setCollision(nullptr);
                        if (!place.load(start)) {
                            TT_LOG("place: could not restore starting zone %u", unsigned(start));
                            if (netStarted) net.disconnect();
                            frontEnd.reset();
                            continue;
                        }
                        // Keep the same streamed props as a normal return to
                        // Central. The title stays visible while they load.
                        syncZoneSystems(menuPreviews && start == kStartZone);
                        loadAmbient(start, place.soundPreview());
                    }
                    player.setCollision(&place.collision());
                    if (start == kStartZone) {
                        player.reset(kSpawnX, kSpawnY, 0.0f, 0.0f);
                    } else {
                        float x, y, z, h;
                        place.arrival(0, &x, &y, &z, &h);
                        player.reset(x, y, z, h);
                    }
                    if (reload || !place.streamReady()) {
                        place.setCamera(player.cameraEye(), player.cameraTarget(), renderer.fovY());
                        place.beginStreaming(player.x(), player.y(), player.z(), onStreetCell, nullptr);
                    }
                    entryStart = osGetTime();
                }
                const u64 elapsed = osGetTime() - entryStart;
                const bool force = elapsed >= 4000 || !tt::gpu::vblankLive();
                const bool wings = butterflies.finishLoading(force);
                const bool props = animProps.finishLoading(force || elapsed >= 2000);
                if (!force && (!place.streamReady() || !wings || !props)) {
                    place.update(player.x(), player.y(), player.z(), onStreetCell, nullptr);
                    transition.pumpHqDoors();
                } else {
                    TT_LOG("entry: zone %u foreground ready=%d wait=%lu ms", unsigned(start),
                           int(place.streamReady()), static_cast<unsigned long>(osGetTime() - entryStart));
                    entryStart = 0;
                    inFrontEnd = false;
                    frontEndMusic = {};
                    playPlaceMusic(place.zoneId()); // the place's own track replaces the front end's
                    tt::audio::cancelPreparedMusic();
                    releaseFrontEndArt = true; // after this frame's C3D_FrameBegin fence
                    localLookFromServer = false;
                    u32 relocated = 0;
                    if (netStarted && net.zoneId() == start) net.takeRelocation(&relocated);
                    tt::audio::playSfx(sfxClick);
                }
            }
            if (in.down & (KEY_A | KEY_TOUCH)) tt::audio::playSfx(sfxClick);
            tt::prof::lap(tt::prof::kFrontUpdate);
            if (!::tt::gpu::frameBegin()) continue;
            tt::prof::lap(tt::prof::kWait);
            renderer.resetStats();
            toonCache.pump(); // previous GPU frame is complete: publish streamed poses
            if (releaseFrontEndArt) { // the last front-end frame is complete too
                frontEnd.releaseArt();
                releaseFrontEndArt = false;
            }
            tt::prof::lap(tt::prof::kLoads);
            if (shotName) {
                char path[96];
                snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/shot_%s_top.bin", shotName);
                tt::shot::dumpTarget(renderer.topLeft(), path);
                snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/shot_%s_bottom.bin", shotName);
                tt::shot::dumpTarget(bottom, path);
                shotName = nullptr;
                tt::prof::lap(tt::prof::kCapture);
            }
            tt::prof::lap(tt::prof::kLoads);
            frontEnd.drawTop(renderer);
            // The creator room has just released its graphics. Use the
            // remaining account setup time without changing network state.
            // A disconnect can leave a different map resident. Read the
            // starting map on the worker while offline play is an option.
            // Loading still resolves the actual destination on selection.
            if (inFrontEnd && !entryStart && frontEnd.atTitle() &&
                menuPreviews && place.zoneId() != kStartZone) {
                place.preview(kStartZone, trolley.retainedZone(), tt::audio::available());
                preparingCentral = true;
            } else if (preparingCentral) {
                place.preview(0);
                preparingCentral = false;
            }
            if (preparingIntro && !frontEnd.preparingTutorial()) {
                tutorialChar.cancelPreview();
                place.preview(0);
                preparingIntro = false;
            } else if (!preparingIntro && inFrontEnd && frontEnd.preparingTutorial() &&
                       bundled && heapRep.heap >= tt::mem::kHeapBudget) {
                place.preview(tt::world::kTutorialShop);
                tutorialChar.prepare(frontEnd.previewFemale());
                preparingIntro = true;
            }
            tt::prof::lap(tt::prof::kFrontDraw);
            frontEnd.drawBottom(bottom);
            tt::prof::lap(tt::prof::kBottomUi);
            lastStats = renderer.stats();
            lastCmdBufUsage = C3D_GetCmdBufUsage();
            ::tt::gpu::frameEnd();
            tt::prof::lap(tt::prof::kFrameEnd);
            tt::audio::update();
            tt::prof::lap(tt::prof::kAudio);
            continue;
        }
        if ((in.down & KEY_START) && (in.held & KEY_SELECT)) break;
        if (uiState.quitRequested) break;
        if (gWokeFromSleep) {
            // The socket died with Wi-Fi during sleep and the server has (or soon will have)
            // timed us out. Reconnect now instead of waiting for the step timeout; manual
            // mode re-plays the toon we chose.
            gWokeFromSleep = false;
            TT_LOG("apt: woke from sleep");
            if (netStarted) net.forceReconnect("woke from sleep");
        }
        if (netStarted && autotest.active() && autotest.dropNow()) {
            TT_LOG("autotest: dropping the connection at '%s'", autotest.label());
            net.forceReconnect("autotest drop");
        }
        // If the selected Toon disappeared while offline, let the player
        // pick from the new roster. A fatal disconnect returns to the title.
        if (netStarted && (net.fatal() || net.avatarListReady())) {
            // A fatal departure need not deliver BoatGone. Release the
            // deck, moving piers and sound tickets before the new session.
            tt::gpu::fenceForZoneLoad();
            player.setPlatform(nullptr, 0, 0, 0, 0);
            const bool leftFerry = boat.active();
            boatRider = false;
            boat.setZone(0);
            boat.shutdown();
            if (leftFerry) TT_LOG("travel: released Dock ferry on disconnect");
            remoteToons.clear();
            // The picker bypasses the world loop, including its normal card
            // cleanup. Leaving a card open here would mask all title input.
            transition.reset();
            handoff.cancel();
            motion = {};
            abandonZoneLoad();
            if (musicDestination) tt::audio::cancelPreparedMusic();
            musicDestination = 0;
            gStreetCell.pending = false;
            lastExitZone = 0;
            uiState.teleportRequest = 0;
            uiState.teleportFromMap = uiState.playgroundRequest = uiState.homeRequest = false;
            player.setCollision(nullptr);
            if (level.active()) level.shutdown();
            if (cogInterior.active()) cogInterior.shutdown();
            if (minigame.active()) minigame.shutdown();
            if (racing.active()) racing.shutdown();
            if (golf.active()) golf.shutdown();
            if (estate.active()) estate.shutdown();
            cancelRewardMusic();
            sky.preview(0);
            talk.reset();
            if (battle.active()) battle.reset();
            tutorial.stop();
            preparingIntro = false;
            tutorialChar.cancelPreview();
            place.preview(0);
            tt::ui::cancelTutorialArtPreparation();
            tutorial.setInTutorialHood(false);
            tutorialReward.stop();
            tutorialSpeaker = lastTouchedBlocker = blockerZone = 0;
            tutorialSaidSpeedChat = tutorialBlockerPlayed = false;
            uiState.groupsCmd = 0;
            if (ui.book().isOpen()) ui.book().close("disconnect");
            if (menuPreviews && tt::audio::available()) {
                tt::audio::stopMusic(300);
                tt::audio::prepareMusic(titleMusic);
                themeRequest = osGetTime();
            }
            if (net.avatarListReady()) frontEnd.showPicker();
            else frontEnd.reset();
            inFrontEnd = true;
            continue;
        }
        if (secondElapsed && netStarted) {
            netInBps = net.bytesIn() - lastBytesIn;
            netOutBps = net.bytesOut() - lastBytesOut;
            lastBytesIn = net.bytesIn();
            lastBytesOut = net.bytesOut();
        }
        // A script started part-way (AUTOTEST_FROM) waits until we stand in a zone online.
        static float autotestSettle = 0.0f;
        if (!netStarted || net.inZone()) autotestSettle += dt;
        if (autotest.waiting() && autotestSettle > 3.0f) autotest.setReady();
        // ---- qafix: game-agnostic trolley completion gates ----
        autotest.setTrolleyProgress({trolley.seated(), minigame.startedGame(), minigame.endedGame(),
                                    minigame.completedPurchase() && !minigame.active()});
        // ---- end qafix ----
        autotest.apply(dt, in.pad, in.held, in.down, touch, uiState.stressToons);
        if (autotest.active() && !strcmp(autotest.label(), "fish: touch cast")) {
            // Test-only: press the touch Cast button and drag down-left over 0.8 s, then let go
            // (fishing_panel.cpp: power from the drag length, a cast to the right).
            static float dragT = 0.0f;
            dragT = autotest.stepTime() < dt ? 0.0f : dragT + dt;
            if (dragT < 0.8f) {
                in.held |= KEY_TOUCH;
                if (dragT == 0.0f) in.down |= KEY_TOUCH;
                touch.px = u16(160 - 30.0f * dragT / 0.8f);
                touch.py = u16(122 + 50.0f * dragT / 0.8f);
            }
        }
        if (autotest.pendingShot()) shotName = autotest.pendingShot();
        // The dump reads the previous frame. Log its submissions before
        // camera movement and the next streaming update change the plan.
        if (shotName && !strcmp(shotName, "orbit") && place.streamed()) {
            char plan[200];
            place.zone().describePlan(plan, sizeof(plan));
            TT_LOG("orbit: %s", plan);
        }
        // ---- tutorial ----
        // The Toontorial pass uses the same UI acknowledgements as a player.  QuestParser's
        // WAIT_EVENT gates are posted only when that exact generated script asks for them.
        if (autotest.tutorialPath()) {
            static u32 tutorialZone = 0;
            static bool tutorialSawSuit = false;
            static bool tutorialBattleWon = false;
            static bool tutorialHqVisited = false;
            static bool tutorialTomTalked = false;
            static bool tutorialHqTalked = false;
            const u32 zone = place.zoneId();
            if (zone != tutorialZone) {
                tutorialZone = zone;
                TT_LOG("tutorial: zone canonical %lu server %lu", static_cast<unsigned long>(zone),
                       static_cast<unsigned long>(net.zoneId()));
            }
            if (tutorial.active()) {
                // Confirm every generated CHAT_CONFIRM page after a reader's pause (so the shots
                // show each line with its card).
                static char shownLine[256] = {};
                static float shownFor = 0.0f;
                if (strcmp(shownLine, tutorial.text())) {
                    snprintf(shownLine, sizeof(shownLine), "%s", tutorial.text());
                    shownFor = 0.0f;
                }
                shownFor += dt;
                if (shownFor > 1.2f) {
                    in.down |= KEY_A;
                    shownFor = 0.0f;
                }
                // WAIT_EVENTs are answered as a player would: the book and the SpeedChat tab are
                // operated here, and the game's own bridge (below) posts the event.
                if (const char* event = tutorial.waitingEvent()) {
                    static const char* acted = nullptr;
                    if (event != acted) {
                        acted = event;
                        TT_LOG("tutorial: autotest answers %s", event);
                        if (!strcmp(event, "enterStickerBook")) {
                            // Harry's talk panel shows the Shticker Book button: the A presses above use it.
                        } else if (!strcmp(event, "stickerBookPageChange-3")) ui.book().setPage(tt::ui::Book::kPageGags);
                        else if (!strcmp(event, "stickerBookPageChange-4")) ui.book().setPage(tt::ui::Book::kPageTasks);
                        else if (!strcmp(event, "exitStickerBook")) ui.book().close("tutorial autotest");
                        else if (!strcmp(event, "enterSpeedChat")) uiState.tab = tt::ui::kTabChat;
                        else if (!strcmp(event, "SCChatEvent")) tutorialSaidSpeedChat = true; // the phrase pick
                        else if (tutorial.postEvent(event)) TT_LOG("tutorial: QuestScript event %s", event);
                    }
                }
            }
            if (talk.phase() == tt::quest::Talk::Phase::Pages) talk.advance();
            if (talk.phase() == tt::quest::Talk::Phase::QuestChoice) talk.chooseQuest(0);
            if (talk.phase() == tt::quest::Talk::Phase::TrackChoice) talk.chooseTrack(0);
            if (battle.tutorialBattle()) {
                battle.setAutoPlay(true, -1); // select an available cupcake/flower as InventoryNew permits
                battle.setAutoDelay(autotest.battleHoldMs());
            }
            if (battle.tutorialRewardPending()) {
                static float rewardPressT = 0.0f;
                rewardPressT += dt;
                if (rewardPressT >= 2.0f) {
                    rewardPressT = 0.0f;
                    in.down |= KEY_A;
                }
            }
            if (!net.inTutorial() && net.tutorialFinished()) autotest.finishStep();

            // The points below are emitted by the tutorial bakers: never synthesize a position.
            if (net.tutorialSuitId()) tutorialSawSuit = true;
            if (tutorialSawSuit && !net.tutorialSuitId() && net.inTutorial()) tutorialBattleWon = true;
            // Upstream order: Tom first (his quest 101 unlocks the inside door, TutorialBuildingAI),
            // then the street Flunky, then Harry (TutorialHQBuildingAI); the tunnel ends the Toontorial.
            // Tom's street door is locked (TALK_TO_HQ_TOM) after the Flunky and nothing reopens it.
            if (talk.locked() && zone == tt::world::kTutorialShop) tutorialTomTalked = true;
            // Harry completes 101 (dialog pages), then assigns 110 (its QuestScript): leave once
            // 110 is ours, not in the gap between the two movies.
            if (talk.locked() && zone == tt::world::kTutorialHq) {
                const tt::net::OwnQuests& own = net.ownQuests();
                for (int i = 0; i < own.count; ++i)
                    if (own.quests[i].questId == 110) tutorialHqTalked = true;
            }
            if (!tutorial.active() && !battle.active() && !talk.locked() && transition.idle()) {
                if (zone == tt::world::kTutorialShop) {
                    if (!tutorialTomTalked) {
                        float npc[4];
                        if (zoneActors.shadowPositions(npc, 1) == 1) {
                            player.reset(npc[0], npc[1] + 2.5f, npc[2], 180.0f);
                            TT_LOG("tutorial: talk to Tutorial Tom at %.1f %.1f %.1f", double(npc[0]), double(npc[1]),
                                   double(npc[2]));
                        }
                    } else if (const tt::world::Place::Point* p = place.point("door_origin")) {
                        // As at the HQ: step off the trigger if we stand on it (the no-bounce
                        // guard), then run into the door from just inside it.
                        static bool runningOutOfShop = false;
                        const float hr = p->h * 3.14159265f / 180.0f;
                        if (lastExitZone != 0) {
                            player.reset(p->x + sinf(hr) * 4.0f, p->y - cosf(hr) * 4.0f, p->z, p->h);
                        } else {
                            if (!runningOutOfShop) {
                                player.reset(p->x + sinf(hr) * 2.0f, p->y - cosf(hr) * 2.0f, p->z, p->h);
                                runningOutOfShop = true;
                                TT_LOG("tutorial: leave Tutorial Tom via %s", p->name);
                            }
                            in.pad.dx = 0;
                            in.pad.dy = 150;
                        }
                    }
                } else if (zone == tt::world::kTutorialStreet) {
                    float sx, sy, sz, sh;
                    if (!tutorialBattleWon) {
                        // The HQ door stays locked (DEFEAT_FLUNKY_HQ) until the Flunky is beaten.
                        if (suits.pose(net.tutorialSuitId(), &sx, &sy, &sz, &sh)) {
                            player.reset(sx, sy, sz, sh);
                            TT_LOG("tutorial: approach Flunky %.1f %.1f %.1f", double(sx), double(sy), double(sz));
                        }
                    } else if (!tutorialHqVisited) {
                        if (const tt::world::Place::Point* p = place.point("tb1:toon_landmark_hqTT_DNARoot/door_0")) {
                            // HQ anchors face into the building. Approach from local -Y.
                            static bool runningToHq = false;
                            if (!runningToHq) {
                                const float hr = p->h * 3.14159265f / 180.0f;
                                player.reset(p->x + sinf(hr) * 4.0f, p->y - cosf(hr) * 4.0f, p->z, p->h);
                                runningToHq = true;
                                TT_LOG("tutorial: enter HQ via %s", p->name);
                            }
                            in.pad.dx = 0;
                            in.pad.dy = 150;
                        }
                    } else if (const tt::world::Place::Point* p = place.point("linktunnel_tt_0_DNARoot_origin")) {
                        // The origin faces out of the tunnel: start a few units out in the street,
                        // turn round and run in, as a player does (a standing toon never reaches
                        // the tunnel trigger).
                        static bool runningIn = false;
                        if (!runningIn) {
                            const float hr = p->h * 3.14159265f / 180.0f;
                            player.reset(p->x - sinf(hr) * 4.0f, p->y + cosf(hr) * 4.0f, p->z, p->h + 180.0f);
                            runningIn = true;
                            TT_LOG("tutorial: leave for Toontown Central via %s", p->name);
                        }
                        in.pad.dx = 0;
                        in.pad.dy = 150;
                    }
                } else if (zone == tt::world::kTutorialHq) {
                    if (tutorialHqTalked) {
                        if (const tt::world::Place::Point* p = place.point("door_origin_1")) {
                            if (lastExitZone != 0) {
                                // Still on the arrival door's trigger: a walking player steps off it
                                // (clearing the no-bounce guard) before reaching the other door.
                                const float hr = p->h * 3.14159265f / 180.0f;
                                player.reset(p->x + sinf(hr) * 4.0f, p->y - cosf(hr) * 4.0f, p->z, p->h);
                            } else {
                                // Run into the door from just inside it: the flush trigger is
                                // touched by the moving toon's probe, not by one standing still.
                                static bool runningOut = false;
                                if (!runningOut) {
                                    const float hr = p->h * 3.14159265f / 180.0f;
                                    player.reset(p->x + sinf(hr) * 2.0f, p->y - cosf(hr) * 2.0f, p->z, p->h);
                                    runningOut = true;
                                    TT_LOG("tutorial: leave HQ via %s", p->name);
                                }
                                in.pad.dx = 0;
                                in.pad.dy = 150;
                            }
                        }
                    } else {
                        float npc[4];
                        if (zoneActors.shadowPositions(npc, 1) == 1) {
                            player.reset(npc[0], npc[1] + 2.5f, npc[2], 180.0f);
                            tutorialHqVisited = true;
                            TT_LOG("tutorial: talk at NPC anchor %.1f %.1f %.1f", double(npc[0]), double(npc[1]),
                                   double(npc[2]));
                        }
                    }
                }
            }
        }
        // ---- end tutorial ----
        if (autotest.active()) {
            if (!strcmp(autotest.label(), "factory: crates") && autotest.stepTime() > 3.0f) {
                in.pad.dy = 127;
            } else if (!strcmp(autotest.label(), "da office: lasers") && autotest.stepTime() > 3.0f) {
                in.pad.dy = 60;
            } else if (!strcmp(autotest.label(), "club: golf solve")) {
                // Test-only: one solved board 2 s in, so the AI's informGag bonusBoard shows.
                static bool solved = false;
                if (autotest.stepTime() < 1.0f) solved = false;
                if (!solved && autotest.stepTime() > 2.0f) {
                    solved = true;
                    level.games().autotestSolveBoard();
                }
            } else if (!strcmp(autotest.label(), "club: golf green") && autotest.stepTime() > 6.0f) {
                // Test-only Bust-a-Cog play: every 1.5 s turn the aim a little (alternating
                // sides, wider each time) and shoot.
                const float t = autotest.stepTime() - 6.0f;
                const int cycle = int(t / 1.5f);
                const float phase = t - cycle * 1.5f;
                if (phase < 0.08f * float(1 + cycle % 5)) in.pad.dx = (cycle % 2) ? 120 : -120;
                if (phase >= 0.9f && phase < 0.9f + 1.5f * dt) in.down |= KEY_A;
            }
        }
        // DistributedToon.setCogIndex on our toon (Cog HQ lobbies): Toon.putOnSuit. Boss scenes
        // override this for their arrival (DistributedBossCog.putToonInCogSuit).
        {
            bool rental;
            const tt::net::OwnBookStats& book = net.ownBook();
            const char* code = tt::world::disguiseCode(net.ownCogIndex(), book.cogTypes, book.cogParts, &rental);
            localToon.setDisguise(code, rental);
            float suitHeight = 0.0f;
            for (int i = 0; code && i < tt::world::kNumSuitTypes; ++i) {
                if (!strcmp(tt::world::kSuitTypes[i].code, code)) suitHeight = tt::world::kSuitTypes[i].height;
            }
            player.setDisguised(code != nullptr, suitHeight);
        }
        // Boss place: one grouped hook owns both screens until the VP encounter ends.
        {
            static tt::world::BossBattle bossBattle;
            tt::world::BossFrame bossFrame{net, player, place, battle, battleFx, suits, remoteToons,
                localToon, toonCache, renderer, ui, uiState, autotest, bottom, in, touch, dt,
                shotName, lastStats, lastCmdBufUsage, stereoActive, zoneActors, balloons};
            // ---- cogdo: own both displays while the interior is present ----
            static tt::world::CogdoRuntime cogdo;
            if (netStarted && cogdo.frame(bossFrame)) continue;
            // ---- end cogdo ----
            if (netStarted && bossBattle.frame(bossFrame)) continue;
        }
        if (place.zoneId() != systemsZone) {
            TT_LOG("place: zone %lu loaded outside a transition; syncing zone systems",
                   static_cast<unsigned long>(place.zoneId()));
            syncZoneSystems();
        }
        if (autotest.active() && !strncmp(autotest.label(), "book: ", 6)) {
            const char* page = autotest.label() + 6;
            if (!strcmp(page, "gags")) ui.openBookPage(tt::ui::Book::kPageGags);
            else if (!strncmp(page, "tasks", 5)) ui.openBookPage(tt::ui::Book::kPageTasks); // + "tasks demo N"
            else if (!strcmp(page, "cogs")) ui.openBookPage(tt::ui::Book::kPageCogs);
            else if (!strcmp(page, "disguise")) ui.openBookPage(tt::ui::Book::kPageDisguise);
            else if (!strcmp(page, "fish")) ui.openBookPage(tt::ui::Book::kPageFish);
            else if (!strcmp(page, "trophies")) ui.openBookPage(tt::ui::Book::kPageTrophies);
            else if (!strcmp(page, "sos")) ui.openBookPage(tt::ui::Book::kPageSos);
            else if (!strcmp(page, "options")) ui.openBookPage(tt::ui::Book::kPageOptions);
        } else if (autotest.active() && !strncmp(autotest.label(), "book touch", 10)) {
            static const char* bookTouchStep = nullptr;
            if (autotest.label() != bookTouchStep) {
                bookTouchStep = autotest.label();
                TT_LOG("book touch: step '%s' book %s", bookTouchStep, ui.book().isOpen() ? "open" : "closed");
            }
        } else if (autotest.active() && ui.book().isOpen() && strncmp(autotest.label(), "book", 4) != 0 &&
                   strncmp(autotest.label(), "pad: book", 9) != 0 && // padnav: those steps drive the book with buttons
                   !autotest.tutorialPath()) { // Harry's lesson: the book stays open until his script closes it
            ui.book().close("autotest step");
        }
        if (autotest.stepBegan() && (!strncmp(autotest.label(), "travel: approach ", 17) ||
                                     !strncmp(autotest.label(), "ttc_hq: approach ", 17))) {
            const char* name = autotest.label() + 17;
            const auto* p = place.point(name);
            if (p && transition.idle()) {
                // Tunnel origins face out. The door anchors on this route face in.
                const float h = p->h + (!strncmp(name, "linktunnel_", 11) ? 180.0f : 0.0f);
                player.reset(p->x + 4 * sinf(h * kDegToRad), p->y - 4 * cosf(h * kDegToRad), p->z, h);
                TT_LOG("travel: running toward %s in %u", name, unsigned(place.zoneId()));
            } else {
                TT_LOG("travel: cannot approach %s in %u (busy %d)", name, unsigned(place.zoneId()), transition.active());
            }
        }
        // A Map tap ("move: teleport") must not also push the player through the gag shop door.
        if (autotest.active() && (!strncmp(autotest.label(), "exit: ", 6) || !strcmp(autotest.label(), "move: door") ||
                                  !strcmp(autotest.label(), "move: tunnel") || !strncmp(autotest.label(), "move: cogdoor", 13))) {
            // Test-only: stand inside the named trigger (tunnel owner / door owner prefix).
            const bool interiorDoor = !strcmp(autotest.label(), "exit: interior door");
            const bool streetDoor = !strcmp(autotest.label(), "exit: street door");
            const bool isTunnel = !strcmp(autotest.label(), "exit: tunnel 2132") || !strcmp(autotest.label(), "move: tunnel");
            // move: cogdoor: a Cog HQ courtyard's locked lobby door (DistributedCogHQDoor), which
            // puts the Toon in its Cog suit (setCogIndex). Courtyard zone Z's lobby is Z + 100
            // (e.g. 11100, 12100, 13100, 10100; Lawbot lobby is door index 1).
            char cogDoorWant[32] = "cogdoor_";
            const bool cogDoor = !strncmp(autotest.label(), "move: cogdoor", 13);
            if (cogDoor) {
                if (autotest.label()[13] == ' ' && autotest.label()[14] != '\0') {
                    snprintf(cogDoorWant, sizeof(cogDoorWant), "cogdoor_%s", autotest.label() + 14);
                } else if (place.zoneId() % 1000 == 0) {
                    snprintf(cogDoorWant, sizeof(cogDoorWant), "cogdoor_%lu", static_cast<unsigned long>(place.zoneId() + 100));
                }
            }
            // Through it, stay in the lobby (its own cogdoor_ leads back out).
            const bool throughCogDoor = cogDoor && place.zoneId() % 1000 != 0;
            const char* want = isTunnel ? "linktunnel_tt_2132"
                               : streetDoor ? "tb"
                               : cogDoor ? cogDoorWant
                               : "sz19:";
            const tt::world::CollisionWorld& cw = place.collision();
            for (int i = 0; !throughCogDoor && i < cw.numTriggers(); i++) {
                const tt::world::CollTrigger& t = cw.trigger(i);
                if (interiorDoor ? !strstr(t.name, "door_trigger")
                                 : (strncmp(t.owner, want, strlen(want)) || !strstr(t.name, "trigger") ||
                                    (streetDoor && !strstr(t.name, "door")))) {
                    continue;
                }
                const float cx = (t.min[0] + t.max[0]) * 0.5f, cy = (t.min[1] + t.max[1]) * 0.5f;
                if (strcmp(autotest.label(), "move: door") != 0 && !cogDoor) {
                    if (fabsf(player.x() - cx) > 0.5f || fabsf(player.y() - cy) > 0.5f) {
                        player.reset(cx, cy, t.min[2], player.headingDeg());
                        TT_LOG("autotest: moved into %s / %s", t.name, t.owner);
                    }
                    break;
                }
                if (!transition.idle()) {
                    // A transition (the minigame return) still owns the toon: wait beside the door.
                    break;
                }
                // Exits are found at the toon's probe (just ahead of it), and flush door triggers
                // push a toon standing still back out, so run into the trigger like a player:
                // from 4 units on the place's side (toward its middle), facing it.
                const u32 target = place.exitAt(cx, cy, t.min[2]).targetZone;
                const tt::world::Exit probe = place.exitAt(player.probeX(), player.probeY(), player.z());
                const float dx = cx - player.x(), dy = cy - player.y(), d2 = dx * dx + dy * dy;
                const float c = sqrtf(cx * cx + cy * cy), ux = c > 1.0f ? cx / c : 0.0f, uy = c > 1.0f ? cy / c : 1.0f;
                char stem[64];
                snprintf(stem, sizeof(stem), "%s", t.owner);
                char* root = strstr(stem, "_DNARoot");
                if (root) *root = '\0';
                const auto* pt = place.point(stem);
                float standX = cx - ux * 4.0f, standY = cy - uy * 4.0f, standZ = t.min[2], standH = atan2f(-ux, uy) / kDegToRad;
                if (pt) {
                    const float rad = pt->h * kDegToRad;
                    const float inX = -sinf(rad), inY = cosf(rad);
                    standX = cx - inX * 4.0f;
                    standY = cy - inY * 4.0f;
                    standZ = pt->z;
                    standH = pt->h;
                }
                if (probe.kind != tt::world::Exit::None && probe.targetZone == target && lastExitZone != target) {
                    // The exit code takes it from here this frame.
                } else if (d2 > 36.0f || lastExitZone == target) {
                    // Far away, or the no-bounce guard holds this door: start over from outside.
                    player.reset(standX, standY, standZ, standH);
                    TT_LOG("autotest: moved to %s / %s", t.name, t.owner);
                } else {
                    player.reset(player.x(), player.y(), player.z(), atan2f(-dx, dy) / kDegToRad);
                    in.pad.dx = 0;
                    in.pad.dy = 150;
                }
                break;
            }
        }
        // Test-only: stand `dist` from a target, facing 30 degrees to its side so the toon
        // does not hide it from the camera.
        auto autotestFace = [&](float cx, float cy, float cz, float dist) {
            const float dx = player.x() - cx, dy = player.y() - cy, d = sqrtf(dx * dx + dy * dy);
            if (d > dist + 1.0f || d < dist - 1.0f) {
                const float ux = d > 0.1f ? dx / d : 0.0f, uy = d > 0.1f ? dy / d : -1.0f;
                player.reset(cx + ux * dist, cy + uy * dist, cz, atan2f(ux, -uy) / kDegToRad + 30.0f);
            }
        };
        if (autotest.active() && !strcmp(autotest.label(), "go fishing") && !fishing.active()) {
            // Test-only: walk onto the nearest fishing spot.
            float sx, sy, sz, sh;
            if (fishing.nearestSpot(player.x(), player.y(), &sx, &sy, &sz, &sh)) player.reset(sx, sy, sz + 0.5f, sh);
        }
        static bool autotestHopBoarded = false;
        if (autotest.active() && !strcmp(autotest.label(), "trolley hop: board") && !trolley.seated() &&
            !autotestHopBoarded) { // Test-only: the same walk-in, to try the Hop off button
            float bx, by, bz;
            trolley.boardingPoint(&bx, &by, &bz);
            if (trolley.hasStation()) player.reset(bx, by, bz + 1.0f, player.headingDeg());
            autotestHopBoarded = true;
        }
        static bool autotestHopLogged = false;
        if (autotest.active() && !strcmp(autotest.label(), "trolley hop: tap hop off") && autotest.stepTime() > 2.5f &&
            !autotestHopLogged) {
            autotestHopLogged = true;
            TT_LOG("autotest: trolley hop off -> seated %d (%s)", trolley.seated() ? 1 : 0,
                   trolley.seated() ? "FAIL: still seated" : "ok");
        }
        if (autotest.active() && !strcmp(autotest.label(), "board trolley") && !trolley.seated() &&
            !minigame.active()) {
            // Test-only: walk into the TTC trolley station (trolley_sphere centre). Boarding fires on
            // entering the sphere while the trolley waits; on a shared server it may be away on a
            // ride, so step out and back in every 4 s until seated.
            static float nextTry = 0.0f;
            static bool stepOut = false;
            float bx, by, bz;
            trolley.boardingPoint(&bx, &by, &bz);
            if (!autotestBoardedTrolley) { nextTry = 0.0f; stepOut = false; }
            if (trolley.hasStation() && (stepOut || autotest.stepTime() >= nextTry)) {
                // One frame outside the sphere, then back in: a fresh entry for TrolleyRide::update.
                stepOut = !stepOut && autotestBoardedTrolley;
                player.reset(bx + (stepOut ? 12.0f : 0.0f), by, bz + 1.0f, player.headingDeg());
                if (!stepOut) nextTry = autotest.stepTime() + 4.0f;
            }
            autotestBoardedTrolley = true;
        }
        if (autotest.active() && !strncmp(autotest.label(), "toon hq", 7)) {
            // Test-only: teleport into the TTC Toon HQ (2520), walk into an officer, read every
            // page and take the first ToonTask offered.
            static u32 hqNextMs = 0;
            const u32 now = tt::net::plat::nowMs();
            if (place.zoneId() != 2520 && !uiState.teleportRequest && transition.idle()) uiState.teleportRequest = 2520;
            float npc[4];
            if (place.zoneId() == 2520 && !talk.locked() && zoneActors.shadowPositions(npc, 1) == 1 && now > hqNextMs) {
                player.reset(npc[0], npc[1] + 2.5f, npc[2], 180.0f);
                hqNextMs = now + 4000;
                TT_LOG("autotest: hq officer at %.1f,%.1f,%.1f; toon at %.1f,%.1f,%.1f; touching %u, talk locked %d",
                       double(npc[0]), double(npc[1]), double(npc[2]), double(player.x()), double(player.y()),
                       double(player.z()),
                       unsigned(netStarted ? zoneActors.touchingNpc(player.x(), player.y(), player.z(), net,
                                                                    tt::dc::DistributedNPCToon::kClassId)
                                           : 0u),
                       talk.locked() ? 1 : 0);
            }
            if (talk.phase() == tt::quest::Talk::Phase::Pages && now > hqNextMs - 2500) {
                talk.advance();
                hqNextMs = now + 4000;
            }
            if (talk.phase() == tt::quest::Talk::Phase::QuestChoice && !strcmp(autotest.label(), "toon hq: choose")) {
                talk.chooseQuest(0);
            }
        }
        // Test-only: walk up to the first NPC of `classId` like a player: from 9 units in front
        // of its DNA anchor, then onto its contact tube 1 unit in front (DistributedNPCToonBase
        // CollisionTube (0, 1, 0)). Teleporting onto the NPC put the toon inside the counter.
        auto approachNpc = [&](uint16_t classId, bool sessionOpen, float startSec) {
            if (!netStarted || !net.inZone() || !transition.idle() || sessionOpen) return;
            for (int slot = 0; slot < tt::net::kMaxNpcs; ++slot) {
                const auto &npc = net.npcSlot(slot);
                if (!npc.active || npc.classId != classId) continue;
                char name[48];
                snprintf(name, sizeof(name), "npc_origin_%u", unsigned(npc.posIndex));
                const auto *anchor = place.point(name);
                if (!anchor) continue;
                const float angle = anchor->h * 3.14159265f / 180.0f;
                const float approach = autotest.stepTime() < startSec + 3 ? 9.0f : 1.0f;
                const float dx = anchor->x - sinf(angle) * approach - player.x();
                const float dy = anchor->y + cosf(angle) * approach - player.y();
                if (autotest.stepTime() < startSec || dx * dx + dy * dy > 15.0f * 15.0f) {
                    player.reset(anchor->x - sinf(angle) * 9.0f, anchor->y + cosf(angle) * 9.0f, anchor->z + 0.5f,
                                 anchor->h + 180.0f);
                } else if (dx * dx + dy * dy > .25f) {
                    player.setHeading(atan2f(-dx, dy) * 180.0f / 3.14159265f);
                    in.pad.dx = 0;
                    in.pad.dy = 90;
                }
                return;
            }
        };
        // ---- clerks: diagnostics walk toward the actual DNA anchor ----
        if (autotest.active() && !strncmp(autotest.label(), "clerk: ", 7)) {
            const char *label = autotest.label();
            const bool pet = !strcmp(label, "clerk: pet shop") || !strcmp(label, "clerk: adopt");
            const bool kart = !strcmp(label, "clerk: kart shop");
            const bool fisherman = !strcmp(label, "clerk: fisherman");
            const u32 target = pet ? 2522 : kart ? 8501 : 2000;
            if (place.zoneId() != target) {
                if (!uiState.teleportRequest && transition.idle())
                    uiState.teleportRequest = target;
            } else if (netStarted && net.inZone() && transition.idle()) {
                const uint16_t type = pet         ? tt::dc::DistributedNPCPetclerk::kClassId
                                      : kart      ? tt::dc::DistributedNPCKartClerk::kClassId
                                      : fisherman ? tt::dc::DistributedNPCFisherman::kClassId
                                                  : tt::dc::DistributedNPCPartyPerson::kClassId;
                for (int slot = 0; slot < tt::net::kMaxNpcs; ++slot) {
                    const auto &npc = net.npcSlot(slot);
                    if (!npc.active || npc.classId != type)
                        continue;
                    char name[48];
                    if (fisherman)
                        snprintf(name, sizeof(name), "npc_fisherman_origin_%u", unsigned(npc.posIndex));
                    else if (!pet && !kart)
                        snprintf(name, sizeof(name), "party_person_%s", npc.posIndex % 2 ? "right" : "left");
                    else
                        snprintf(name, sizeof(name), "npc_origin_%u", unsigned(npc.posIndex));
                    const auto *anchor = place.point(name);
                    if (!anchor)
                        continue;
                    const float angle = anchor->h * 3.14159265f / 180.0f;
                    // Walk in from 9 units out, then onto the contact tube's axis (1 unit in front,
                    // DistributedNPCToonBase CollisionTube (0, 1, 0)): the fisherman's and party
                    // planner's tubes are only 1.0 wide.
                    const float approach = autotest.stepTime() < 3 ? 9.0f : 1.0f;
                    const float dx = anchor->x - sinf(angle) * approach - player.x();
                    const float dy = anchor->y + cosf(angle) * approach - player.y();
                    // From far away a straight walk runs into walls: start 9 units in front.
                    if (!serviceClerks.active() && dx * dx + dy * dy > 15.0f * 15.0f) {
                        player.reset(anchor->x - sinf(angle) * 9.0f, anchor->y + cosf(angle) * 9.0f, anchor->z + 0.5f,
                                     anchor->h + 180.0f);
                        break;
                    }
                    if (!serviceClerks.active() && dx * dx + dy * dy > .25f) {
                        player.setHeading(atan2f(-dx, dy) * 180.0f / 3.14159265f);
                        in.pad.dx = 0;
                        in.pad.dy = 90;
                    }
                    if (serviceClerks.active() && autotest.stepTime() > 4)
                        serviceClerks.diagnostic(label);
                    break;
                }
            }
        }
        // ---- end clerks ----
        // ---- cog building autotest ----
        // Test-only: visit streets until one has a Cog-owned building, then stand in its elevator
        // (CogBuildings boards on contact); the floors then play out with battle autoplay, and the
        // battle step ends once the server has put us back on the street.
        if (autotest.active() && !strcmp(autotest.label(), "cog building: floor") && netStarted) {
            static const u32 kStreets[] = {2100, 2200, 2300, 1100, 1200, 1300, 5100, 5200, 5300, 4100, 4200,
                                           4300, 3100, 3200, 3300, 9100, 9200};
            static int street = 0;
            static u32 arrivedMs = 0;
            static bool boarded = false;
            const u32 now = tt::net::plat::nowMs();
            if (autotest.stepBegan()) street = 0, arrivedMs = 0, boarded = false;
            const u32 here = place.zoneId() - place.zoneId() % 100;
            const bool onStreet = tt::world::placeKind(place.zoneId()) == tt::world::PlaceKind::Street;
            if (cogInterior.active() || boarded) {
                // inside, or riding the elevator up
                if (cogInterior.active() && autotest.stepTime() > 2.0f) autotest.finishStep();
            } else if (here != kStreets[street] || !onStreet) {
                if (!uiState.teleportRequest && transition.idle()) uiState.teleportRequest = kStreets[street];
                arrivedMs = 0;
            } else if (transition.idle() && net.inZone()) {
                if (arrivedMs == 0) arrivedMs = now;
                float ex, ey, ez, eh;
                if (cogBuildings.suitElevatorPoint(net, &ex, &ey, &ez, &eh)) {
                    player.reset(ex, ey, ez + 0.5f, eh);
                    boarded = true;
                    TT_LOG("autotest: cog building elevator in %lu at %.1f,%.1f", static_cast<unsigned long>(here),
                           double(ex), double(ey));
                } else if (now - arrivedMs > 4000) {
                    TT_LOG("autotest: no Cog building in %lu", static_cast<unsigned long>(here));
                    street = (street + 1) % int(sizeof(kStreets) / sizeof(kStreets[0]));
                    arrivedMs = 0;
                }
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "cog building: battle")) {
            static bool wasInside = false;
            if (autotest.stepBegan()) wasInside = false;
            if (cogInterior.active()) wasInside = true;
            if (cogInterior.active() && !battle.active() && !cogInterior.seated()) {
                float ex, ey, ez, eh;
                if (cogInterior.elevatorOutPoint(&ex, &ey, &ez, &eh))
                    player.reset(ex, ey, ez + 0.5f, eh);
            }
            if (wasInside && !cogInterior.active() && transition.idle() && autotest.stepTime() > 10.0f)
                autotest.finishStep();
        }
        // ---- end cog building autotest ----
        if (autotest.active() && !strcmp(autotest.label(), "swim: harbor")) {
            // Test-only: drop into Donald's Dock harbour (open water south of the west pier) and
            // swim forward with the normal camera (DDPlayground.__checkToonUnderwater). Started
            // elsewhere, teleport there first.
            static bool dropped = false;
            if (autotest.stepBegan()) dropped = false;
            if (place.zoneId() != 1000 && !uiState.teleportRequest && transition.idle()) {
                uiState.teleportRequest = 1000;
            } else if (place.zoneId() == 1000 && transition.idle() && !dropped) {
                player.reset(0.0f, -40.0f, 2.0f, 180.0f);
                dropped = true;
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "tailor visit") && autotest.stepTime() > 9.0f) {
            tailor.cancel(); // never leave the session open (DistributedNPCTailorAI unexpected-exit bug)
        }
        if (autotest.active() && !strcmp(autotest.label(), "go home") && autotest.stepBegan()) {
            uiState.homeRequest = true; // test-only: the Map tab's Home button
        }
        if (autotest.active() && !strncmp(autotest.label(), "golf: ", 6)) {
            // GZHoodDataAI places the DistributedGolfKarts in Chip 'n Dale's MiniGolf, reached by
            // the tunnel from Acorn Acres.
            if (!golf.active() && place.zoneId() != 17000 && !uiState.teleportRequest && transition.idle()) {
                uiState.teleportRequest = 17000;
            }
            // A full length movie can run for over 23 seconds. Wait for the
            // next local turn after a peer shot before issuing the second A.
            static float golfWait = 0;
            if (autotest.stepBegan()) golfWait = 0;
            if (golf.active() && golfWait < 55.0f &&
                ((!strcmp(autotest.label(), "golf: swing") && autotest.stepTime() > 7 && !golf.canSwing()) ||
                 (!strcmp(autotest.label(), "golf: finish hole") && autotest.stepTime() > 11 && golf.watching()))) {
                golfWait += dt;
                autotest.hold(dt);
            }
            const tt::net::GolfKart* kart = netStarted ? net.golfKartAt(0) : nullptr;
            if (kart && !golf.active() && !strcmp(autotest.label(), "golf: board")) {
                player.reset(kart->x, kart->y, kart->z, kart->h);
                net.sendGolfKartBoard(kart->doId);
            }
        }
        if (autotest.active() && !strncmp(autotest.label(), "go speedway", 11) &&
            place.zoneId() != 8000 && !uiState.teleportRequest && transition.idle()) {
            uiState.teleportRequest = 8000;
        }
        // ---- racing2 ----
        static tt::world::RacingAutotest racingAutotest;
        racingAutotest.update(autotest, net, racing, place, player, &in, transition.idle());
        // ---- end racing2 ----
        if (autotest.active() && !level.active()) {
            // Test-only: step into a facility's elevator, re-trying every 6 s: the factory's, the Coin
            // Mint's (DistributedMintElevatorExt origin 1: CashbotMintIntA), DA Office A's
            // (DistributedLawOfficeElevatorExt entrance 0), or the first Bossbot golf kart
            // (DistributedCogKart, placed by setPosHpr).
            struct Board { const char* label; u32 zone; const char* anchor; };
            static const Board kBoards[] = {{"factory: board", 11200, "elevator_origin_0"},
                                            {"mint: board", 12000, "elevator_origin_1"},
                                            {"da office: board", 13200, "elevator_origin_0"},
                                            {"club: board", 10000, nullptr}};
            static u32 boardNextMs = 0;
            for (const Board& b : kBoards) {
                if (strcmp(autotest.label(), b.label) || place.zoneId() != b.zone || tt::net::plat::nowMs() < boardNextMs)
                    continue;
                float bx = 0, by = 0, bz = 0, bh = 0;
                bool found = false;
                if (const tt::world::Place::Point* p = b.anchor ? place.point(b.anchor) : nullptr) {
                    bx = p->x, by = p->y, bz = p->z, bh = p->h;
                    found = true;
                }
                for (int n = 0; !b.anchor && !found && netStarted && n < tt::net::kMaxCogElevators; ++n) {
                    const tt::net::CogElevator& e = net.cogElevatorSlot(n);
                    if (e.active && e.hasPose) bx = e.x, by = e.y, bz = e.z, bh = e.h, found = true;
                }
                if (found) {
                    player.reset(bx, by, bz + 0.5f, bh);
                    boardNextMs = tt::net::plat::nowMs() + 6000;
                }
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "tailor visit")) {
            // Test-only: teleport into the TTC Clothing Store (2521) and step onto the tailor.
            if (place.zoneId() != 2521 && !uiState.teleportRequest && transition.idle()) uiState.teleportRequest = 2521;
            if (place.zoneId() == 2521) approachNpc(tt::dc::DistributedNPCTailor::kClassId, tailor.active(), 0.0f);
        }
        if (autotest.active() && !strncmp(autotest.label(), "go ", 3)) {
            // Test-only: teleport straight to a Cog HQ courtyard or a facility's entrance (upstream
            // gets there by tunnels and doors). "go speedway", "go fishing" and "go home" have their own.
            struct Go { const char* label; u32 zone; };
            static const Go kGo[] = {{"go sellbot hq", 11000}, {"go cashbot hq", 12000},  {"go lawbot hq", 13000},
                                     {"go bossbot hq", 10000}, {"go factory", 11200},     {"go mint", 12000},
                                     {"go da office", 13200},  {"go country club", 10000}};
            for (const Go& g : kGo)
                if (!strcmp(autotest.label(), g.label) && place.zoneId() != g.zone && !uiState.teleportRequest &&
                    transition.idle())
                    uiState.teleportRequest = g.zone;
            if (!strncmp(autotest.label(), "go zone ", 8)) {
                const u32 zone = static_cast<u32>(strtoul(autotest.label() + 8, nullptr, 10));
                if (zone && place.zoneId() != zone && !uiState.teleportRequest && transition.idle())
                    uiState.teleportRequest = zone;
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "meet mickey")) {
            float cx, cy, cz;
            if (cchars.firstPosition(&cx, &cy, &cz)) autotestFace(cx, cy, cz, 9.0f);
        }
        if (autotest.active() && !battle.active() &&
            (!strcmp(autotest.label(), "fight cog") || !strncmp(autotest.label(), "battle: ", 8))) {
            // Test-only: walk into the first cog; Battle::setAutoPlay picks the gags (the
            // "battle: <track>" steps force that track, each in a fight of its own).
            float cx, cy, cz;
            if (suits.firstPosition(&cx, &cy, &cz)) player.reset(cx, cy - 0.5f, cz, 0.0f);
        }
        // Won: the teleport back to Sellbot HQ has landed, so the step's remaining wait is idle.
        if (autotest.active() && !strcmp(autotest.label(), "factory: foreman") && autotest.stepTime() > 5.0f &&
            !level.active() && transition.idle())
            autotest.finishStep();
        if (autotest.active() && level.active() && !battle.active()) {
            // Test-only: look at the nearest factory cog, then walk into it (Battle autoplay fights).
            float cx, cy, cz;
            // Test-only: drop onto a gear / paint mixer / the conveyor and ride it.
            struct Drop { const char* label; const char* type; float dz; };
            static const Drop kDrops[] = {{"factory: gear", "gear", 26.5f},
                                          {"factory: mixer", "paintMixer", 2.0f},
                                          {"factory: conveyor", "conveyorBelt", 2.0f}};
            for (const Drop& drop : kDrops) {
                float gx, gy, gz;
                if (!strcmp(autotest.label(), drop.label) && autotest.stepBegan() &&
                    level.specPosition(drop.type, &gx, &gy, &gz))
                    player.reset(gx, gy, gz + drop.dz, 90.0f);
            }
            {
                // Test-only: stand in front of a goon (its radar zaps us) / drop onto its head (stun).
                // The crate room shows no goons or Cogs: the steps after it start back where the
                // crates step began, and each looks every frame until a goon is in view.
                static float preCrates[3] = {};
                static bool hasPreCrates = false;
                static bool goonPlaced = false;
                if (!strcmp(autotest.label(), "factory: crates") && autotest.stepBegan()) {
                    preCrates[0] = player.x(), preCrates[1] = player.y(), preCrates[2] = player.z();
                    hasPreCrates = true;
                }
                const bool zap = !strcmp(autotest.label(), "factory: goon zap");
                const bool stun = !strcmp(autotest.label(), "factory: goon stun");
                if (zap && autotest.stepBegan() && hasPreCrates) {
                    player.reset(preCrates[0], preCrates[1], preCrates[2] + 0.2f, player.headingDeg());
                    hasPreCrates = false;
                }
                if ((zap || stun) && autotest.stepBegan()) goonPlaced = false;
                float gx = 0, gy = 0, gz = 0, gh = 0;
                if ((zap || stun) && !goonPlaced && autotest.stepTime() > 1.0f &&
                    level.nearestGoon(player.x(), player.y(), player.z(), &gx, &gy, &gz, &gh)) {
                    goonPlaced = true;
                    TT_LOG("autotest: goon at %.1f,%.1f,%.1f h %.0f", double(gx), double(gy), double(gz), double(gh));
                    const float r = gh * kDegToRad;
                    if (zap) player.reset(gx - sinf(r) * 8.0f, gy + cosf(r) * 8.0f, gz + 0.2f, gh + 180.0f);
                    else player.reset(gx - sinf(r) * 0.8f, gy + cosf(r) * 0.8f, gz + 6.6f, gh); // just above, led
                }
            }
            if (!strcmp(autotest.label(), "factory: barrel") && autotest.stepBegan()) {
                float bx, by, bz;
                if (level.specPosition("gagBarrel", &bx, &by, &bz)) player.reset(bx, by - 4.0f, bz + 0.5f, 0.0f);
            }
            if (!strcmp(autotest.label(), "factory: foreman") && autotest.stepBegan()) {
                float fx, fy, fz;
                if (level.foremanPosition(&fx, &fy, &fz)) player.reset(fx, fy - 6.0f, fz + 0.3f, 0.0f); // walk in
            }
            if (!strcmp(autotest.label(), "factory: lift") && autotest.stepBegan()) {
                float lx, ly, lz;
                if (level.specPosition("lift", &lx, &ly, &lz)) player.reset(lx, ly, lz + 1.0f, 0.0f); // onto its floor
            }
            if (!strcmp(autotest.label(), "factory: stomper") && autotest.stepBegan()) {
                float sx, sy, sz;
                if (level.specPosition("stomper", &sx, &sy, &sz)) player.reset(sx, sy, sz + 0.5f, 0.0f); // under it
            }
            if (!strcmp(autotest.label(), "factory: button") && autotest.stepBegan()) {
                float bx, by, bz;
                if (level.nearestEntity(tt::dc::DistributedButton::kClassId, player.x(), player.y(), player.z(), &bx,
                                        &by, &bz))
                    player.reset(bx, by, bz + 2.5f, 0.0f); // drop onto it and stand still
            }
            if (!strcmp(autotest.label(), "factory: door")) {
                float dx, dy, dz, dh;
                if (autotest.stepBegan() &&
                    level.nearestDoor(player.x(), player.y(), player.z(), &dx, &dy, &dz, &dh)) {
                    player.reset(dx, dy, dz + 0.2f, dh); // stand at the door: walking in asks it to open
                }
            }
            {
                // Test-only: the room games (world/level_games.*). On the step's first frame go to the
                // game's spec position (which brings its zone / room into view, so the AI's object
                // generates), then 2 s later to the live entity, offset to where the game is played.
                struct Game {
                    const char* label;
                    const char* specType;
                    uint16_t classId;
                    float dx, dy, dz, h;
                };
                static const Game kGames[] = {
                    {"factory: crates", "crate", tt::dc::DistributedCrate::kClassId, -3.5f, 0, 0.1f, -90}, // face +x
                    {"da office: lasers", "laserField", tt::dc::DistributedLaserField::kClassId, 4, 4, 0.1f, 0},
                    {"da office: security cam", "securityCamera", tt::dc::DistributedSecurityCamera::kClassId, 2, 2,
                     0.1f, 0},
                    {"club: maze", "maze", tt::dc::DistributedMaze::kClassId, 0, 2, 0.1f, 0},
                    {"club: moles", "moleField", tt::dc::DistributedMoleField::kClassId, 0, 0, 0.1f, 0},
                    // Inside the green's 11.5 join sphere, facing the flag.
                    {"club: golf green", "golfGreenGame", tt::dc::DistributedGolfGreenGame::kClassId, 0, 9, 0.1f,
                     180},
                };
                static bool gameFound = false;
                for (const Game& g : kGames) {
                    if (strcmp(autotest.label(), g.label)) continue;
                    float gx, gy, gz;
                    if (autotest.stepBegan()) {
                        gameFound = false;
                        if (level.specPosition(g.specType, &gx, &gy, &gz)) player.reset(gx + g.dx, gy + g.dy, gz + 1.0f, g.h);
                        else TT_LOG("autotest: no %s on this level", g.specType);
                    } else if (!gameFound && autotest.stepTime() > 2.0f) {
                        gameFound = true;
                        float w[12];
                        if (level.nearestEntityTransform(g.classId, player.x(), player.y(), player.z(), w)) {
                            const float wx = w[0] * g.dx + w[3] * g.dy + w[6] * g.dz + w[9];
                            const float wy = w[1] * g.dx + w[4] * g.dy + w[7] * g.dz + w[10];
                            const float wz = w[2] * g.dx + w[5] * g.dy + w[8] * g.dz + w[11];
                            const float entH = std::atan2(-w[3], w[4]) / kDegToRad;
                            player.reset(wx, wy, wz, entH + g.h);
                            TT_LOG("autotest: %s at %.1f,%.1f,%.1f (toon at %.1f,%.1f,%.1f h: %.1f)",
                                   g.specType, double(w[9]), double(w[10]), double(w[11]),
                                   double(wx), double(wy), double(wz), double(entH + g.h));
                        } else {
                            TT_LOG("autotest: no live %s generated", g.specType);
                        }
                    }
                }
            }
            if (!strcmp(autotest.label(), "club: maze") && level.active()) {
                // Test-only: after the spec jump, stand on the maze's ENTRANCE (starts the race),
                // then on a dead-end hint (raised camera), then in the finish sphere.
                static int mazeStage = 0;
                if (autotest.stepBegan()) mazeStage = 0;
                const float t = autotest.stepTime();
                const int want = t > 16.0f ? 3 : t > 10.0f ? 2 : t > 4.0f ? 1 : 0;
                float p[3];
                if (want > mazeStage && level.games().mazePoint(want == 1 ? 0 : want == 2 ? 2 : 1, p)) {
                    mazeStage = want;
                    player.reset(p[0], p[1], p[2] + 0.5f, player.headingDeg());
                    TT_LOG("autotest: maze %s at %.1f,%.1f,%.1f", want == 1 ? "entrance" : want == 2 ? "hint" : "finish",
                           double(p[0]), double(p[1]), double(p[2]));
                }
            }
            if (!strcmp(autotest.label(), "club: moles") && level.active()) {
                // Test-only: once the game runs, step onto a raised Cog mole every 1.5 s (stomp it),
                // and once, 12 s in, onto a plain mole (it throws the Toon).
                static float lastStomp = 0;
                static bool thrown = false;
                if (autotest.stepBegan()) lastStomp = 0, thrown = false;
                float p[3];
                const float t = autotest.stepTime();
                if (t > 4.0f && t - lastStomp > 1.5f && !level.games().moleFlight().active) {
                    const bool cog = thrown || t < 12.0f;
                    if (level.games().moleTarget(cog, p)) {
                        lastStomp = t;
                        thrown |= !cog;
                        player.reset(p[0] + 0.5f, p[1] - 0.5f, p[2] + 0.1f, player.headingDeg());
                        TT_LOG("autotest: onto a %s mole at %.1f,%.1f", cog ? "Cog" : "plain", double(p[0]),
                               double(p[1]));
                    }
                }
            }
            if (!strcmp(autotest.label(), "factory: crates")) {
                // Test-only: CrushableEntityGrid refuses a push into a blocked cell (setReject), so
                // every 3 s without a setMoveTo try the next face, facing the crate.
                static const float kFaces[4][2] = {{-3.5f, 0}, {3.5f, 0}, {0, -3.5f}, {0, 3.5f}};
                static int crateFace = 0;
                if (autotest.stepBegan()) crateFace = 0;
                bool moved = false;
                for (int n = 0; n < tt::net::kMaxLevelEntities; ++n) {
                    const tt::net::LevelEntityObj& e = net.levelEntitySlot(n);
                    moved |= e.active && e.classId == tt::dc::DistributedCrate::kClassId && e.moving;
                }
                float w[12];
                if (!moved && crateFace < 3 && autotest.stepTime() > 5.0f + 3.0f * float(crateFace) &&
                    level.nearestEntityTransform(tt::dc::DistributedCrate::kClassId, player.x(), player.y(),
                                                 player.z(), w)) {
                    ++crateFace;
                    const float fx = kFaces[crateFace][0];
                    const float fy = kFaces[crateFace][1];
                    const float wx = w[0] * fx + w[3] * fy + w[9];
                    const float wy = w[1] * fx + w[4] * fy + w[10];
                    const float faceH = std::atan2(wx - w[9], -(wy - w[10])) / kDegToRad; // forward = toward crate
                    player.reset(wx, wy, w[11] + 0.1f, faceH);
                    TT_LOG("autotest: crate face %d (toon at %.1f,%.1f)", crateFace, double(wx), double(wy));
                }
            }
            const char* label = autotest.label();
            auto facilityStep = [label](const char* step) { // "mint: <step>", "da office: <step>", "club: <step>"
                const char* colon = strstr(label, ": ");
                return colon && !strcmp(colon + 2, step) &&
                       (!strncmp(label, "mint", 4) || !strncmp(label, "da office", 9) || !strncmp(label, "club", 4));
            };
            if (facilityStep("walk")) {
                // Test-only: through the floor one piece (room or hallway) every 2 s.
                static u32 walkNextMs = 0;
                static int walkPiece = 0;
                const u32 now = tt::net::plat::nowMs();
                if (autotest.stepBegan()) walkPiece = 0, walkNextMs = 0;
                float px, py, pz;
                if (now >= walkNextMs && walkPiece < level.numPieces() &&
                    level.pieceCenter(walkPiece, &px, &py, &pz)) {
                    player.reset(px, py, pz + 1.0f, 0.0f);
                    TT_LOG("autotest: floor piece %d of %d", walkPiece, level.numPieces());
                    walkPiece++;
                    walkNextMs = now + 2000;
                }
            }
            if (facilityStep("next floor")) {
                // Into the floor elevator's doors (again after any battle there) until we have a seat.
                // Floor elevators are never locked, so this rides on through the middle floors (their
                // rooms are the floor-1 kinds the earlier steps cover) and stops on the top floor,
                // the one with the boss Cog, for the boss step.
                static u32 elevatorNextMs = 0;
                const u32 now = tt::net::plat::nowMs();
                if (autotest.stepBegan()) elevatorNextMs = 0;
                float ex, ey, ez, eh, bx, by, bz;
                const bool top = level.foremanPosition(&bx, &by, &bz);
                if (!level.aboardElevator() && !top && now >= elevatorNextMs &&
                    level.elevatorPosition(&ex, &ey, &ez, &eh)) {
                    player.reset(ex, ey, ez + 0.5f, eh);
                    elevatorNextMs = now + 10000;
                }
            }
            if (facilityStep("boss") && autotest.stepBegan()) {
                float fx, fy, fz;
                if (level.foremanPosition(&fx, &fy, &fz)) player.reset(fx, fy - 6.0f, fz + 0.3f, 0.0f); // walk in
                else TT_LOG("autotest: FAIL '%s': no boss Cog on this floor (not the top floor?)", autotest.label());
            }
            const bool look = !strcmp(autotest.label(), "factory: entities");
            const bool fight = !strcmp(autotest.label(), "factory: battle") || facilityStep("battle");
            if ((look || fight) && level.nearestCog(player.x(), player.y(), player.z(), &cx, &cy, &cz)) {
                if (look) autotestFace(cx, cy, cz, 12.0f);
                else player.reset(cx, cy - 0.5f, cz, 0.0f);
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "see cog")) {
            // Started mid-script: go to a street with cogs (Silly Street) first.
            if (tt::world::placeKind(place.zoneId()) != tt::world::PlaceKind::Street &&
                !uiState.teleportRequest && transition.idle())
                uiState.teleportRequest = 2100;
            float cx, cy, cz;
            if (suits.firstPosition(&cx, &cy, &cz)) autotestFace(cx, cy, cz, 9.0f);
            static u32 lastLog = 0;
            if (tt::net::plat::nowMs() - lastLog > 1000) {
                suits.logState();
                lastLog = tt::net::plat::nowMs();
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "visit clerk") && shop.active() && !autotestBought) {
            // Test-only: buy what we can afford of throw and squirt level 1, then Done.
            int bought = 0;
            for (int i = 0; i < 6; i++) bought += shop.buy(4, 0) + shop.buy(5, 0);
            TT_LOG("autotest: bought %d gags", bought);
            shop.finish(false);
            autotestBought = true;
        }
        if (autotest.active() && !strcmp(autotest.label(), "visit clerk") && !autotestClerk) {
            // Test-only: walk up to the Gag Shop clerk so the shop opens.
            approachNpc(tt::dc::DistributedNPCClerk::kClassId, shop.active(), 0.0f);
            if (shop.active()) autotestClerk = true;
        }
        if (autotest.active() && !strcmp(autotest.label(), "ride boat") && boat.active() && !autotestBoarded) {
            // Test-only: drop onto the middle of the deck.
            // Test-only: the deck floor (1000_boat.ttc, z 3.93) spans boat-local y 2..18; land mid-deck.
            const float bh = boat.heading() * kDegToRad;
            player.reset(boat.x() - 8.0f * sinf(bh), boat.y() + 8.0f * cosf(bh), boat.z() + 4.5f, boat.heading());
            autotestBoarded = true;
            TT_LOG("autotest: dropped on the boat at %.1f,%.1f,%.1f (deck %s, aboard %d)", double(player.x()),
                   double(player.y()), double(player.z()), boat.deck() ? "loaded" : "missing",
                   int(player.onPlatform()));
        }
        if (autotest.active() && !strcmp(autotest.label(), "see boat") && boat.active()) {
            autotestFace(boat.x(), boat.y(), boat.z() + 2.0f, 30.0f);
        }
        if (autotest.active() && !strcmp(autotest.label(), "grab treasure") && !autotestGrabbed) {
            // Test-only: stand on the nearest treasure so the grab path runs.
            float tx, ty, tz;
            if (zoneActors.nearestTreasure(player.x(), player.y(), &tx, &ty, &tz)) {
                player.reset(tx, ty, tz, player.headingDeg());
                autotestGrabbed = true;
                TT_LOG("autotest: moved onto treasure at %.1f,%.1f", double(tx), double(ty));
            }
        }

        if (autotest.active() && !strncmp(autotest.label(), "treasure: ", 10)) {
            // Test-only: teleport to the playground, then stand 8 units from its nearest
            // treasure, facing it (no grab), so the hood's treasure model is in view.
            static bool treasureFramed = false;
            if (autotest.stepBegan()) treasureFramed = false;
            const u32 hood = static_cast<u32>(atoi(autotest.label() + 10));
            float tx, ty, tz;
            if (place.zoneId() != hood) {
                if (!uiState.teleportRequest && transition.idle()) uiState.teleportRequest = hood;
            } else if (!treasureFramed && transition.idle() &&
                       zoneActors.nearestTreasure(player.x(), player.y(), &tx, &ty, &tz)) {
                const float dx = player.x() - tx, dy = player.y() - ty, d = sqrtf(dx * dx + dy * dy);
                const float px = d > 0.1f ? tx + dx / d * 8.0f : tx, py = d > 0.1f ? ty + dy / d * 8.0f : ty - 8.0f;
                player.reset(px, py, tz, atan2f(-(tx - px), ty - py) * 57.29578f);
                treasureFramed = true;
                TT_LOG("autotest: treasure view in %lu at %.1f,%.1f", static_cast<unsigned long>(hood), double(tx),
                       double(ty));
            } else if (!treasureFramed && autotest.stepTime() > 35.0f) {
                TT_LOG("autotest: FAIL no treasure in %lu", static_cast<unsigned long>(hood));
                treasureFramed = true;
            }
        }
        const int prevTab = uiState.tab;
        // [interior life]
        if (autotest.active() && !strcmp(autotest.label(), "interior: hq board")) {
            if (place.zoneId() != 2520 && !uiState.teleportRequest && transition.idle()) uiState.teleportRequest = 2520;
            if (place.zoneId() == 2520) {
                // Face the empty_board at (-47.4427, 29.6598, 8.15647); the rows are whatever
                // the server's setLeaderBoard holds (often empty: '-').
                player.reset(-37.0f, 29.65f, 4.0f, 270.0f);
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "interior: pet fish")) {
            if (place.zoneId() != 2522 && !uiState.teleportRequest && transition.idle()) uiState.teleportRequest = 2522;
            if (place.zoneId() == 2522) {
                // Face the fish tank at (0, 6, -4)
                player.reset(0.0f, -2.0f, 0.0f, 0.0f);
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "interior: door leaves")) {
            // The previous step leaves us in the pet shop: walk into its real exit door, which
            // plays the door-out movie (right leaf) and the door-in movie outside (left leaf).
            static bool doorWalked = false;
            if (autotest.stepBegan()) doorWalked = false;
            const tt::world::CollisionWorld& cw = place.collision();
            for (int i = 0; !doorWalked && transition.idle() && place.zoneId() % 1000 >= 500 && i < cw.numTriggers(); i++) {
                const tt::world::CollTrigger& t = cw.trigger(i);
                if (!strstr(t.name, "door_trigger")) continue;
                player.reset((t.min[0] + t.max[0]) * 0.5f, (t.min[1] + t.max[1]) * 0.5f, t.min[2], player.headingDeg());
                TT_LOG("autotest: walking into %s for the door leaves", t.name);
                doorWalked = true;
            }
        }
        if (autotest.active() && !strcmp(autotest.label(), "street: knock knock")) {
            if (place.zoneId() != 2100 && !uiState.teleportRequest && transition.idle()) uiState.teleportRequest = 2100;
            // Walk into the first knock-knock door sphere once, and let the AI start the joke.
            static bool knockPlaced = false;
            if (autotest.stepBegan()) knockPlaced = false;
            float kx, ky, kz;
            if (place.zoneId() / 100 == 21 && transition.idle() && !knockPlaced && interiorLife.knockSphere(0, &kx, &ky, &kz)) {
                player.reset(kx, ky, kz + 0.1f, 0.0f); // walls push the toon out in front of the door
                knockPlaced = true;
            }
        }
        // [end interior life]
        // ---- padnav: "pad: ..." autotest steps (docs/design/pad_navigation.md) press only
        // buttons; these hooks put the toon where a panel opens and wait for it to open.
        if (autotest.active() && !strncmp(autotest.label(), "pad: ", 5)) {
            constexpr float kPadPagePressSec = 2.0f;  // one A per dialog page
            constexpr float kPadAwaySec = 2.0f;       // off the clerk first: the NPC wants a new contact
            constexpr float kPadSafetySec = 1.5f;     // a press step that left its panel open closes it
            const char* padStep = autotest.label();
            if (!strcmp(padStep, "pad: battle start")) {
                // Walk into a cog like "fight cog"; the gag choice is left to the pad steps.
                float cx, cy, cz;
                if (!battle.active() && suits.firstPosition(&cx, &cy, &cz)) player.reset(cx, cy - 0.5f, cz, 0.0f);
                if (battle.active() && battle.phase() == tt::world::BattlePhase::Input) autotest.finishStep();
            }
            if (!strcmp(padStep, "pad: quest pages")) {
                static float pagePress = 0.0f;
                if (autotest.stepBegan()) pagePress = 0.0f;
                pagePress += dt;
                if (talk.phase() == tt::quest::Talk::Phase::Pages && pagePress >= kPadPagePressSec) {
                    in.down |= KEY_A; // a button press, as a player would
                    pagePress = 0.0f;
                }
                if (talk.phase() == tt::quest::Talk::Phase::QuestChoice) autotest.finishStep();
            }
            if (!strcmp(padStep, "pad: shop open")) {
                // Away first (the shop just closed), then walk back up to the clerk.
                approachNpc(tt::dc::DistributedNPCClerk::kClassId, shop.active(), kPadAwaySec);
                if (shop.active()) autotest.finishStep();
            }
            if (!strcmp(padStep, "pad: shop press") && autotest.stepTime() > kPadSafetySec && shop.active()) {
                shop.finish(true);
            }
            if (!strcmp(padStep, "pad: tailor open")) {
                if (place.zoneId() != 2521 && !uiState.teleportRequest && transition.idle()) uiState.teleportRequest = 2521;
                if (place.zoneId() == 2521)
                    approachNpc(tt::dc::DistributedNPCTailor::kClassId, tailor.active(), kPadAwaySec);
                if (tailor.active()) autotest.finishStep();
            }
            if (!strcmp(padStep, "pad: tailor press") && autotest.stepTime() > kPadSafetySec && tailor.active()) {
                tailor.cancel();
            }
        }
        // ---- end padnav ----
        // Buttons the UI used (e.g. A/B in the SpeedChat list) must not also reach the world.
        if (battle.active() && netStarted) {
            battle.fillView(net, tt::net::plat::nowMs(), &battleView);
            battleView.tutorialDialog = tutorialReward.dialog(); // ---- tutorial ----
            // ---- padnav: "pad: battle demo" steps show the SOS cards and the Fire panel with
            // sample Rescued Toons and pink slips (display only; their actions are dropped below) ----
            if (autotest.active() && !strncmp(autotest.label(), "pad: battle demo", 16) &&
                battleView.phase == tt::world::BattlePhase::Input) {
                battleView.numSosCards = 10;
                for (int i = 0; i < 10; i++) {
                    battleView.sosCards[i] = tt::world::BattleView::SosCard{tt::ui::kSosCards[i * 4].npcId, uint8_t(i == 2 ? 0 : 1 + i % 3)};
                }
                battleView.pinkSlips = 3;
                battleView.canFire = battleView.canSos;
            }
            // ---- end padnav ----
            const tt::net::OwnStats& st = net.ownStats();
            ui.setBattle(&battleView, tt::ui::BattleGags{st.inventory, st.experience, st.trackAccess});
        } else {
            ui.setBattle(nullptr, tt::ui::BattleGags{});
        }
        ui.setTalk(&talk);
        // ---- tutorial ---- PlayGame.enterTutorialHood / exitTutorialHood: what the lessons reveal
        {
            static bool inTutorialHood = false;
            const bool inHood = netStarted && net.inTutorial();
            if (inTutorialHood && !inHood) {
                tt::ui::releaseTutorialArt();
                tutorialChar.cancelPreview();
            }
            inTutorialHood = inHood;
            tutorial.setInTutorialHood(inHood);
        }
        ui.setTutorialHud(tutorial.bookButtonShown(), tutorial.laffShown(), tutorial.speedChatShown());
        ui.setTutorialArrows(tutorial.arrows());
        ui.book().setScriptLock(tutorial.bookCloseEnabled(), tutorial.bookNextShown(), tutorial.bookPrevShown(),
                                !tutorial.bookScripted());
        // ---- end tutorial ----
        // ---- qafix: retire context panels before dispatching any input ----
        const bool exclusivePanel = battle.active() || trolley.seated() || minigame.active() || golf.active() || racing.driving(); // ---- racing2 ----
        const bool lostPanelContext = netStarted && !net.inZone();
        if (exclusivePanel || lostPanelContext || (fishing.active() && !transition.idle())) fishing.cancel();
        ui.syncContext(net, place.zoneId(), lostPanelContext, exclusivePanel, fishing.active(),
                       trolley.seated() || minigame.active() || golf.active() || racing.hudVisible()); // ---- racing2 ----
        // ---- end qafix ----
        ui.setRacingInput(racing.hudVisible()); // ---- racing2 ----
        // ---- visual: autotest "battle hold" presses D-Down once per input round (~1 s in), so
        // shots show the focused gag's detail line ----
        {
            static int inputFrames = 0;
            const bool held = autotest.active() && autotest.battleHoldMs() > 0 && battle.active() &&
                              battle.phase() == tt::world::BattlePhase::Input;
            inputFrames = held ? inputFrames + 1 : 0;
            if (inputFrames == 30) {
                in.down |= KEY_DDOWN;
                TT_LOG("autotest: battle hold D-Down (gag detail)");
            }
        }
        // ---- end visual ----
        const bool wasHighFrameRate = uiState.highFrameRate;
        in.down &= ~ui.handleInput(in.down, in.held, touch, uiState);
        if (uiState.highFrameRate != wasHighFrameRate) {
            tt::gpu::setHighFrameRate(uiState.highFrameRate);
            pressure = {};
            pacing = {};
            fpsTick = now;
            fps = 0;
            applyRateProfile(false);
            const bool saved = tt::config::saveFrameRate(uiState.highFrameRate);
            TT_LOG("display: %d fps target (%s)", uiState.highFrameRate ? 60 : 30, saved ? "saved" : "session only");
        }
        if (netStarted) {
            static bool groupsPageOn = false;
            const bool on = ui.book().isOpen() && ui.book().currentPage() == tt::ui::Book::kPageGroups;
            if (on != groupsPageOn) {
                net.groupsWatch(on);
                groupsPageOn = on;
            }
            if (uiState.groupsCmd) {
                net.groupsCommand(uiState.groupsCmd, uiState.groupsKind, uiState.groupsTarget, uiState.groupsId);
                uiState.groupsCmd = 0;
            }
            uint32_t goZone = 0;
            bool goFromMap = false;
            // Manual travel supersedes a join, including any friend reply still in flight.
            if (uiState.teleportRequest || uiState.playgroundRequest || uiState.homeRequest) {
                net.groupsCancelTravel();
            } else if (net.groupsTakeTravel(goZone, goFromMap)) {
                if (tt::world::Place::available(goZone)) {
                    uiState.teleportRequest = goZone;
                    uiState.teleportFromMap = goFromMap;
                    if (ui.book().isOpen()) ui.book().close("groups");
                    TT_LOG("groups: go to zone %u", unsigned(goZone));
                } else {
                    TT_LOG("groups: zone %u is not installed", unsigned(goZone));
                }
            }
        }
        if (uiState.infoButtonPressed) {
            uiState.infoButtonPressed = false;
            // The shared info panel consumes A, including on the touch button.
            // Never turn a late tap on Swing into a request to leave the course.
            if (!golf.active()) in.down |= KEY_B;
            else if (golf.canSwing()) in.down |= KEY_A;
        }
        tt::world::BattleAction battleAction;
        while (ui.battle().popAction(battleAction)) {
            if (autotest.active() && !strncmp(autotest.label(), "pad: battle demo", 16) &&
                (battleAction.kind == tt::world::BattleAction::NpcSos || battleAction.kind == tt::world::BattleAction::Fire))
                continue; // the demo's sample cards and slips are not ours (padnav)
            // ---- tutorial ---- the reward movie's dialogs take the panel's Continue as their OK
            if (battleAction.kind == tt::world::BattleAction::Continue && tutorialReward.active()) {
                tutorialReward.advance();
                continue;
            }
            battle.perform(net, battleAction, tt::net::plat::nowMs());
        }
        if (uiState.tab != prevTab) tt::audio::playSfx(uiState.tab == tt::ui::kTabChat ? sfxChatOpen : sfxClick);
        ambientTimer -= dt;
        if (ambientTimer <= 0.0f) {
            // Like the playgrounds' random ambient loops: a one-shot every 8-20 s, quietly,
            // only when voices are free so footsteps and UI clicks win.
            ambientTimer = 8.0f + static_cast<float>(rand() % 1200) / 100.0f;
            if (numAmbient > 0 && tt::audio::freeVoices() >= 3) {
                tt::audio::playSfx(ambient[rand() % numAmbient], 0.5f, static_cast<float>(rand() % 100 - 50) / 100.0f);
            }
        }
        ui.setEmoteAccess(netStarted && net.ownStats().hasEmotes?net.ownStats().emoteAccess:nullptr);
        auto tryEmote = [&](int emote) {
            if(!battle.active() && !fishing.active() && !trolley.seated() && !minigame.active() && transition.idle() &&
               !localToon.emoteActive() && !uiState.whisperTo && (!netStarted || net.sendEmote(emote))) {
                const bool ok = localToon.playEmote(emote);
                TT_LOG("emote: %d %s", emote, ok ? "playing" : "no clip");
            } else {
                TT_LOG("emote: %d refused", emote);
            }
        };
        static const char* emoteStep = nullptr; // autotest "emote: <TTEmote id> <name>", once per step
        if (autotest.active() && !strncmp(autotest.label(), "emote: ", 7) && autotest.label() != emoteStep) {
            emoteStep = autotest.label();
            if (localToon.emoteActive()) localToon.cancel(); // back-to-back steps; shots land mid-clip
            tryEmote(atoi(autotest.label() + 7));
        }
        ui.setChatTasks(netStarted && net.inZone() ? &net.ownQuests() : nullptr);
        int speechMsg;
        while (ui.popSpeech(speechMsg)) {
            tutorialSaidSpeedChat = true; // QuestParser WAIT_EVENT 'SCChatEvent' (Flippy's lesson)
            if(speechMsg<0) {
                tryEmote(-1-speechMsg);
                continue;
            }
            if (speechMsg >= tt::ui::ChatMenu::kTaskCode) {
                // TOONTASKS > MY TASKS: setSCToontask (said aloud) or setWhisperSCToontaskFrom.
                const tt::ui::ChatMenu::TaskPhrase* tp = ui.chatTaskPhrase(speechMsg);
                if (!tp) continue;
                pendingTask = *tp;
                hasPendingTask = true;
                if (!uiState.whisperTo) {
                    snprintf(myTaskPhrase, sizeof(myTaskPhrase), "%s", tp->text);
                    myPhrase = myTaskPhrase;
                    myPhraseAge = 0.0f;
                }
                tt::audio::playSfx(sfxClick);
                ui.logChat(uiState.whisperTo ? "You whisper" : "You", tp->text, uiState.whisperTo != 0, true,
                           static_cast<u32>(osGetTime()));
                continue;
            }
            if (!uiState.whisperTo) { // whispers are private: no balloon over our head
                myPhrase = tt::sc::phraseText(speechMsg);
                myPhraseAge = 0.0f;
            }
            tt::audio::playSfx(sfxClick);
            pendingSpeech = speechMsg;
            ui.logChat(uiState.whisperTo ? "You whisper" : "You", tt::sc::phraseText(speechMsg), uiState.whisperTo != 0,
                       true, static_cast<u32>(osGetTime()));
        }
        myPhraseAge += dt;
        if (localToon.bodyLocked() && !racing.driving()) {
            in.pad.dx = in.pad.dy = 0;
            in.down &= ~(KEY_A | KEY_B);
            in.held &= ~(KEY_A | KEY_B);
        }
        transition.applyInput(in.pad, in.held, in.down);
        tt::prof::lap(tt::prof::kInput);
        const circlePosition minigamePad = in.pad;
        // Preserve the course controls after UI consumption but before the
        // walking input is suppressed. Ignore the press that boarded the kart.
        const u32 golfButtons = golf.active() ? in.down : 0;
        talk.update(dt);
        if (talk.locked() || tutorial.active()) { // talking to an NPC / a QuestScript: the dialog panel has the buttons
            in.pad.dx = 0;
            in.pad.dy = 0;
            in.held &= ~(KEY_A | KEY_B);
        }
        if (cogInterior.seated()) cogInterior.handleInput(net, in.down);
        if (minigame.active() || golf.active() || trolley.seated() || cogInterior.seated()) { // seated or in a game: the toon isn't walking
            if (trolley.seated() && (in.down & KEY_B)) trolley.hopOff(net);
            in.pad.dx = 0;
            in.pad.dy = 0;
            in.held &= ~(KEY_A | KEY_B);
            in.down &= ~(KEY_A | KEY_B);
        }
        if (battle.active()) { // the battle places the toon; the circle pad and A/B do nothing
            in.pad.dx = 0;
            in.pad.dy = 0;
            in.held &= ~(KEY_A | KEY_B);
            in.down &= ~(KEY_A | KEY_B);
        }
        if (shop.active()) { // standing at the counter: no walking or jumping while the panel is open
            in.pad.dx = 0;
            in.pad.dy = 0;
            in.held &= ~(KEY_A | KEY_B);
        }
        if (tailor.active()) { // browsing clothes freezes the toon at the tailor
            in.pad.dx = 0;
            in.pad.dy = 0;
            in.held &= ~(KEY_A | KEY_B);
        }
        // ---- clerks: the panel owns input while talking to the counter ----
        if (serviceClerks.active()) {
            in.pad = {};
            in.down &= ~(KEY_A | KEY_B);
            in.held &= ~(KEY_A | KEY_B);
        }
        // ---- end clerks ----
        // Donald's boat: its deck collision carries the toon (Player::setPlatform); pose first.
        boat.setListener(player.cameraEye().x, player.cameraEye().y, player.cameraTarget().x, player.cameraTarget().y);
        boat.setZone(place.zoneId(), &place.ridePreview());
        boat.update(tt::net::plat::nowMs());
        player.setPlatform(boat.deck(), boat.x(), boat.y(), boat.z(), boat.heading());
        fishing.setTouch(ui.fishingPanel().touch()); // the touch Cast button (gesture events once)
        ui.fishingPanel().clearTouchEvents();
        fishing.handleInput(in, dt, tt::net::plat::nowMs(), transition.idle() && !exclusivePanel &&
                            !shop.active() && !tailor.active() && !serviceClerks.active() && !talk.locked());
        tt::prof::lap(tt::prof::kNet);
        racing.update(net, in, dt, player.x(), player.y(), player.z(), tt::net::plat::nowMs());
        tt::prof::lap(tt::prof::kRacing);
        // The facility level first: its lifts/stompers must be where they are *this* frame
        // before the toon stands on them (it uses last frame's feet).
        tt::world::LevelBattleAction levelAction;
        if (level.active() && netStarted && net.inZone()) {
            level.update(net, suits, player.x(), player.y(), player.z(), dt, tt::net::plat::nowMs(),
                         battle.idle() && transition.idle(), &levelAction);
            float sx, sy, sz, sh;
            if (level.popSeat(&sx, &sy, &sz, &sh)) player.reset(sx, sy, sz, sh); // a floor elevator seat
        }
        // A DA office / country club floor elevator left with us: ride to the next floor's zone
        // (the old floor is already gone; the new one and its rooms load there like the first).
        if (const u32 next = netStarted && net.inZone() ? level.popNextFloorZone() : 0) {
            TT_LOG("elevator: riding to the next floor, zone %lu", static_cast<unsigned long>(next));
            net.changeZone(next);
            remoteToons.clear();
        }
        // Facility doors, buttons, lifts; Donald's Dock's pier ramps; Daisy Gardens' flower;
        // Cashbot HQ's trains; nullptr elsewhere.
        if (netStarted) dgFlower.update(net, player.x(), player.y(), player.z(), tt::net::plat::nowMs());
        const bool trainSquish =
            netStarted && cashbotTrains.update(net, player.x(), player.y(), player.z(), tt::net::plat::nowMs());
        player.setDynamic(level.solids()      ? level.solids()
                          : boat.pierSolids() ? boat.pierSolids()
                          : dgFlower.solids() ? dgFlower.solids()
                                              : cashbotTrains.solids());
        {
            float floorZ;
            if (trainSquish) { // DistributedToon.squish: the 'squished' state, setZ(z + 0.025)
                squishAge = 0.0f;
                player.reset(player.x(), player.y(), player.z() + 0.025f, player.headingDeg());
            }
            if (level.active() && level.popSquish(&floorZ) > 0) {
                squishAge = 0.0f;
                player.reset(player.x(), player.y(), floorZ, player.headingDeg()); // setZ(stomper + 0.025)
            }
            if (level.active() && level.popOuch() > 0) zapStunAge = 0.0f; // a goon zap: stunToon only
            if (zapStunAge >= 0.0f && (zapStunAge += dt) > 4.0f) { // stunToon's seven blinks
                zapStunAge = -1.0f;
                if (squishAge < 0.0f) level.setStunned(false);
            }
            if (squishAge >= 0.0f) {
                const float before = squishAge;
                squishAge += dt;
                if (before < 1.1f && squishAge >= 1.1f) { // the pop: jump from 0.2 s and the decompress
                    tt::audio::playSfx(sfxDecompress);
                    localToon.playAction(tt::world::kAnimJump, tt::world::ClipMode::Once, 1.0f, 0.2f);
                }
                if (squishAge < 1.7f) { // the 'squished' place state: no walking
                    in.pad.dx = in.pad.dy = 0;
                    in.down &= ~KEY_A;
                }
                if (squishAge > 4.0f) { // stunToon's seven half-second blinks are over
                    squishAge = -1.0f;
                    if (zapStunAge < 0.0f) level.setStunned(false);
                }
            }
        }
        // DistributedMoleField: the raised camera over the field, and a mole's throw (stopped
        // state: no walking; the flight's camera rides its x / y and looks at the Toon).
        tt::world::LevelGames& levelGames = level.games();
        const tt::world::LevelGames::MoleFlight& moleFlight = levelGames.moleFlight();
        const bool moleThrown = level.active() && moleFlight.active;
        // The maze's dead-end hints raise it higher still (DistributedMaze.__handleToonEnterHint).
        if (level.active() && levelGames.mazeHintCamera()) player.setIdealCameraRaise(22.0f, 54.0f);
        else if (level.active() && levelGames.moleCamera()) player.setIdealCameraRaise(22.0f, 12.0f);
        // A laser field's doToonInRange: (0, -20 * h / 3, h + 8).
        else if (level.active() && levelGames.laserCamera()) player.setIdealCameraRaise(20.0f, 8.0f);
        else player.setIdealCameraRaise(0.0f, 12.0f);
        float mazeWarp[3];
        if (level.active() && levelGames.popMazeWarp(mazeWarp)) { // setGameOver: to the finish, jumping
            player.reset(mazeWarp[0], mazeWarp[1], mazeWarp[2] + 0.5f, player.headingDeg());
            localToon.playAction(tt::world::kAnimJump, tt::world::ClipMode::Once, 1.0f, 0.0f);
            TT_LOG("level_games: maze over before we finished: to the finish");
        }
        if (moleThrown) {
            in.pad.dx = in.pad.dy = 0;
            in.down &= ~KEY_A;
        }
        // Bust-a-Cog: the pad (or D-Pad) turns the aim, A shoots, B is Exit for Now; the Toon
        // stands still ('stopped') at its stand point.
        const bool golfBoard = level.active() && levelGames.golfPlaying();
        if (golfBoard) {
            float aim = std::abs(in.pad.dx) > 20 ? std::fmax(-1.0f, std::fmin(1.0f, in.pad.dx / 127.0f)) : 0.0f;
            if (in.held & KEY_DLEFT) aim = -1.0f;
            if (in.held & KEY_DRIGHT) aim = 1.0f;
            levelGames.setGolfInput(aim, (in.down & KEY_A) != 0, (in.down & KEY_B) != 0);
            in.pad.dx = in.pad.dy = 0;
            in.down &= ~(KEY_A | KEY_B);
            in.held &= ~(KEY_A | KEY_B);
        }
        // InZone follows a complete owner snapshot. Only ordinary walking follows
        // LocalAvatar.trackAnimToSpeed here. Other scenes own their controls and clips.
        const bool sadWalk = netStarted && net.inZone() && net.ownStats().hp <= 0 && net.ownStats().maxHp > 0 &&
            !exclusivePanel && !racing.active() && !fishing.active() && transition.idle() &&
            !net.inTutorial() && !tutorial.active() && !tutorial.toonPosed() && !talk.locked() &&
            !shop.active() && !tailor.active() && !serviceClerks.active() && !cogInterior.active() &&
            !level.active() && squishAge < 0.0f && !water.swimming() && !player.onPlatform() &&
            !localToon.disguise() && !localToon.bodyLocked() && !localToon.actionActive();
        if (!racing.driving() && !moleThrown && !((level.active() && level.loadingAssets()) ||
                                   (cogInterior.active() && cogInterior.loadingAssets())))
            player.update(in, dt, sadWalk);
        if (moleThrown) {
            using LG = tt::world::LevelGames;
            const float t = int32_t(tt::net::plat::nowMs() - moleFlight.startMs) / 1000.0f - LG::kMoleFlightWait;
            const float* a = moleFlight.start;
            const float* b = moleFlight.end;
            if (t >= LG::kMoleFlightDur) { // postFunc: at endPos, walking again
                levelGames.endMoleFlight();
                player.reset(b[0], b[1], b[2], player.headingDeg());
            } else {
                const float ft = t > 0.0f ? t : 0.0f, u = ft / LG::kMoleFlightDur;
                const float x = a[0] + (b[0] - a[0]) * u, y = a[1] + (b[1] - a[1]) * u;
                player.place(x, y, a[2] + 50.0f * ft - 16.0f * ft * ft);
                const float* e = moleFlight.camEye;
                player.overrideCamera(FVec3_New(e[0] + x - a[0], e[1] + y - a[1], e[2]),
                                      FVec3_New(player.x(), player.y(), player.z()));
            }
        }
        if (golfBoard) { // __setCamera, and the Toon at toonPoints[index] facing H 180
            float eye[3], target[3], stand[3], heading;
            if (levelGames.golfView(eye, target, stand, &heading)) {
                player.place(stand[0], stand[1], stand[2]);
                player.setHeading(heading);
                player.overrideCamera(FVec3_New(eye[0], eye[1], eye[2]), FVec3_New(target[0], target[1], target[2]));
            }
        }
        if (level.active()) {
            const C3D_FVec eye = player.cameraEye();
            const float eyeXyz[3] = {eye.x, eye.y, eye.z};
            levelGames.setCameraEye(eyeXyz);
        }
        fishing.applyCamera();
        // ---- qafix: upstream NPC talk camera, with normal collision pull-in ----
        static u32 talkCameraNpc = 0;
        static bool talkCameraChoice = false;
        static float talkCameraAge = 0;
        static C3D_FVec talkFromEye{}, talkFromTarget{};
        const bool choiceCamera = talk.phase() == tt::quest::Talk::Phase::QuestChoice ||
                                  talk.phase() == tt::quest::Talk::Phase::TrackChoice;
        C3D_FVec talkEye, talkTarget;
        // Clerk movies (DistributedNPCClerk/Petclerk/KartClerk/Fisherman/PartyPerson/Tailor
        // PURCHASE_MOVIE_START) lerp the camera to the same pose as the quest talk. The tailor's
        // clothes GUI then cuts to face the toon with the tailor and its counter hidden; the
        // counter is baked into the interior mesh here, so the tailor keeps the clerk view.
        u32 cameraNpc = 0;
        bool haveTalkCamera = false;
        const float localHeight = localLook.valid() ? localLook.nametagHeight : 4.2f;
        if (talk.locked()) {
            cameraNpc = talk.npcDoId();
            haveTalkCamera = zoneActors.talkCamera(cameraNpc, choiceCamera, &talkEye, &talkTarget);
        } else if (shop.active() && shop.clerkDoId()) {
            cameraNpc = shop.clerkDoId();
            haveTalkCamera = zoneActors.talkCamera(cameraNpc, false, &talkEye, &talkTarget);
        } else if (serviceClerks.active() && serviceClerks.clerkDoId()) {
            cameraNpc = serviceClerks.clerkDoId();
            haveTalkCamera = zoneActors.talkCamera(cameraNpc, false, &talkEye, &talkTarget, localHeight);
        } else if (tailor.active() && tailor.tailorDoId()) {
            cameraNpc = tailor.tailorDoId();
            haveTalkCamera = zoneActors.talkCamera(cameraNpc, false, &talkEye, &talkTarget);
        }
        if (haveTalkCamera) {
            if (talkCameraNpc != cameraNpc || talkCameraChoice != choiceCamera) {
                talkCameraNpc = cameraNpc;
                talkCameraChoice = choiceCamera;
                talkCameraAge = 0;
                talkFromEye = player.cameraEye();
                talkFromTarget = player.cameraTarget();
                TT_LOG("talk camera: npc %lu choice %u", static_cast<unsigned long>(talkCameraNpc), unsigned(choiceCamera));
            }
            talkCameraAge = fminf(1.0f, talkCameraAge + dt);
            const float blend = 1 - (1 - talkCameraAge) * (1 - talkCameraAge);
            auto mixTalk = [blend](const C3D_FVec& a, const C3D_FVec& b) {
                return FVec3_New(a.x + (b.x-a.x)*blend, a.y + (b.y-a.y)*blend, a.z + (b.z-a.z)*blend);
            };
            player.overrideCameraCollide(mixTalk(talkFromEye, talkEye), mixTalk(talkFromTarget, talkTarget));
        } else {
            talkCameraNpc = 0;
        }
        // ---- end qafix ----
        // ---- tutorial ----
        // The QuestScript's staging: LOCK_LOCALTOON's scripted moves (tutorial_mickey's run in),
        // a one-off placement (FREE_LOCALTOON, or the POS of an unlocked Toon: quest_assign_101's
        // last pose, tutorial_blocker's spot by Flippy), the NPC the script moves (Flippy runs
        // off), and the camera in its parent's frame (render, the NPC or the local Toon).
        {
            using SV = tt::quest::ScriptVar;
            const u32 scriptNpc = tutorialSpeaker ? tutorialSpeaker : netStarted ? net.tutorialInterior().npcDoId : 0;
            if (tutorialSpeaker && tutorial.scriptId() == tt::quest::ScriptId::TutorialBlocker) {
                // Flippy is parented to render (NPCToons.BlockerPositions): the script's pose is his.
                if (tutorial.npcPosed()) {
                    const tt::quest::ScriptXform& n = tutorial.xform(SV::Npc);
                    zoneActors.setNpcPose(tutorialSpeaker, n.pos[0], n.pos[1], n.pos[2], n.hpr[0]);
                }
                if (tutorial.npcAnim().name[0])
                    zoneActors.setNpcAnim(tutorialSpeaker, tt::world::toonAnimByName(tutorial.npcAnim().name),
                                          tutorial.npcAnim().rate);
                if (tutorial.npcHidden()) zoneActors.setNpcHidden(tutorialSpeaker, true);
            }
            // quest_assign_101: LERP_HPR npc -50 0 0 0.5 turns Tutorial Tom to the door while he points at
            // it, LERP_HPR npc -0.068 back (his render heading is ~0, so the script's H is a turn from his
            // own heading). His right-hand / right-point clips are not in the 3DS Toon clip set.
            static u32 tomTurnNpc = 0;
            static float tomBaseH = 0.0f;
            if (scriptNpc && tutorial.scriptId() == tt::quest::ScriptId::QuestAssign101 && tutorial.npcPosed()) {
                float nx, ny, nz, nh;
                if (zoneActors.npcPose(scriptNpc, &nx, &ny, &nz, &nh)) {
                    if (tomTurnNpc != scriptNpc) {
                        tomTurnNpc = scriptNpc;
                        tomBaseH = nh;
                    }
                    zoneActors.setNpcPose(scriptNpc, nx, ny, nz, tomBaseH + tutorial.xform(SV::Npc).hpr[0]);
                }
            }
            const bool place = tutorial.takeToonPlace();
            if (tutorial.toonPosed() || place) {
                const tt::quest::ScriptXform& x = tutorial.xform(SV::LocalToon);
                player.reset(x.pos[0], x.pos[1], x.pos[2], x.hpr[0]);
            }
            // A parent node's world pose (x, y, z, heading); pitch and roll of parents are zero here.
            auto parentPose = [&](SV parent, float* p) {
                p[0] = p[1] = p[2] = p[3] = 0.0f;
                if (parent == SV::LocalToon) {
                    p[0] = player.x(), p[1] = player.y(), p[2] = player.z(), p[3] = player.headingDeg();
                    return true;
                }
                return parent != SV::Npc || zoneActors.npcPose(scriptNpc, &p[0], &p[1], &p[2], &p[3]);
            };
            SV wrtFrom = SV::None;
            if (tutorial.takeCameraWrt(&wrtFrom)) {
                // WrtParentInterval: keep the camera where it is in the world, now in the new frame.
                float a[4], b[4];
                const bool known = parentPose(wrtFrom, a) && parentPose(tutorial.cameraParent(), b);
                tt::quest::ScriptXform c = tutorial.xform(SV::Camera);
                const float ha = a[3] * kDegToRad, hb = b[3] * kDegToRad;
                const float wx = a[0] + c.pos[0] * cosf(ha) - c.pos[1] * sinf(ha);
                const float wy = a[1] + c.pos[0] * sinf(ha) + c.pos[1] * cosf(ha);
                const float dx = wx - b[0], dy = wy - b[1];
                c.pos[0] = dx * cosf(hb) + dy * sinf(hb);
                c.pos[1] = -dx * sinf(hb) + dy * cosf(hb);
                c.pos[2] += a[2] - b[2];
                c.hpr[0] += a[3] - b[3];
                if (known) tutorial.setCameraLocal(c);
            }
            if (tutorial.active() && tutorial.cameraStaged()) {
                const tt::quest::ScriptXform& c = tutorial.xform(SV::Camera);
                float pp[4];
                const bool known = parentPose(tutorial.cameraParent(), pp); // the NPC may not be generated yet
                const float ph = pp[3] * kDegToRad;
                const float h = ph + c.hpr[0] * kDegToRad, p = c.hpr[1] * kDegToRad;
                const C3D_FVec eye = FVec3_New(pp[0] + c.pos[0] * cosf(ph) - c.pos[1] * sinf(ph),
                                               pp[1] + c.pos[0] * sinf(ph) + c.pos[1] * cosf(ph), pp[2] + c.pos[2]);
                if (known)
                    player.overrideCamera(eye, FVec3_New(eye.x - sinf(h) * cosf(p) * 10.0f,
                                                         eye.y + cosf(h) * cosf(p) * 10.0f, eye.z + sinf(p) * 10.0f));
            }
        }
        // ---- end tutorial ----
        if (trolley.seated() || minigame.inScene() || golf.active()) {
            float sx, sy, sz, sh;
            C3D_FVec eye, target;
            if (golf.active()) {
                golf.toonPose(&sx, &sy, &sz, &sh);
                golf.camera(&eye, &target);
            } else if (minigame.inScene()) {
                minigame.toonPose(&sx, &sy, &sz, &sh);
                minigame.camera(&eye, &target);
            } else {
                trolley.seatPose(&sx, &sy, &sz, &sh);
                trolley.camera(&eye, &target);
            }
            player.reset(sx, sy, sz, sh);
            player.overrideCamera(eye, target);
        }
        remoteToons.clearBattlePoses();
        // Change the lens in the same frame as the sampled camera, before
        // culling. Release it on movies, travel and interrupted battles.
        const float inputLens = battle.inBattle() ? battle.camera().inputFovY() : 0.0f;
        struct InputLensGuard {
            tt::render::Renderer& scene;
            bool active;
            ~InputLensGuard() { if (active) scene.setFovY(0); }
        } inputLensGuard{renderer, inputLens > 0};
        if (inputLens > 0) renderer.setFovY(inputLens);
        if (battle.inBattle()) {
            tt::world::BattleActorPose lp;
            if (battle.localPose(&lp)) player.reset(lp.x, lp.y, lp.z, lp.h);
            // The other Toons in our battle follow the same movie (DistributedBattle on every client).
            for (int i = 0; i < battle.numToonPoses(); ++i) {
                const tt::world::BattleActorPose& tp = battle.toonPose(i);
                if (tp.doId == net.avatarId() || tp.hidden) continue;
                const bool clip = tp.anim >= tt::world::kBattleAnimClip0 &&
                                  tp.anim < tt::world::kBattleAnimClip0 + tt::world::kNumBattleClips;
                const int ci = tp.anim - tt::world::kBattleAnimClip0;
                const tt::world::ToonAnim anim = clip ? tt::world::toonAnimByName(tt::world::kBattleClipNames[ci])
                                                      : static_cast<tt::world::ToonAnim>(tp.anim);
                remoteToons.setBattlePose(tp.doId, tp.x, tp.y, tp.z + tp.hop, tp.h, anim,
                                          clip && ci != tt::world::kClipVictory, tp.clipStartMs);
            }
            float ex, ey, ez, tx, ty, tz;
            battle.cameraEye(&ex, &ey, &ez);
            battle.cameraTarget(&tx, &ty, &tz);
            player.overrideCamera(FVec3_New(ex, ey, ez), FVec3_New(tx, ty, tz));
        }
        // ---- tutorial ---- playTutorialReward_3: camera.setPosHpr(render, 34, 19.88, 3.48, -90, -2.36, 0),
        // localAvatar.setPosHpr(40.31, 22.0, -0.47, 150, ...)
        if (tutorialReward.staged()) {
            using TR = tt::world::TutorialReward;
            player.reset(TR::kToonPos[0], TR::kToonPos[1], TR::kToonPos[2], TR::kToonPos[3]);
            const float h = TR::kCamH * kDegToRad, p = TR::kCamP * kDegToRad;
            const C3D_FVec eye = FVec3_New(TR::kCamPos[0], TR::kCamPos[1], TR::kCamPos[2]);
            player.overrideCamera(eye, FVec3_New(eye.x - sinf(h) * cosf(p) * 10.0f, eye.y + cosf(h) * cosf(p) * 10.0f,
                                                 eye.z + sinf(p) * 10.0f));
        }
        // ---- render: fixed views for before/after comparisons (autotest "view: <name>") ----
        // The near views (compare_views' r11 texture-detail baselines) keep the lens r11 was shot
        // with, 55 degrees vertical before 7311b93's stock 40.2; the others, whose sky boxes were
        // set on the stock lens, keep the game's.
        static bool viewLens = false;
        const bool viewStep = autotest.active() && !strncmp(autotest.label(), "view: ", 6);
        if (!viewStep && viewLens) {
            renderer.setFovY(0.0f);
            viewLens = false;
        }
        if (viewStep && transition.idle()) {
            // Test-only: teleport to the view's zone, stand the toon at a fixed pose, and pin the
            // camera to a fixed eye/target so every build shoots exactly the same frame.
            struct View { const char* name; u32 zone; float eye[3], target[3], toon[4]; bool r11Lens; };
            static const View kViews[] = {
                {"ttc_near", 2000, {-79.2f, -78.1f, 5.5f}, {-82.8f, -91.6f, 5.0f}, {-81.5f, -86.8f, 1.0f, 165.0f}, true},
                {"ttc_mid", 2000, {68.7f, 1.0f, 12.5f}, {113.7f, 1.0f, 10.0f}, {75.7f, 1.0f, 5.0f, -90.0f}, false},
                {"ttc_far", 2000, {112.0f, -135.0f, 30.0f}, {0.0f, 130.0f, 0.0f}, {101.0f, -117.0f, 5.0f, 19.0f}, false},
                {"ttc_tree", 2000, {-30.0f, 30.0f, 6.0f}, {-80.0f, 40.0f, 3.0f}, {-38.0f, 31.6f, 1.0f, 100.0f}, false},
                {"street_near", 2100, {-123.0f, -115.0f, 5.0f}, {-137.0f, -115.0f, 6.0f}, {-130.0f, -115.0f, 0.5f, 90.0f}, true},
                {"street_far", 2100, {-112.0f, -105.0f, 10.0f}, {-118.0f, -250.0f, 4.0f}, {-112.0f, -112.0f, 0.5f, 180.0f}, false},
                {"dd_near", 1000, {-108.0f, -28.0f, 11.0f}, {-122.0f, -28.0f, 10.0f}, {-115.0f, -28.0f, 6.0f, 90.0f}, true},
                {"dd_far", 1000, {-110.0f, -40.0f, 14.0f}, {20.0f, 110.0f, 5.0f}, {-112.0f, -33.0f, 6.0f, -40.0f}, false},
            };
            // Placed once per (step, zone): a teleport's arrival puts the toon at the drop point.
            static const char* placedLabel = nullptr;
            static u32 placedZone = 0;
            for (const View& v : kViews) {
                if (strcmp(autotest.label() + 6, v.name)) continue;
                renderer.setFovY(v.r11Lens ? kViewFovYDeg : 0.0f);
                viewLens = true;
                if (place.zoneId() / 100 != v.zone / 100) {
                    if (!uiState.teleportRequest) uiState.teleportRequest = v.zone;
                    break;
                }
                if (placedLabel != autotest.label() || placedZone != place.zoneId()) {
                    player.reset(v.toon[0], v.toon[1], v.toon[2], v.toon[3]);
                    placedLabel = autotest.label();
                    placedZone = place.zoneId();
                    TT_LOG("view: %s in zone %u", v.name, static_cast<unsigned>(place.zoneId()));
                }
                player.overrideCamera(FVec3_New(v.eye[0], v.eye[1], v.eye[2]),
                                      FVec3_New(v.target[0], v.target[1], v.target[2]));
                // The zone plan every 8 s (chunk:lod/choice, '*' drawn), to compare Old and New.
                static u64 viewPlanAt = 0;
                if (osGetTime() >= viewPlanAt && place.streamed()) {
                    char plan[768];
                    const int len = std::min<int>(place.zone().describePlan(plan, sizeof(plan)),
                                                  static_cast<int>(sizeof(plan)) - 1);
                    for (int at = 0; at < len; at += 200)
                        TT_LOG("view: %s plan%s %.200s", v.name, at ? "+" : ":", plan + at);
                    viewPlanAt = osGetTime() + 8000;
                }
                break;
            }
        }
        // ---- end render views ----
        // ---- autotest poses: "pose <zone> <eye> <target> <toon xyz h>" lines, held by "pose: N" ----
        if (const tt::autotest::Pose* p = autotest.active() && transition.idle() ? autotest.pose() : nullptr) {
            static const char* posedLabel = nullptr;
            static u32 posedZone = 0;
            // Streets change zone id per cell; an interior (branch + 500 + block) must match exactly.
            const bool interior = p->zone % 1000 >= 500;
            if (interior ? place.zoneId() != p->zone : place.zoneId() / 100 != p->zone / 100) {
                if (!uiState.teleportRequest) uiState.teleportRequest = p->zone;
            } else {
                if (posedLabel != autotest.label() || posedZone != place.zoneId()) {
                    player.reset(p->toon[0], p->toon[1], p->toon[2], p->toon[3]);
                    posedLabel = autotest.label();
                    posedZone = place.zoneId();
                    TT_LOG("%s in zone %u", autotest.label(), static_cast<unsigned>(place.zoneId()));
                }
                // Zone plan once every 8 s of a pose, to read LOD and frame-cap decisions from the log.
                static u64 planLogAt = 0;
                if (osGetTime() >= planLogAt && place.streamed()) {
                    char plan[768];
                    const int len = std::min<int>(place.zone().describePlan(plan, sizeof(plan)),
                                                  static_cast<int>(sizeof(plan)) - 1);
                    // A log line holds 256 bytes; a Cog HQ plan runs past that.
                    for (int at = 0; at < len; at += 200)
                        TT_LOG("%s plan%s %.200s", autotest.label(), at ? "+" : ":", plan + at);
                    planLogAt = osGetTime() + 8000;
                }
                // An eye equal to the target keeps the follow camera (shots of the stock camera).
                if (p->eye[0] != p->target[0] || p->eye[1] != p->target[1] || p->eye[2] != p->target[2])
                    player.overrideCamera(FVec3_New(p->eye[0], p->eye[1], p->eye[2]),
                                          FVec3_New(p->target[0], p->target[1], p->target[2]));
            }
        }
        // ---- end autotest poses ----
        if (player.onPlatform() != boatRider) boat.setRider(boatRider = player.onPlatform());
        float animRate = 1.0f;
        // A raised green is positioned by the course. Testing its height
        // against the flat lobby floor would put the golfer into a jump.
        tt::world::ToonAnim anim = golf.active() ? tt::world::kAnimNeutral : player.animState(&animRate);
        if (tutorial.toonPosed() && tutorial.toonAnim().name[0]) { // LOOP_ANIM localToon "run" / "neutral"
            anim = !strcmp(tutorial.toonAnim().name, "run") ? tt::world::kAnimRun : tt::world::kAnimNeutral;
            animRate = 1.0f;
        }
        // ---- water: swimming in Donald's Dock / Acorn Acres (world/water.*) ----
        if (place.zoneId() != water.zone()) water.setZone(place.zoneId(), renderer, place.soundPreview());
        const bool swimming = !golf.active() && !battle.inBattle() && !featureBusyForWater(fishing.active(), trolley.seated(),
                                                                       minigame.inScene(), transition.active()) &&
                              water.update(player.x(), player.y(), player.z(), player.cameraEye().z,
                                           anim != tt::world::kAnimNeutral, netStarted ? &net : nullptr, renderer);
        if (swimming) anim = tt::world::kAnimSwim; // Toon.enterSwim loops 'swim'
        // ---- end water ----
        // In battle the movie picks the clip (and the autotest's "clip: *" steps play one).
        const bool clipTest = autotest.active() && !strncmp(autotest.label(), "clip: ", 6);
        const bool featureAnimation = fishing.active() || trolley.seated() || minigame.inScene() ||
            transition.active();
        if (!racing.driving() && !battle.inBattle() && !clipTest && !featureAnimation && !localToon.actionActive()) {
            // Keep the raw motion for footsteps and setSmStop. Sad-neutral is still idle.
            const auto clip = sadWalk && !player.onPlatform() ? tt::world::Player::sadGait(anim, &animRate) : anim;
            localToon.play(clip, animRate);
        }
        // Fixed-camera autotest steps pin the same neutral frame, so Old and New grabs
        // (and before/after shots) do not catch different points of the idle cycle.
        if (autotest.active() && !battle.inBattle() &&
            (!strncmp(autotest.label(), "view: ", 6) || !strncmp(autotest.label(), "pose: ", 6)))
            localToon.hold(tt::world::kAnimNeutral, 0.0f);
        // ---- racing2 ----
        if (racing.driving())
            racing.animate(localToon);
        // ---- end racing2 ----
        if (battle.inBattle()) { // the battle movie animates the toon
            if (!battleClips.count && localLook.ready()) {
                battleClips.load(localLook, tt::world::kBattleClipNames, tt::world::kNumBattleClips);
            }
            tt::world::BattleActorPose lp;
            if (battle.localPose(&lp)) {
                if (lp.anim >= tt::world::kBattleAnimClip0) {
                    const int clip = lp.anim - tt::world::kBattleAnimClip0;
                    localToon.playClip(&battleClips, clip, clip == tt::world::kClipVictory);
                } else {
                    localToon.play(static_cast<tt::world::ToonAnim>(lp.anim), 1.0f);
                }
            }
        } else if (autotest.active() && !strncmp(autotest.label(), "clip: ", 6)) {
            // Test-only: play one battle clip on the local toon ("clip: throw", ...).
            if (!battleClips.count && localLook.ready()) {
                battleClips.load(localLook, tt::world::kBattleClipNames, tt::world::kNumBattleClips);
            }
            for (int i = 0; i < tt::world::kNumBattleClips; i++) {
                if (!strcmp(autotest.label() + 6, tt::world::kBattleClipNames[i])) localToon.playClip(&battleClips, i, true);
            }
        } else if (battleClips.count) {
            localToon.play(tt::world::kAnimNeutral, 1.0f);
            // ToonClipSet drops only a count and a non-owning look pointer.
            // ToonCache recycles the actual poses after FrameBegin.
            battleClips.unload();
        }
        if(!battle.inBattle() && !clipTest) {
            localToon.setHeadOnly(false);localToon.setBodyPose(swimming ? -89.0f : 0.0f); // Toon.enterSwim
            if(minigame.inScene()) minigame.applyAnimation(localToon);
            else if(trolley.seated()) trolley.applyAnimation(localToon,tt::net::plat::nowMs());
            else if(fishing.active()) fishing.applyAnimation(localToon);
            else if(transition.active()) {
                transition.applyAnimation(localToon, dt);
            }
        }
        if (anim != loggedAnim) { // anim changes are rare; useful when checking stairs/falls
            TT_LOG("player: anim %d at %.1f,%.1f,%.2f (ground %.2f)", int(anim), double(player.x()), double(player.y()),
                   double(player.z()), double(player.groundZ()));
            loggedAnim = anim;
        }
        if (anim != footstepAnim) {
            // LocalAvatar: looping walk/run footsteps follow the motion state; none while airborne.
            tt::audio::stopVoice(footsteps);
            footsteps = tt::audio::kNoVoice;
            if (anim == tt::world::kAnimWalk) footsteps = tt::audio::playSfx(sfxWalk, 1.0f, 0.0f, true);
            if (anim == tt::world::kAnimRun) footsteps = tt::audio::playSfx(sfxRun, 1.0f, 0.0f, true);
            footstepAnim = anim;
        }
        localToon.update(dt);
        if(localToon.popEmoteFinished() && netStarted) net.sendEmote(-1);
        tt::prof::lap(tt::prof::kPlayer);

        // Streets stream per visgroup; crossing into another server cell changes interest.
        // The draw cap follows this camera, so chunks behind the toon do not spend it.
        place.setCamera(player.cameraEye(), player.cameraTarget(), renderer.fovY());
        place.update(player.x(), player.y(), player.z(), onStreetCell, nullptr);
        // ---- tutorial: the server owns our tutorial zones (enterTutorial). A street-cell change
        // from the start zone's playground would move us out of Tutorial Tom's interior before
        // its place loads, and the tutorial street is a single cell anyway. ----
        // A Cog building / facility elevator moves us to a zone off this street while the street
        // stays loaded underneath; a cell change there would pull us back out of the building.
        if (gStreetCell.pending && (!netStarted || place.kind() != tt::world::PlaceKind::Street ||
                                    net.tutorialZones().active())) {
            gStreetCell.pending = false;
        } else if (gStreetCell.pending && netStarted && net.inZone() &&
                   net.zoneId() - net.zoneId() % 100 != u32(gStreetCell.cell - gStreetCell.cell % 100)) {
            gStreetCell.pending = false;
        } else if (gStreetCell.pending && net.inZone()) {
            // A tunnel can already name the entry cell. Its neighbouring visgroups
            // still need interest, even with no location change.
            if (net.changeStreetCell(gStreetCell.cell, gStreetCell.zones, gStreetCell.count)) {
                gStreetCell.pending = false;
            }
        }

        // Tunnels and building doors (QuietZone zone change). The new zone loads first, so
        // DNA-anchored objects (NPCs, doors) find their anchors when they generate.
        // Test the collided feet first. The unpushed probe can pass through a wall into a
        // tunnel trigger (a run out of battle, or a walk along a wall) and zone-change.
        // Use the probe only when the step does not cross a camera wall, so a flush door
        // still touches its trigger.
        static bool blockExitUntilClear = false;
        tt::world::Exit exitHere = place.exitAt(player.x(), player.y(), player.z());
        if (exitHere.kind == tt::world::Exit::None) {
            const float px = player.probeX(), py = player.probeY();
            const float dx = px - player.x(), dy = py - player.y();
            bool crossed = false;
            if (dx * dx + dy * dy > 1.0e-6f && place.collision().loaded()) {
                float hitT = 1.0f;
                const float z = player.z() + tt::world::kToonRadius;
                crossed = place.collision().cameraRaycast(tt::world::Vec3{player.x(), player.y(), z},
                                                          tt::world::Vec3{px, py, z}, &hitT) &&
                          hitT < 0.98f;
            }
            if (!crossed) exitHere = place.exitAt(px, py, player.z());
        }
        if (battle.active()) blockExitUntilClear = true;
        else if (blockExitUntilClear && exitHere.kind == tt::world::Exit::None) blockExitUntilClear = false;
        if (blockExitUntilClear) exitHere = {};
        // setToSuit stashes a Cog-owned block's Toon building, door and all.
        if (netStarted && exitHere.kind == tt::world::Exit::Door && !strncmp(exitHere.name, "tb", 2) &&
            cogBuildings.blockOwned(net, static_cast<u32>(strtoul(exitHere.name + 2, nullptr, 10)), tt::net::plat::nowMs()))
            exitHere = {};
        u32 travelTarget = 0;
        // An elevator ride has moved us off this street (Cog building / facility zone) while the
        // street stays loaded underneath: its door triggers are not ours to use.
        const bool offPlaceZone = netStarted && net.inZone() && place.kind() == tt::world::PlaceKind::Street &&
                                  !net.tutorialZones().onStreetBranch(net.zoneId(), place.zoneId());
        if (transition.active() || minigame.active() || trolley.seated() || battle.active() || cogInterior.active() ||
            offPlaceZone) {
            // A transition is running, we are on the trolley / away at a minigame, or in a battle or
            // a Cog building (DistributedSuitInterior has no doors; its elevator is the only way
            // out): no exits. The Cog floor shares the toon interior's zone id, not its doors.
        // ---- tutorial ----
        } else if (netStarted && net.inTutorial() && place.zoneId() == tt::world::kTutorialStreet &&
                   exitHere.kind == tt::world::Exit::Tunnel) {
            // No lastExitZone guard: the tutorial tunnel is linktunnel_tt_0 (target zone 0, which is
            // also lastExitZone off every trigger), and nothing arrives through it to bounce back.
            // TutorialStreet.handleEnterTunnel posts stopTutorial before TTStreet starts the
            // normal TTC tunnel.  allDone tears down dynamic objects; the next location is TTC.
            if (net.sendTutorialAllDone()) {
                tutorial.stop();
                tt::ui::cancelTutorialArtPreparation();
                travelTarget = tt::world::kToontownCentral;
                TT_LOG("tutorial: tunnel exit to Toontown Central");
            }
        // ---- end tutorial ----
        } else if (exitHere.kind != tt::world::Exit::None && exitHere.targetZone != lastExitZone) {
            if (!tt::world::Place::available(exitHere.targetZone)) {
                snprintf(toastBuf, sizeof(toastBuf), "Zone %lu isn't installed yet. Coming soon!",
                         static_cast<unsigned long>(exitHere.targetZone));
                TT_LOG("place: exit %s -> zone %lu (not installed)", exitHere.name,
                       static_cast<unsigned long>(exitHere.targetZone));
                toast = toastBuf;
                toastAge = 0.0f;
            } else {
                travelTarget = exitHere.targetZone;
                TT_LOG("place: exit %s -> zone %lu (%s)", exitHere.name, static_cast<unsigned long>(travelTarget),
                       netStarted ? "online" : "offline");
            }
        }
        if (uiState.playgroundRequest) {
            uiState.playgroundRequest = false;
            uiState.teleportFromMap = false;
            uiState.teleportRequest = place.kind() == tt::world::PlaceKind::Playground
                                          ? 0 : tt::world::hoodOf(place.zoneId());
            TT_LOG("map: playground from %u -> %u", unsigned(place.zoneId()), uiState.teleportRequest);
        }
        if (uiState.teleportRequest && (minigame.active() || trolley.seated() || battle.active())) {
            // The Shticker Book (and its map teleport) is disabled on the trolley, in a minigame
            // or its gag purchase, and in battle upstream; leaving here would strand the session.
            TT_LOG("teleport to %lu refused (busy)", static_cast<unsigned long>(uiState.teleportRequest));
            uiState.teleportRequest = 0;
        } else if (uiState.teleportRequest && transition.idle()) {
            // Map tab teleport to a playground (upstream: Shticker Book map page).
            if (tt::world::Place::available(uiState.teleportRequest)) {
                if (uiState.teleportFromMap && netStarted) net.sendCheckTeleportAccess(uiState.teleportRequest);
                transition.startTeleportOut(uiState.teleportRequest, player, netStarted ? &net : nullptr);
            }
            uiState.teleportRequest = 0;
        } else if (travelTarget && transition.idle()) {
            const bool leavingLevel = level.active();
            if ((travelTarget != place.zoneId() || leavingLevel) && (!netStarted || net.inZone())) {
                if (exitHere.kind == tt::world::Exit::Door) {
                    u32 doorDoId = 0;
                    if (netStarted) {
                        u32 block = 0;
                        if (!strncmp(exitHere.name, "sz", 2) || !strncmp(exitHere.name, "tb", 2)) {
                            block = static_cast<u32>(strtoul(exitHere.name + 2, nullptr, 10));
                        } else if (place.kind() == tt::world::PlaceKind::Interior) {
                            block = place.zoneId() % 100;
                        }
                        const u8 doorIndex = exitHere.doorIndex < 0 ? 0 : static_cast<u8>(exitHere.doorIndex);
                        if (block > 0) {
                            doorDoId = net.findDoor(block, doorIndex);
                        } else if (!strncmp(exitHere.name, "cogdoor_", 8)) {
                            // DistributedCogHQDoor.requestEnter: a locked courtyard door rejects a
                            // Toon without the department's complete Cog disguise.
                            const char* index = strchr(exitHere.name + 8, '_');
                            if (index) doorDoId = net.findCogDoor(static_cast<u8>(strtoul(index + 1, nullptr, 10)));
                        }
                    }
                    transition.startDoorOut(travelTarget, exitHere, player, place, doorDoId, netStarted ? &net : nullptr);
                } else {
                    transition.startTunnelOut(travelTarget, exitHere, player, place, netStarted ? &net : nullptr);
                }
            }
        }
        if (transition.active() || battle.active() || trolley.seated() || minigame.active() ||
            racing.active() || golf.active() || cogInterior.active() || level.active()) {
            // Do not queue a tap during a movie or honor a late estate reply
            // after a door, tunnel or other activity has taken over.
            uiState.homeRequest = false;
            if (netStarted) net.cancelHome();
        } else if (uiState.homeRequest) {
            if (!netStarted || !net.requestHome()) {
                // Stock Open Toontown never generates an EstateManager (its estate AI classes
                // are empty stubs), so there is no home to go to on that server.
                toast = netStarted ? "Estates aren't available on this server." : "Go Home needs an online game.";
                if (autotest.active()) TT_LOG("map: Home unavailable (%s)", netStarted ? "server" : "offline");
                toastAge = 0.0f;
            }
            uiState.homeRequest = false;
        }
        uiState.teleportRequest = 0;
        uiState.teleportFromMap = false;

        transition.update(dt, player, place, netStarted ? &net : nullptr);
        if (bundled && heapRep.heap >= tt::mem::kHeapBudget && !transition.readyToLoad()) {
            const u32 destination = transition.departing() ? transition.targetZone() : 0;
            // Keep the one matching ticket until the authoritative enter
            // event below. An unrelated assignment takes the normal path.
            const bool shop = preparingIntro && !destination && netStarted && net.inZone() &&
                net.tutorialZones().active() &&
                net.tutorialZones().toCanonical(net.zoneId()) == tt::world::kTutorialShop;
            if (preparingIntro && !shop) tutorialChar.cancelPreview();
            preparingIntro = false;
            if (!shop) place.preview(destination, trolley.retainedZone(), tt::audio::available());
            if (musicDestination != destination) {
                sky.preview(destination);
                rewardMusic = false; // travel takes ownership of the prefix slot
                tt::audio::cancelPreparedMusic();
                musicDestination = destination;
                if (destination && changesTrack(place.zoneId(), destination)) {
                    char path[80];
                    musicPath(path, destination, tt::world::placeKind(destination));
                    tt::audio::prepareMusic(path);
                }
            }
        }
        const char* doorReject = nullptr;
        if (transition.takeDoorReject(&doorReject) && doorReject) {
            toast = doorReject;
            toastAge = 0.0f;
        }

        // finishLoading used to upload every chunk before the next frame. Zone::update
        // now uploads about 10 ms per frame. The loading card stays up until the chunks
        // covering most of the screen have a mesh; near upgrades of those chunks start
        // while the rest of the cone is still reading. This path does not call finishLoading.
        if (transition.readyToLoad()) {
            auto readyToReveal = [&]() {
                // A delayed optional prop must never hold the card indefinitely.
                // Use the same synchronous fallback as an unavailable worker.
                // Let the wings upload while scenery reads are in flight.
                const bool ready = place.streamReady();
                transition.pumpHqDoors();
                const bool wings = butterflies.finishLoading(ready);
                return ready && wings && animProps.finishLoading(osGetTime() - zoneStreamT0 >= 2000)
                    && !cogBuildings.loading();
            };
            auto finishZoneStream = [&]() {
                const tt::world::Exit arrivalExit = place.exitAt(zoneAx, zoneAy, zoneAz);
                lastExitZone = arrivalExit.kind != tt::world::Exit::None ? arrivalExit.targetZone : zoneFrom;
                if (changesTrack(zoneFrom, zoneDest)) playPlaceMusic(zoneDest);
                tt::audio::cancelPreparedMusic();
                musicDestination = 0;
                loadAmbient(zoneDest, place.soundPreview());
                transition.notifyLoaded(zoneDest, place, player, netStarted ? &net : nullptr);
                const u32 playable = static_cast<u32>(osGetTime() - zoneT0);
                const u32 streamMs = static_cast<u32>(osGetTime() - zoneStreamT0);
                tt::loadprof::notePlayable(playable);
                tt::loadprof::noteStream(streamMs);
                tt::loadprof::report(latestLoadProfile, sizeof(latestLoadProfile));
                TT_LOG("load: zone %lu stream %u ms, playable %u ms\n%s", static_cast<unsigned long>(zoneDest),
                       static_cast<unsigned>(streamMs), static_cast<unsigned>(playable),
                       latestLoadProfile);
                // The card was on the previous frame. Free its textures after the next
                // FrameBegin fence instead of a frameSync here: the sync, the music and
                // ambient loads and the load profile write made one 100 ms card-drop frame.
                releaseZoneCard = true;
                zonePhase = ZonePhase::Idle;
                // The continue below skips the lap at the bottom of the frame, and the
                // unlapped tail was logged as a hitch ("other") on the card drop.
                tt::prof::lap(tt::prof::kPlace);
            };
            if (zonePhase == ZonePhase::Idle) {
                // Present the loading screen before opening the destination.
                zoneDest = transition.targetZone();
                zoneFrom = transition.fromZone();
                zoneT0 = osGetTime();
                place.zone().pauseReads();
                // Try the normal detail ring again on a new visit. Never
                // oscillate between rings during a continuous camera pan.
                pressure = {};
                if (tt::render::baseQuality().constrained) {
                    tt::render::setActiveQuality(false, true);
                    if (tt::world::placeKind(zoneDest) != tt::world::PlaceKind::Interior)
                        tt::render::setPlaceFar(tt::world::cameraFar(zoneDest));
                }
                // FrameBegin waits after the simulation. The first card
                // upload and the next update therefore share a refresh.
                // An interior with only file bytes still needs a model
                // upload. Give it a separate refresh just like an exterior.
                zonePhase = bundled && tt::gpu::highFrameRate() &&
                                    !tt::world::Place::interiorReady(zoneDest)
                                ? ZonePhase::PrepareCard : ZonePhase::Cover;
                TT_LOG("load: cover zone %lu", static_cast<unsigned long>(zoneDest));
            } else if (zonePhase == ZonePhase::PrepareCard) {
                zonePhase = ZonePhase::Cover;
            } else if (zonePhase == ZonePhase::Cover && !place.zone().pauseReads() &&
                       osGetTime() - zoneT0 < 250) {
                // Keep drawing and servicing the network while the old
                // zone finishes its last read. A slow card still goes
                // through the normal blocking join before any teardown.
            } else if (zonePhase == ZonePhase::Cover) {
                // Retire geometry after the GPU queue completes. FrameBegin
                // handles display pacing at both rates, including the
                // second refresh at 30 Hz.
                tt::gpu::fenceForZoneLoad();
                remoteToons.clear();
                const u32 previous = place.zoneId();
                tt::data::SnapshotBytes exterior;
                if (place.load(zoneDest, &exterior)) {
                    if (level.active()) {
                        TT_LOG("level: left for zone %u", unsigned(zoneDest));
                        level.shutdown();
                    }
                    syncZoneSystems(bundled, &exterior);
                    place.arrival(zoneFrom, &zoneAx, &zoneAy, &zoneAz, &zoneAh);
                    player.setCollision(&place.collision());
                    player.reset(zoneAx, zoneAy, zoneAz, zoneAh);
                    if (netStarted) handoff.loaded(net, zoneDest);
                    zoneStreamT0 = osGetTime();
                    place.setCamera(player.cameraEye(), player.cameraTarget(), renderer.fovY());
                    place.beginStreaming(zoneAx, zoneAy, zoneAz, onStreetCell, nullptr);
                    if (readyToReveal()) {
                        finishZoneStream();
                        continue;
                    }
                    zonePhase = ZonePhase::Streaming;
                } else {
                    if (handoff.relocating()) {
                        // No usable previous map: the activity no longer exists.
                        TT_LOG("load: failed to restore zone %u after reconnect", unsigned(zoneDest));
                        handoff.cancel();
                        transition.reset();
                        abandonZoneLoad();
                        tt::audio::cancelPreparedMusic();
                        musicDestination = 0;
                        net.disconnect();
                        netStarted = false;
                        frontEnd.reset();
                        inFrontEnd = true;
                        continue;
                    }
                    // The departure movie moved the player through the door. Never resume
                    // there, or keep a pointer into a collision world just unloaded.
                    player.setCollision(nullptr);
                    place.zone().resumeReads();
                    if (place.load(previous)) {
                        syncZoneSystems();
                        place.arrival(zoneDest, &zoneAx, &zoneAy, &zoneAz, &zoneAh);
                        player.setCollision(&place.collision());
                        player.reset(zoneAx, zoneAy, zoneAz, zoneAh);
                        place.setCamera(player.cameraEye(), player.cameraTarget(), renderer.fovY());
                        place.beginStreaming(zoneAx, zoneAy, zoneAz, onStreetCell, nullptr);
                    }
                    blockExitUntilClear = true;
                    toast = "Could not load the destination.";
                    toastAge = 0.0f;
                    TT_LOG("load: failed zone %u, restored %u", unsigned(zoneDest), unsigned(place.zoneId()));
                    sky.preview(0);
                    tt::audio::cancelPreparedMusic();
                    musicDestination = 0;
                    transition.reset();
                    ::tt::gpu::frameSync();
                    zoneLoad.release();
                    zonePhase = ZonePhase::Idle;
                }
            } else if (place.streamReady() || zonePhase == ZonePhase::Streaming) {
                place.setCamera(player.cameraEye(), player.cameraTarget(), renderer.fovY());
                place.update(zoneAx, zoneAy, zoneAz, onStreetCell, nullptr);
                if (readyToReveal()) {
                    finishZoneStream();
                    continue;
                }
            }
        } else if (zonePhase != ZonePhase::Idle) {
            abandonZoneLoad();
        }
        if (!transition.active()) {
            lastExitZone = exitHere.kind != tt::world::Exit::None ? exitHere.targetZone : 0;
        }
        toastAge += dt;
        if (toastAge > 3.0f) toast = nullptr;

        tt::prof::lap(tt::prof::kPlace);
        // ---- tutorial ----
        // enterTutorial can arrive while the front end still owns the event queue, so the world
        // loads Tutorial Tom's interior (or whichever tutorial place the server has us in) here.
        if (netStarted && net.tutorialZones().active()) {
            static u32 tutorialDiagMs = 0;
            const u32 diagNow = tt::net::plat::nowMs();
            if (diagNow - tutorialDiagMs > 2000 &&
                place.zoneId() != net.tutorialZones().toCanonical(net.zoneId())) {
                tutorialDiagMs = diagNow;
                TT_LOG("tutorial: place %lu, server zone %lu -> %lu, in zone %d, transition idle %d",
                       static_cast<unsigned long>(place.zoneId()), static_cast<unsigned long>(net.zoneId()),
                       static_cast<unsigned long>(net.tutorialZones().toCanonical(net.zoneId())),
                       net.inZone() ? 1 : 0, transition.idle() ? 1 : 0);
            }
        }
        if (netStarted && net.inZone() && net.tutorialZones().active() && transition.idle()) {
            const u32 canonical = net.tutorialZones().toCanonical(net.zoneId());
            if (tt::world::TutorialZones::isTutorialPlace(canonical) && place.zoneId() != canonical)
                loadTutorialPlace(net.zoneId());
        }
        // ---- end tutorial ----
        if (netStarted) {
            const u32 nowMs = tt::net::plat::nowMs();
            net.update(nowMs);
            if (net.takeHomeFailure()) {
                toast = "Couldn't go home. Try again!";
                toastAge = 0.0f;
            }
            tt::net::Event ev;
            while (net.pollEvent(ev)) {
                if (ev.type == tt::net::EventType::EnteredZone) motion.refresh();
                // ---- tutorial ----
                if (ev.type == tt::net::EventType::TutorialEnter) {
                    loadTutorialPlace(net.zoneId());
                } else if (ev.type == tt::net::EventType::TutorialInterior) {
                    tutorialSpeaker = 0;
                    tutorial.start(tt::quest::ScriptId::TutorialMickey, localToonFemale(net));
                } else if (ev.type == tt::net::EventType::BlockerMovie) {
                    tt::net::Client::BlockerMovie movie;
                    while (net.pollBlockerMovie(movie)) {
                        if (movie.avId == net.avatarId() && movie.mode == 1) {
                            tutorialSpeaker = movie.npcDoId;
                            tutorialBlockerPlayed = true;
                            tutorial.start(tt::quest::ScriptId::TutorialBlocker, localToonFemale(net));
                            tt::quest::ScriptXform flippy; // his LERP_POS / LERP_HPR start where he stands
                            if (zoneActors.npcPose(movie.npcDoId, &flippy.pos[0], &flippy.pos[1], &flippy.pos[2],
                                                   &flippy.hpr[0]))
                                tutorial.seedNpc(flippy);
                        }
                    }
                } else if (ev.type == tt::net::EventType::Quests && autotest.tutorialPath()) {
                    const tt::net::OwnQuests& quests = net.ownQuests();
                    TT_LOG("tutorial: quest update %d carried", quests.count);
                    for (int i = 0; i < quests.count; ++i) {
                        TT_LOG("tutorial: quest %lu from %lu to %lu progress %lu",
                               static_cast<unsigned long>(quests.quests[i].questId),
                               static_cast<unsigned long>(quests.quests[i].fromNpc),
                               static_cast<unsigned long>(quests.quests[i].toNpc),
                               static_cast<unsigned long>(quests.quests[i].progress));
                    }
                }
                // ---- end tutorial ----
                remoteToons.handleEvent(ev, net);
                if (ev.type == tt::net::EventType::Chat) { // the Chat tab's recent-chat strip
                    if (const tt::net::RemoteToon* t = net.findToon(ev.doId)) {
                        const char* said = t->scIndex >= 0 ? tt::sc::phraseText(static_cast<uint16_t>(t->scIndex)) : t->chat;
                        ui.logChat(t->name, said, false, false, static_cast<u32>(osGetTime()));
                    }
                }
                zoneActors.handleEvent(ev, net);
                cchars.handleEvent(ev, net, nowMs);
                fishing.handleEvent(ev);
                battle.handleEvent(ev, net, nowMs);
                trolley.handleEvent(ev, net, nowMs);
                if (ev.type == tt::net::EventType::NpcMovie) {
                    tt::net::NpcMovie movie;
                    while (net.pollNpcMovie(movie)) talk.onMovie(movie);
                    talk.setServerName(zoneActors.npcName(talk.npcDoId())); // the NPC's own nametag name
                    // ---- tutorial ----
                    // Tutorial Tom / HQ Harry: quest_assign_101 / 110 play as QuestScripts.
                    if (const uint16_t q = talk.takeScript()) {
                        tutorialSpeaker = talk.npcDoId();
                        tutorial.start(q == 101 ? tt::quest::ScriptId::QuestAssign101 : tt::quest::ScriptId::QuestAssign110,
                                       localToonFemale(net));
                        if (net.inTutorial()) tt::ui::prepareTutorialArt(q);
                    }
                    // ---- end tutorial ----
                } else if (ev.type == tt::net::EventType::NpcFree) {
                    talk.onFree(ev.doId);
                } else if (ev.type == tt::net::EventType::NpcDespawn) {
                    talk.onNpcGone(ev.doId);
                }
                minigame.handleEvent(ev, net, nowMs);
                golf.handleEvent(ev, net, nowMs);
                boat.handleEvent(ev, net);
                suits.handleEvent(ev, net, nowMs);
                cogBuildings.handleEvent(ev, net);
                cogInterior.handleEvent(ev, net, nowMs);
                level.handleEvent(ev, net);
                racing.handleEvent(ev, net);
                estate.handleEvent(ev, net);
                pets.handleEvent(ev);
                if (ev.type == tt::net::EventType::ClosetUp) {
                    net.sendClosetEnter(ev.doId);
                    ui.closet().open(net, nowMs);
                }
                if (ev.type == tt::net::EventType::ShopMovie) {
                    shop.onMovie(net, nowMs); // the clerk says its line in a balloon (shop.clerkSpeech)
                }
                if (ev.type == tt::net::EventType::TailorMovie) {
                    tailor.onMovie(net, nowMs); // the tailor's lines go to its balloon (tailor.tailorSpeech)
                }
                if (ev.type == tt::net::EventType::TreasureGone && ev.doId == grabRequested) {
                    tt::audio::playSfx(sfxTreasure);
                    grabRequested = 0;
                }
            }
            // A reconnect could not rejoin the dynamic zone we were in (a facility floor, a minigame,
            // a race, golf, an estate): the server freed it, and the session is back in a static zone. The old
            // place is empty, so end it and teleport the world to where the session is.
            u32 relocated = 0;
            if (net.takeRelocation(&relocated)) {
                TT_LOG("net: rejoined at zone %u; leaving place %u", unsigned(relocated), unsigned(place.zoneId()));
                if (level.active()) level.shutdown();
                if (minigame.active()) {
                    minigame.shutdown(); // its game and purchase objects are gone
                    tt::ui::cancelPurchaseArtPreparation();
                }
                if (battle.active()) battle.reset();
                if (racing.active()) racing.shutdown();
                if (golf.active()) golf.shutdown();
                if (estate.active()) estate.shutdown();
                if (cogInterior.active()) cogInterior.shutdown();
                abandonZoneLoad();
                handoff.relocate();
                motion = {};
                sentState = nullptr;
                gStreetCell.pending = false;
                uiState.teleportRequest = 0;
                uiState.teleportFromMap = uiState.playgroundRequest = uiState.homeRequest = false;
                player.setPlatform(nullptr, 0, 0, 0, 0);
                player.setCollision(nullptr);
                transition.startRelocation(relocated);
                toast = "The connection dropped, so you're back outside.";
                toastAge = -4.0f; // 7 s: still up for a while after the ~4 s teleport
            }
            // A server relocation wins over any pending static scene.
            handoff.resume(net, place.zoneId());
            // ---- clerks: ordered replies retain COMPLETE even when CLEAR follows ----
            serviceClerks.update(net, nowMs);
            if (serviceClerks.active())
                ui.book().close("service clerk");
            // ---- end clerks ----
            shop.update(net, nowMs);
            tailor.update(net, nowMs);
            ui.closet().update(net);
            cogInterior.update(net, player.x(), player.y(), player.z(), nowMs);
            if (const char* m = cogInterior.popMessage()) {
                toast = m;
                toastAge = 0.0f;
            }
            if (const char* m = cogBuildings.popMessage()) { // ElevatorNotifier's rejectBoard line
                toast = m;
                toastAge = 0.0f;
            }
            tt::prof::lap(tt::prof::kNet);
            // ---- racing2 ----
            // Racing was already simulated once, before the player update.
            // ---- end racing2 ----
            tt::prof::lap(tt::prof::kNet);
            estate.update(net, player.x(), player.y(), player.z(), nowMs);
            tt::prof::lap(tt::prof::kEstate);
            pets.update(net);
            // ---- tutorial ----
            // The player's own actions answer the scripts' WAIT_EVENTs (Harry's Shticker Book lesson,
            // Flippy's SpeedChat lesson), as the messenger events do upstream.
            if (const char* ev = tutorial.active() ? tutorial.waitingEvent() : nullptr) {
                const tt::ui::Book& book = ui.book();
                bool hit = false;
                if (!strcmp(ev, "enterStickerBook")) hit = book.isOpen();
                else if (!strcmp(ev, "stickerBookPageChange-3")) hit = book.isOpen() && book.currentPage() == tt::ui::Book::kPageGags;
                else if (!strcmp(ev, "stickerBookPageChange-4")) hit = book.isOpen() && book.currentPage() == tt::ui::Book::kPageTasks;
                else if (!strcmp(ev, "exitStickerBook")) hit = !book.isOpen();
                else if (!strcmp(ev, "enterSpeedChat")) hit = uiState.tab == tt::ui::kTabChat;
                else if (!strcmp(ev, "SCChatEvent")) hit = tutorialSaidSpeedChat;
                if (hit && tutorial.postEvent(ev)) TT_LOG("tutorial: player answered %s", ev);
            }
            tutorialSaidSpeedChat = false;
            tutorial.update(dt);
            {
                tt::world::TutorialFlow::EyeCall calls[8];
                const int n = tutorial.takeNpcEyeCalls(calls, 8);
                if (tt::world::ToonAvatar* npc = n ? zoneActors.npcAvatar(tutorialSpeaker) : nullptr) {
                    using EC = tt::world::TutorialFlow::EyeCall;
                    using Mood = tt::world::ToonAvatar::EyeMood;
                    for (int i = 0; i < n; ++i) {
                        if (calls[i] == EC::Normal) npc->setEyeMood(Mood::Normal);
                        else if (calls[i] == EC::Sad) npc->setEyeMood(Mood::Sad);
                        else if (calls[i] == EC::Angry) npc->setEyeMood(Mood::Angry);
                        else if (calls[i] == EC::Surprise) npc->surpriseEyes();
                        else npc->blinkEyes();
                    }
                }
            }
            if (const int bookRequest = tutorial.takeBookRequest()) { // SHOW_BOOK / HIDE_BOOK
                if (bookRequest > 0) ui.openBookPage(tt::ui::Book::kPageMap);
                else ui.book().close("HIDE_BOOK");
            }
            if (tutorial.active() && ((in.down & KEY_A) || talk.takeScriptAdvance())) tutorial.advance();
            if (talk.phase() == tt::quest::Talk::Phase::Script) {
                talk.setScriptLine(tutorial.text());
                talk.setScriptWait(tutorial.waitingEvent());
                using SV = tt::quest::ScriptVar;
                const SV c = tutorial.card();
                talk.setScriptCard(c == SV::Cogs ? 0 : c == SV::ToonBuilding ? 1 : c == SV::CogBuilding ? 2
                                   : c == SV::Squirt1 ? 3 : c == SV::Squirt2 ? 4 : -1); // ui::TutorialCard
                if (tutorial.takeFinished() || !tutorial.active()) talk.scriptDone();
            }
            // ---- end tutorial ----
            const bool facilityActive = cogInterior.active() || level.active();
            if (cogInterior.active() && cogInterior.collision()) player.setCollision(cogInterior.collision());
            else if (level.active() && level.collision()) player.setCollision(level.collision());
            else if (estate.active() || minigame.active() || golf.active()) player.setCollision(nullptr); // flat stages
            else player.setCollision(&place.collision());
            if (racing.active() && racing.collision()) player.setCollision(racing.collision());
            float rx, ry, rz, rh;
            // ---- racing2 ----
            if (racing.spawnPose(&rx, &ry, &rz, &rh)) {
                player.reset(rx, ry, rz, rh);
                C3D_FVec eye, target;
                racing.camera(&eye, &target);
                player.overrideCamera(eye, target);
            }
            // ---- end racing2 ----
            if (const u32 raceZone = racing.popDestination()) {
                net.changeZone(raceZone);
            }
            if (facilityActive) {
                float sx, sy, sz, sh;
                if (cogInterior.spawnPose(&sx, &sy, &sz, &sh) ||
                    level.spawnPose(&sx, &sy, &sz, &sh)) {
                    player.reset(sx, sy, sz, sh);
                }
                if (cogInterior.elevatorSeatPose(&sx, &sy, &sz, &sh))
                    player.reset(sx, sy, sz, sh);
            }
            {
                // Whispers and friend invites (net/client_friends.cpp) as top-screen toasts.
                tt::net::FriendEvent fe;
                while (net.pollFriendEvent(fe)) {
                    if (const tt::net::Whisper* message = net.whisperFor(fe)) {
                        const tt::net::Whisper& w = *message;
                        const char* said = w.kind == tt::net::WhisperKind::SpeedChat ? tt::sc::phraseText(w.index) : w.text;
                        snprintf(toastBuf, sizeof(toastBuf), "%s whispers: %s", w.name[0] ? w.name : "A toon",
                                 said ? said : "...");
                        toast = toastBuf;
                        toastAge = 0.0f;
                        ui.logChat(w.name[0] ? w.name : "A toon", said, true, false, static_cast<u32>(osGetTime()));
                    } else if (fe.type == tt::net::FriendEventType::TeleportResult) {
                        net.groupsOnTeleportResult();
                    } else if (fe.type == tt::net::FriendEventType::InviteIn && net.pendingInvite()) {
                        snprintf(toastBuf, sizeof(toastBuf), "%s wants to be friends!", net.pendingInvite()->name);
                        toast = toastBuf;
                        toastAge = 0.0f;
                    }
                }
            }
            if (net.inZone()) {
                // Do not drop the look on a quiet zone. Reacquiring on every tunnel released the
                // local parts and the next frame drew the fallback body (the featureless blob).
                // Rebook only when the server DNA actually changes, and pin those parts so the
                // 4 MiB cache cannot evict the toon we are standing in.
                static uint8_t seenDna[tt::net::kDnaSize];
                static bool haveDna = false;
                const uint8_t* dnaBytes = net.avatarDna();
                if (!haveDna || memcmp(seenDna, dnaBytes, tt::net::kDnaSize) != 0) {
                    tt::world::ToonDna dna;
                    if (tt::world::parseNetString(dnaBytes, tt::net::kDnaSize, &dna) &&
                        toonCache.acquire(dna, tt::world::ToonLod::High, &localLook)) {
                        memcpy(seenDna, dnaBytes, tt::net::kDnaSize);
                        haveDna = true;
                        player.setCameraHeight(tt::world::toonHeight(dna));
                        localLookFromServer = true;
                        toonCache.pin(&localLook);
                    }
                } else {
                    localLookFromServer = true;
                }
            }
            if (net.inZone() && !handoff.relocating()) {
                // Our motion: setSmPosHpr at 5 Hz while moving, one final sample + setSmStop when
                // we stop, setAnimState on clip changes (DistributedSmoothNode / LocalToon).
                bool movingNowGame = false; // ---- minigame broadcast ----
                // Door and tunnel tracks call Player::reset, so speed alone
                // cannot detect the moving track or its final landing.
                bool movingNow = !battle.active() && (player.moving() || player.airborne() ||
                                 anim != tt::world::kAnimNeutral || transition.walking());
                // On the boat (DDPlayground.enterOnBoat): setParent(SPDonaldsBoat), then poses are boat-local.
                float nx, ny, nz, nh;
                player.netPose(&nx, &ny, &nz, &nh);
                // ---- minigame broadcast: LocalAvatar keeps broadcasting setSmPosHpr in the
                // game's scene, so the others' clients see our minigame toon, not our playground pose.
                static float lastGamePose[4] = {};
                const bool inMinigame = minigame.inGame();
                if (inMinigame) {
                    minigame.toonPose(&nx, &ny, &nz, &nh);
                    const float dx = nx - lastGamePose[0], dy = ny - lastGamePose[1], dz = nz - lastGamePose[2];
                    const float dh = nh - lastGamePose[3];
                    const float scale = std::min(1.0f, dt * 30.0f);
                    movingNowGame = dx * dx + dy * dy + dz * dz > 1e-4f * scale * scale ||
                                    dh * dh > 1e-2f * scale * scale;
                    lastGamePose[0] = nx, lastGamePose[1] = ny, lastGamePose[2] = nz, lastGamePose[3] = nh;
                }
                // ---- end minigame broadcast ----
                if (inMinigame) movingNow = movingNowGame; // ---- minigame broadcast ----
                motion.update(net, nowMs, movingNow, player.onPlatform(), nx, ny, nz, nh);
                if (player.onPlatform()) net.setOwnWorldPos(player.x(), player.y(), player.z()); // chat uses world
                // Stock clients derive the ground gait from smoothed velocity.
                // Reannounce Happy as soon as Laff recovers, even at rest.
                const char* netState = trolley.seated()?trolley.toonNetworkState(nowMs):fishing.active()?"off":minigame.inScene()?minigame.toonNetworkState():
                    transition.active() ? transition.toonNetworkState() : water.swimming() ? "swim" : player.airborne() ? "jumpAirborne" :
                    net.ownStats().hp > 0 ? "Happy" : "Sad";
                // The teleport cover can begin before we leave the old interest.
                // No animation is due until arrival. Keep the last successful state.
                if (netState && netState != sentState && net.sendAnimState(netState, 1.0f)) {
                    sentState = netState;
                }
                if (pendingSpeech >= 0) {
                    // A whisper goes only to that toon (DistributedToon.setWhisperSCFrom), said aloud otherwise.
                    if (uiState.whisperTo) net.sendWhisperSC(uiState.whisperTo, static_cast<uint16_t>(pendingSpeech));
                    else net.sendSpeedChat(static_cast<uint16_t>(pendingSpeech));
                }
                if (hasPendingTask) {
                    const tt::ui::ChatMenu::TaskPhrase& tp = pendingTask;
                    if (uiState.whisperTo)
                        net.sendWhisperSCToontask(uiState.whisperTo, tp.taskId, tp.toNpc, tp.progress, tp.msgIndex,
                                                  tp.text);
                    else net.sendSCToontask(tp.taskId, tp.toNpc, tp.progress, tp.msgIndex);
                }
                // Entering a treasure's sphere asks the AI for it once (DistributedTreasure.
                // handleEnterSphere). The AI refuses while laff is full (validAvatar: hp < maxHp).
                const u32 touching = zoneActors.touchingTreasure(player.x(), player.y(), player.z());
                if (touching && touching != lastTouchedTreasure) {
                    net.sendRequestGrab(touching);
                    grabRequested = touching;
                }
                lastTouchedTreasure = touching;
                // ---- clerks: touch the real anchored NPC, once per contact ----
                u32 serviceNpc = 0;
                const uint16_t serviceClasses[] = {
                    tt::dc::DistributedNPCPetclerk::kClassId, tt::dc::DistributedNPCKartClerk::kClassId,
                    tt::dc::DistributedNPCFisherman::kClassId, tt::dc::DistributedNPCPartyPerson::kClassId};
                for (uint16_t type : serviceClasses) {
                    serviceNpc = zoneActors.touchingNpc(player.x(), player.y(), player.z(), net, type);
                    if (serviceNpc)
                        break;
                }
                // A touch counts once it is acted on: one made while busy (a teleport still landing
                // inside the NPC's sphere, another panel open) fires when the toon is free.
                const bool npcFree = !serviceClerks.active() && !shop.active() && !tailor.active() && !talk.locked() &&
                                     transition.idle();
                if (serviceNpc && serviceNpc != lastTouchedServiceClerk && npcFree)
                    net.sendServiceClerkEnter(serviceNpc);
                if (npcFree || !serviceNpc) lastTouchedServiceClerk = serviceNpc;
                // ---- end clerks ----
                const u32 clerk = zoneActors.touchingNpc(player.x(), player.y(), player.z(), net,
                                                         tt::dc::DistributedNPCClerk::kClassId);
                if (clerk && clerk != lastTouchedClerk && npcFree) net.sendClerkAvatarEnter(clerk);
                if (npcFree || !clerk) lastTouchedClerk = clerk;
                const u32 tailorNpc = zoneActors.touchingNpc(player.x(), player.y(), player.z(), net,
                                                             tt::dc::DistributedNPCTailor::kClassId);
                if (tailorNpc && tailorNpc != lastTouchedTailor && npcFree) net.sendTailorAvatarEnter(tailorNpc);
                if (npcFree || !tailorNpc) lastTouchedTailor = tailorNpc;
                // Quest givers: walking into one starts the conversation (DistributedNPCToon.avatarEnter).
                u32 giver = zoneActors.touchingNpc(player.x(), player.y(), player.z(), net,
                                                   tt::dc::DistributedNPCToon::kClassId);
                if (!giver) {
                    giver = zoneActors.touchingNpc(player.x(), player.y(), player.z(), net,
                                                   tt::dc::DistributedNPCSpecialQuestGiver::kClassId);
                }
                if (giver && giver != lastTouchedQuestNpc && npcFree) {
                    talk.setLocal(net.avatarId(), net.avatarName());
                    talk.begin(giver);
                    TT_LOG("quest: talking to NPC %u", unsigned(giver));
                }
                if (npcFree || !giver) lastTouchedQuestNpc = giver;
                // ---- tutorial ----
                // Flippy at the tunnel: DistributedNPCBlocker.handleCollisionSphereEnter sends
                // avatarEnter once per contact; the AI answers with BLOCKER_MOVIE_START. After his
                // movie resetBlocker clears his collision: no second lesson on this street visit.
                if (net.inTutorial()) {
                    if (place.zoneId() != blockerZone) {
                        blockerZone = place.zoneId();
                        tutorialBlockerPlayed = false;
                    }
                    const u32 blocker = zoneActors.touchingNpc(player.x(), player.y(), player.z(), net,
                                                               tt::dc::DistributedNPCBlocker::kClassId);
                    if (blocker && blocker != lastTouchedBlocker && !tutorial.active() && !tutorialBlockerPlayed &&
                        net.sendBlockerAvatarEnter(blocker))
                        TT_LOG("tutorial: Flippy blocker contact %u", unsigned(blocker));
                    lastTouchedBlocker = blocker;
                }
                // ---- end tutorial ----
                tt::quest::TalkAction ta;
                while (talk.popAction(ta)) {
                    switch (ta.kind) {
                    case tt::quest::TalkAction::AvatarEnter: net.sendNpcAvatarEnter(ta.npcDoId); break;
                    case tt::quest::TalkAction::ChooseQuest:
                        net.sendChooseQuest(ta.npcDoId, static_cast<uint16_t>(ta.value));
                        break;
                    case tt::quest::TalkAction::ChooseTrack: net.sendChooseTrack(ta.npcDoId, static_cast<int8_t>(ta.value)); break;
                    case tt::quest::TalkAction::MovieDone: net.sendNpcMovieDone(ta.npcDoId); break;
                    }
                }
            } else {
                sentState = nullptr; // resend after (re)entering
                if (net.changingZone()) motion.refresh();
                else motion = {}; // a new connection starts parented to render
            }
        }
        pendingSpeech = -1;
        hasPendingTask = false;
        tt::prof::lap(tt::prof::kNet);
        remoteToons.update(dt);
        tt::prof::lap(tt::prof::kRemote);
        {
            // Test-only "toon showcase N" (1..9): four client-side Toons in front of the toon,
            // heads (N-1)*4 .. +3 of toonHeadTypes (every species and head), alternating boy and
            // girl (skirt or shorts), each torso and leg size, varied shirts, bottoms and colours.
            static int showcaseSet = 0;
            const char* lbl = autotest.active() ? autotest.label() : "";
            const int want = !strncmp(lbl, "toon showcase ", 14) ? atoi(lbl + 14) : 0;
            if (want != showcaseSet) {
                for (int i = 0; i < 4; i++) zoneActors.despawnLocalNpc(0x7F00F000u + i);
                showcaseSet = want;
                namespace dt_ = tt::world::dna_tables;
                const float hh = player.headingDeg() * kDegToRad;
                for (int i = 0; want > 0 && i < 4; i++) {
                    // 10 / 11 (diagnostic): four copies of set 1's third / first Toon.
                    const unsigned head = want == 10 ? 2u : want == 11 ? 0u : unsigned(want - 1) * 4 + i;
                    if (head >= dt_::kNumHeadTypes) break;
                    tt::world::ToonDna d;
                    d.head = uint8_t(head);
                    d.gender = (want >= 10 ? head : unsigned(i)) % 2 ? tt::world::Gender::Female : tt::world::Gender::Male;
                    d.legs = uint8_t(head % 3);
                    d.topTex = uint8_t((head * 37 + 5) % dt_::kNumShirts);
                    d.sleeveTex = uint8_t((head * 29 + 3) % dt_::kNumSleeves);
                    d.topTexColor = uint8_t((head * 7) % dt_::kNumClothesColors);
                    d.sleeveTexColor = d.topTexColor;
                    d.botTexColor = uint8_t((head * 11 + 4) % dt_::kNumClothesColors);
                    if (d.gender == tt::world::Gender::Male) {
                        d.torso = uint8_t((head / 3) % 3);
                        d.botTex = uint8_t((head * 13) % dt_::kNumBoyShorts);
                    } else {
                        const bool skirt = (head / 2) % 2 == 0;
                        d.torso = uint8_t((skirt ? 3 : 0) + (head / 3) % 3);
                        unsigned b = (head * 13) % dt_::kNumGirlBottoms;
                        while (bool(dt_::kGirlBottomIsSkirt[b]) != skirt) b = (b + 1) % dt_::kNumGirlBottoms;
                        d.botTex = uint8_t(b);
                    }
                    d.armColor = d.legColor = d.headColor = uint8_t((head * 5 + 1) % dt_::kNumAllColors);
                    uint8_t net[tt::world::kDnaNetStringSize];
                    tt::world::makeNetString(d, net);
                    char name[32];
                    snprintf(name, sizeof name, "%s %s", dt_::kHeadTypes[head], dt_::kTorsoTypes[d.torso]);
                    const float side = (i < 2 ? -5.0f + 2.4f * i : 2.6f + 2.4f * (i - 2)), ahead = 5.0f; // centre clear
                    const bool ok = zoneActors.spawnLocalNpc(0x7F00F000u + i, name, net,
                                                             player.x() - sinf(hh) * ahead + cosf(hh) * side,
                                                             player.y() + cosf(hh) * ahead + sinf(hh) * side, player.z(),
                                                             player.headingDeg() + 180.0f);
                    TT_LOG("autotest: toon showcase %d: %s valid %d spawned %d", want, name, int(tt::world::isValidDna(d)), int(ok));
                }
            }
        }
        {
            // Photo Fun (DistributedPhotoGame.__setupSubjects): a random Toon (newToonRandom, unseeded
            // upstream) with a NameGenerator name on each of the hood's PATHS, walking it and posing.
            static int photoSpawned = 0;
            const int want = minigame.photoSubjects();
            if (want != photoSpawned) {
                for (int i = 0; i < photoSpawned; i++) zoneActors.despawnLocalNpc(0x7F00E000u + i);
                photoSpawned = 0;
                for (int i = 0; i < want && i < 8; i++) {
                    tt::world::MakeAToonChoice c;
                    c.species = tt::world::Species(rand() % int(tt::world::Species::Count));
                    c.headVariant = uint8_t(rand() % tt::world::headVariantCount(c.species));
                    c.torsoSize = uint8_t(rand() % 3);
                    c.legSize = uint8_t(rand() % 3);
                    c.gender = rand() % 2 ? tt::world::Gender::Male : tt::world::Gender::Female;
                    c.headColor = c.armColor = c.legColor =
                        tt::world::matColor(c.gender, uint8_t(rand() % tt::world::matColorCount(c.gender)));
                    c.shirt = uint8_t(rand() % tt::world::matShirtCount(c.gender));
                    c.bottom = uint8_t(rand() % tt::world::matBottomCount(c.gender));
                    tt::world::ToonDna d;
                    if (!tt::world::buildMakeAToon(c, &d)) d = tt::world::defaultToonDna();
                    uint8_t dnaNet[tt::world::kDnaNetStringSize];
                    tt::world::makeNetString(d, dnaNet);
                    int16_t parts[4];
                    uint8_t flags[4];
                    tt::game::randomPattern(c.gender == tt::world::Gender::Male, parts, flags);
                    char name[48];
                    tt::game::buildPatternName(parts[0], flags[0], parts[1], flags[1], parts[2], flags[2], parts[3],
                                               flags[3], name, sizeof name);
                    float x = 0, y = 0, z = 0, h = 0;
                    const char* clip = "neutral";
                    minigame.photoSubjectPose(i, &x, &y, &z, &h, &clip);
                    if (zoneActors.spawnLocalNpc(0x7F00E000u + i, name, dnaNet, x, y, z, h)) photoSpawned = i + 1;
                }
                TT_LOG("photo: %d subjects", photoSpawned);
            }
            for (int i = 0; i < photoSpawned; i++) {
                float x, y, z, h;
                const char* clip = "neutral";
                if (!minigame.photoSubjectPose(i, &x, &y, &z, &h, &clip)) continue;
                zoneActors.setNpcPose(0x7F00E000u + i, x, y, z, h);
                tt::world::ToonAnim anim = tt::world::toonAnimByName(clip);
                if (!strcmp(clip, "running-jump")) anim = tt::world::kAnimJump;
                zoneActors.setNpcAnim(0x7F00E000u + i, anim, 1.0f);
            }
        }
        zoneActors.update(dt);
        cchars.update(dt, tt::net::plat::nowMs(), &place.collision());
        suits.update(dt, tt::net::plat::nowMs(), &place.collision());
        // [interior life]
        if (place.zoneId() != interiorLife.zone()) interiorLife.setZone(place.zoneId());
        {
            float o[4] = {};
            const bool found = tt::world::placeKind(place.zoneId()) == tt::world::PlaceKind::Interior &&
                               zoneActors.anchor("trophy_origin", o);
            trophies.update(net, found, o[0], o[1], o[2], o[3]);
        }
        {
            tt::world::InteriorLife::ToonLine line;
            if (interiorLife.update(dt, player.x(), player.y(), player.z(), net, tt::net::plat::nowMs(), &line)) {
                // The toon's knock-knock lines go to its own chat balloon (setChatAbsolute).
                if (!netStarted || line.avatarId == net.avatarId()) {
                    myPhrase = line.phrase;
                    myPhraseAge = 0.0f;
                } else {
                    remoteToons.say(line.avatarId, line.phrase);
                }
            }
        }
        // [end interior life]
        if (netStarted && net.inZone()) {
            const u32 nowMs = tt::net::plat::nowMs();
            if (const u32 hood = level.popWinDestination()) {
                if (!uiState.teleportRequest) uiState.teleportRequest = hood; // the factory is won
            }
            // Link health every 10 s: heartbeat age > 20 s or a growing backlog means the net
            // thread is not getting its heartbeat out (Astron ejects at 60 s with 345).
            {
                static u32 linkLogMs = 0;
                if (nowMs - linkLogMs >= 10000) {
                    linkLogMs = nowMs;
                    TT_LOG("net: link out %lu in %lu B, heartbeat %lu ms ago, backlog %lu B",
                           static_cast<unsigned long>(netConn.bytesOut()), static_cast<unsigned long>(netConn.bytesIn()),
                           static_cast<unsigned long>(netConn.heartbeatAgeMs()),
                           static_cast<unsigned long>(netConn.sendBacklog()));
                }
            }
            // A won Cog building (DistributedSuitInterior.enterReward): back to its street, out of
            // its elevator, then DistributedBuilding.setVictorReady once the building waits for
            // its victors (waitForVictors), which lets the AI turn it back into a toon building.
            {
                static u32 victorBuilding = 0, victorZone = 0, victorSinceMs = 0;
                static bool victorPlaced = false;
                u32 vz = 0, vb = 0;
                if (cogInterior.popVictory(&vz, &vb) && vz && vb) {
                    victorZone = vz, victorBuilding = vb, victorSinceMs = nowMs, victorPlaced = false;
                    if (!uiState.teleportRequest) uiState.teleportRequest = vz;
                }
                if (victorBuilding && transition.idle() && !cogInterior.active() &&
                    place.zoneId() - place.zoneId() % 100 == victorZone - victorZone % 100) {
                    const tt::net::CogBuilding* b = net.findCogBuilding(victorBuilding);
                    float ex, ey, ez, eh;
                    if (!victorPlaced && b && cogBuildings.blockPoint(b->block, &ex, &ey, &ez, &eh)) {
                        const float r = eh * kDegToRad;
                        player.reset(ex + 5.0f * sinf(r), ey - 5.0f * cosf(r), ez + 0.5f, eh + 180.0f);
                        victorPlaced = true;
                    }
                    if (net.sendVictorReady(victorBuilding)) {
                        TT_LOG("cog building %lu: victor ready", static_cast<unsigned long>(victorBuilding));
                        victorBuilding = 0;
                    }
                }
                if (victorBuilding && nowMs - victorSinceMs > 60000) {
                    TT_LOG("cog building %lu: no waitForVictors within 60 s", static_cast<unsigned long>(victorBuilding));
                    victorBuilding = 0;
                }
            }
            if (level.active()) {
                // Facility cogs walk/chase (level.update ran before the toon moved, see above);
                // touching one (or a battle blocker) fights.
                const tt::world::LevelBattleAction act = levelAction;
                if (act.cogDoId) {
                    battle.requestLevelBattle(net, act.cogDoId, act.x, act.y, act.z, act.h, player.x(), player.y(),
                                              player.z(), player.headingDeg(), nowMs);
                } else if (act.joinBattle) {
                    battle.requestJoin(net, act.joinBattle, player.x(), player.y(), player.z(), player.headingDeg(),
                                       nowMs);
                }
                // DistributedLevelBattle.lockLevelViz: keep the battle's zone in view.
                const tt::net::Battle* nb = battle.active() ? net.findBattle(battle.battleId()) : nullptr;
                if (nb && level.ownsLevel(nb->levelDoId)) level.lockVisibility(nb->zoneId);
                else level.unlockVisibility();
            }
            // ---- tutorial ----
            // The tutorial Flunky has no suit path; walk its fixed loop until a battle owns it.
            {
                static u32 flunkyId = 0;
                static u32 flunkySinceMs = 0;
                const u32 id = net.tutorialSuitId();
                const tt::net::Suit* flunky = id ? net.findSuit(id) : nullptr;
                if (flunky && id != flunkyId) {
                    flunkyId = id;
                    flunkySinceMs = nowMs;
                }
                if (flunky && !battle.active()) {
                    float fx, fy, fh;
                    flunkyPose((nowMs - flunkySinceMs) / 1000.0f, &fx, &fy, &fh);
                    suits.setExternal(id, flunky->name, flunky->levelDist, fx, fy, kFlunkyZ, fh, true, true);
                    // enableBattleDetect('walk'): touching the walking Flunky requests the battle.
                    const float dx = player.x() - fx, dy = player.y() - fy;
                    if (transition.idle() && dx * dx + dy * dy < kFlunkyReach * kFlunkyReach) {
                        battle.requestBattle(net, id, fx, fy, kFlunkyZ, fh, player.x(), player.y(), player.z(),
                                             player.headingDeg(), nowMs);
                    }
                } else if (!flunky && flunkyId) {
                    suits.removeExternal(flunkyId);
                    flunkyId = 0;
                }
            }
            // ---- end tutorial ----
            // Bumping into a walking cog starts a fight (DistributedSuit.handleEnterCollision);
            // walking into someone else's fight joins it.
            if (!battle.active() && transition.idle() && !shop.active() && !fishing.active() && !minigame.active() &&
                !trolley.seated()) {
                uint32_t facilityCog = 0;
                float facilityX = 0, facilityY = 0, facilityZ = 0, facilityH = 0;
                bool hasFacilityCog = cogInterior.battleTarget(net, &facilityCog, &facilityX, &facilityY, &facilityZ, &facilityH);
                const float fdx = player.x() - facilityX, fdy = player.y() - facilityY;
                if (hasFacilityCog && fdx * fdx + fdy * fdy < 36.0f) {
                    battle.requestBattle(net, facilityCog, facilityX, facilityY, facilityZ, facilityH,
                                         player.x(), player.y(), player.z(), player.headingDeg(), nowMs);
                }
                if (const u32 cog = suits.touching(player.x(), player.y(), player.z())) {
                    float cx, cy, cz, ch;
                    if (suits.pose(cog, &cx, &cy, &cz, &ch)) {
                        battle.requestBattle(net, cog, cx, cy, cz, ch, player.x(), player.y(), player.z(),
                                             player.headingDeg(), nowMs);
                    }
                }
                battle.checkJoin(net, player.x(), player.y(), player.z(), player.headingDeg(), nowMs);
            }
            if (!battle.active() && !minigame.active() && !golf.active() && transition.idle()) {
                trolley.update(net, player.x(), player.y(), player.z(), net.ownStats().hp, nowMs);
            }
            if (!golf.active()) {
                for (int i = 0; i < tt::net::kMaxGolfKarts; ++i) {
                    const tt::net::GolfKart* kart = net.golfKartAt(i);
                    if (!kart) continue;
                    const float dx = player.x() - kart->x, dy = player.y() - kart->y;
                    if (dx * dx + dy * dy < 9.0f && (in.down & KEY_A)) net.sendGolfKartBoard(kart->doId);
                }
            }
            cogBuildings.update(net, player.x(), player.y(), player.z(), nowMs);
            if (const u32 dest = cogBuildings.popDestination()) {
                // The elevator left with us: into the Cog building / facility zone. The playground
                // or HQ stays loaded underneath; the interior runtimes take over when their objects
                // generate (cog_interior / level: factories, mints, DA offices, country clubs).
                TT_LOG("elevator: riding to zone %lu", static_cast<unsigned long>(dest));
                net.sendSetParent(1); // hidden, like the trolley hand-off
                net.changeZone(dest);
                remoteToons.clear();
            }
            {
                int seat;
                if (trolley.popExit(&seat)) { // hopped off: stand beside the station
                    float x, y, z, h;
                    trolley.exitPose(seat, &x, &y, &z, &h);
                    player.reset(x, y, z, h);
                }
                u32 mgZone;
                u16 mgGame;
                if (trolley.popMinigame(&mgZone, &mgGame)) {
                    minigame.begin(net, mgZone, mgGame, trolley.hood(), nowMs);
                    tt::ui::preparePurchaseArt();
                    player.setCollision(nullptr); // the stage is flat; the playground stays loaded
                    remoteToons.clear();
                }
                minigame.setAutoPlay(autotest.active()); // test-only: run under the fruit
                tt::prof::lap(tt::prof::kNet);
                const bool wasInMinigame = minigame.active();
                minigame.update(net, minigamePad, dt, nowMs);
                // A disconnect can end the session without a return destination.
                if (wasInMinigame && !minigame.active()) tt::ui::cancelPurchaseArtPreparation();
                tt::prof::lap(tt::prof::kMinigame);
                // ---- minigame Cogs: real suit actors through the shared Suits system ----
                {
                    // Local-only actor ids, far above any Astron doId the server allocates.
                    constexpr u32 kMinigameCogBase = 0xFFF00000u;
                    static int shownCogs = 0;
                    tt::game::MinigameCog mgCogs[tt::game::kMaxMinigameCogs];
                    const int numCogs = minigame.cogs(mgCogs, tt::game::kMaxMinigameCogs);
                    for (int i = 0; i < numCogs; ++i) {
                        const tt::game::MinigameCog& c = mgCogs[i];
                        suits.setExternal(kMinigameCogBase + u32(i), c.code, 0, c.x, c.y, c.z, c.h, c.walking, true);
                    }
                    for (int i = numCogs; i < shownCogs; ++i) suits.removeExternal(kMinigameCogBase + u32(i));
                    shownCogs = numCogs;
                }
                // ---- end minigame Cogs ----
                if (const u32 home = minigame.popReturn()) {
                    // Back from the game: teleport into the playground (Playground.enterTeleportIn).
                    player.setCollision(&place.collision());
                    net.changeZone(home);
                    float ax, ay, az, ah;
                    place.arrival(0, &ax, &ay, &az, &ah);
                    player.reset(ax, ay, az, ah);
                    net.sendSetParent(tt::net::kParentRender);
                    transition.startTeleportIn(player, &net);
                }
                if (const char* m = trolley.popMessage()) {
                    toast = m;
                    toastAge = 0.0f;
                }
                // The countdown is the stock 3D clock over the station (TrolleyRide::draw2D), Hop off
                // the bottom panel's button.
                tt::prof::lap(tt::prof::kNet);
                golf.update(net, minigamePad, golfButtons, dt, nowMs);
                tt::prof::lap(tt::prof::kGolf);
                if (const u32 home = golf.popReturn()) {
                    golf.shutdown();
                    net.changeZone(home);
                    net.sendSetParent(tt::net::kParentRender);
                    player.setCollision(&place.collision());
                    float ax, ay, az, ah;
                    place.arrival(0, &ax, &ay, &az, &ah);
                    player.reset(ax, ay, az, ah);
                }
            }
            if (autotest.active()) {
                const char* lbl = autotest.label();
                int forced = -1;
                if (!strncmp(lbl, "battle: heal", 12)) forced = 0;
                else if (!strncmp(lbl, "battle: trap", 12)) forced = 1;
                else if (!strncmp(lbl, "battle: lure", 12)) forced = 2;
                else if (!strncmp(lbl, "battle: sound", 13)) forced = 3;
                else if (!strncmp(lbl, "battle: throw", 13)) forced = 4;
                else if (!strncmp(lbl, "battle: squirt", 14)) forced = 5;
                else if (!strncmp(lbl, "battle: drop", 12)) forced = 6;
                // [cog attacks]
                else if (!strncmp(lbl, "battle: cog attacks", 19)) forced = tt::world::Battle::kAutoPass;
                battle.setAutoPlay(true, forced);
                battle.setAutoDelay(autotest.battleHoldMs());

                if (forced >= 0) {
                    static float battleWaitTime = 0.0f;
                    if (autotest.stepBegan()) battleWaitTime = 0.0f;
                    battleWaitTime += dt;
                    if ((!battle.active() || battle.phase() < tt::world::BattlePhase::Input) && battleWaitTime < 15.0f) {
                        autotest.hold(dt);
                    }
                }
            } else {
                battle.setAutoPlay(false);
            }
            // ---- padnav: the "pad: battle" steps choose with buttons; "pad: battle rounds" finishes ----
            if (autotest.active() && !strncmp(autotest.label(), "pad: battle", 11) &&
                strcmp(autotest.label(), "pad: battle rounds") != 0) {
                battle.setAutoPlay(false);
            }
            // ---- end padnav ----
            battle.update(net, nowMs, dt, tt::world::CogPoseSource{tt::world::SuitActors::poseThunk, &suits});
            // BattleBase plays encntr_general_bg for the whole fight and restores the place
            // track when the battle object is gone. The file is on the SD audio set.
            {
                // A failed start is still an attempt. Probing the SD card on
                // every frame of a silent battle cost a full frame per tick.
                static bool inBattle = false;
                // The reward panel leaves time to read the opening blocks.
                // Keep the battle track playing until the normal exit.
                if (!rewardMusic && !musicDestination && transition.idle() && bundled &&
                    battle.phase() == tt::world::BattlePhase::Reward && tt::audio::available()) {
                    char path[80];
                    musicPath(path, place.zoneId(), place.kind());
                    tt::audio::prepareMusic(path);
                    rewardMusic = true;
                }
                if (inBattle != battle.active()) {
                    inBattle = battle.active();
                    if (tt::audio::available()) {
                        if (!inBattle || !tt::audio::playMusic(tt::audio::kBattleTrack, true, 200))
                            playPlaceMusic(place.zoneId());
                    }
                    if (!inBattle) cancelRewardMusic();
                }
            }
            // ---- tutorial ----
            // Movie.playTutorialReward waits for its final acknowledgement instead of the normal
            // RewardPanel timer.  The compact client presents that acknowledgement on A.
            if (battle.tutorialRewardPending() && !tutorialReward.active() && !tutorialReward.done())
                tutorialReward.start();
            // its OK / page presses come through the panel's Continue (BattleAction::Continue above)
            tutorialReward.update(dt);
            {
                // the movie's own Tutorial Tom on the street, beside the Toon
                using TR = tt::world::TutorialReward;
                const bool want = tutorialReward.tomShown();
                if (want && !tutorialRewardTom)
                    tutorialRewardTom = zoneActors.spawnLocalNpc(TR::kTomId, TR::tomName(), TR::tomDna(), TR::kTomPos[0],
                                                                 TR::kTomPos[1], TR::kTomPos[2], TR::kTomPos[3]);
                if (!want && tutorialRewardTom) {
                    zoneActors.despawnLocalNpc(TR::kTomId);
                    tutorialRewardTom = false;
                }
                if (tutorialRewardTom) {
                    float rate = 1.0f;
                    const tt::world::ToonAnim a = tutorialReward.tomAnim(&rate);
                    zoneActors.setNpcAnim(TR::kTomId, a, rate);
                }
            }
            if (tutorialReward.done()) {
                // handleRewardDone: rewardDone, then playTutorialReward_4's localAvatar.setH(270)
                battle.finishTutorialReward(net);
                player.reset(player.x(), player.y(), player.z(), 270.0f);
                tutorialReward.stop();
                TT_LOG("tutorial: acknowledged Flunky reward");
            }
            if (!battle.tutorialRewardPending() && tutorialReward.active()) tutorialReward.stop();
            // ---- end tutorial ----
            for (int i = 0; i < battle.numSuitPoses(); i++) {
                const tt::world::BattleActorPose& p = battle.suitPose(i);
                // A level battle can start in an adjacent room whose Cog has not been drawn yet.
                // BattleBase creates every member regardless of camera visibility, so materialize
                // the actor before applying the battle-owned pose.
                tt::net::Client::CogIdentity cog;
                if (net.cogIdentity(p.doId, &cog) && cog.hasDna) {
                    suits.setExternal(p.doId, cog.name, cog.levelDist,
                                      p.x, p.y, p.z + p.hop, p.h,
                                      false, !p.hidden, cog.skelecog);
                }
                suits.overridePose(p.doId, p.x, p.y, p.z + p.hop, p.h,
                                  p.hidden, p.flash, p.anim, p.clipArg,
                                  p.clipStartMs);
            }
            battleFx.update(dt, nowMs, &battle, localLook.valid() ? &localLook : nullptr);
            if (const char* m = battle.popMessage()) {
                toast = m;
                toastAge = 0.0f;
            }
            if (battle.popWentSad()) {
                // DistributedToon.died: ZoneUtil.getSafeZoneId(defaultZone), the toon's own playground
                // (a Cog HQ maps to its neighbour: HQToSafezone).
                const u32 hood = tt::world::safeZoneOf(net.ownStats().defaultZone);
                transition.startDied(hood, player, &net);
            }
        }
        for (int i = 0; i < uiState.stressToons && i < kMaxStressToons; i++) stressToons[i].update(dt);
        applyToonColors(uiState, tints);
        tt::prof::lap(tt::prof::kActors);

        const float slider = osGet3DSliderState();
        // The indicator reflects support. Zero separation needs only one
        // world pass, but does not disable the display's stereo capability.
        if (gfxIs3D() != uiState.stereo) {
            gfxSet3D(uiState.stereo);
            TT_LOG("stereo: %s (slider %.2f)", uiState.stereo ? "enabled" : "disabled", double(slider));
        }
        stereoActive = uiState.stereo && slider > 0.0f;

        tt::prof::lap(tt::prof::kActors); // stereo toggle
        if (!::tt::gpu::frameBegin()) continue;
        tt::prof::lap(tt::prof::kWait);
        place.zone().frameFence();
        // Read the exterior minimap under the loading card, after the
        // previous frame and before the first interactive frame. Interior
        // maps still depend on the last exterior and are handled below.
        if (bundled && zonePhase == ZonePhase::Streaming && place.zoneId() == zoneDest &&
            place.kind() != tt::world::PlaceKind::Interior && osGetTime() - zoneStreamT0 >= 100) {
            ui.setMapZone(place.kind() == tt::world::PlaceKind::Street ? zoneDest - zoneDest % 100 : zoneDest,
                          &place.mapPreview());
        }
        const bool firstAfterCard = releaseZoneCard;
        if (releaseZoneCard) { // the card's last frame is complete
            if (zonePhase == ZonePhase::Idle) zoneLoad.release();
            releaseZoneCard = false;
        }
        // ---- clerks: publish preview resources only after the GPU fence ----
        int8_t clerkKartDna[9];
        clerkKartPreview.select(serviceClerks.kartPreview(clerkKartDna) ? clerkKartDna : nullptr);
        clerkKartPreview.pump();
        serviceClerks.setPreviewFailed(clerkKartPreview.failed());
        if (clerkKartPreview.active())
            player.overrideCamera(FVec3_New(player.x() + 18, player.y() - 18, player.z() + 12),
                                  FVec3_New(player.x() + 5, player.y() + 6, player.z() + 2));
        // ---- end clerks ----
        toonCache.pump(); // previous GPU frame is complete: publish streamed poses
        // DistributedRace.setup loads TT_sky for every track; urban tracks (loadFog) set camera far 650.
        // Returning outdoors loads the dome and two clouds. Give opening
        // the street its own refresh. The card covers both eyes while
        // streaming, and a short or cancelled stream always updates the
        // sky before drawing the first uncovered frame.
        const bool indoors = !racing.active() && (level.active() || cogInterior.active() ||
                                                  place.kind() == tt::world::PlaceKind::Interior);
        if (zonePhase != ZonePhase::Streaming || !tt::gpu::highFrameRate() || indoors ||
            racing.active() || osGetTime() - zoneStreamT0 >= 34)
            sky.setZone(racing.active() ? 8000u : place.zoneId(), indoors);
        // Short streams can end before the first sky update under the card.
        if (firstAfterCard && !musicDestination) sky.preview(0);
        tt::render::setPlaceFar(racing.active() && racing.urban() ? 650.0f
                                : level.active() || cogInterior.active() || tt::world::placeKind(place.zoneId()) == tt::world::PlaceKind::Interior
                                    ? 0.0f : tt::world::cameraFar(place.zoneId()));
        if (autotest.active() && (!strncmp(autotest.label(), "view: ", 6) || !strncmp(autotest.label(), "pose: ", 6))) {
            sky.holdClouds();
            animProps.holdTime(0.0f); // one frame of every looping prop, including the pet-shop fish
        } else {
            sky.update(dt);
            animProps.releaseTime();
        }
        level.pumpAssets();
        // A single clock sample keeps moving props, doors and riders
        // aligned between eyes, even at the end of a busy stereo pass.
        const uint32_t drawMs = tt::net::plat::nowMs();
        cogBuildings.pumpAssets(net, drawMs);
        C3D_FVec rideEye, rideTarget;
        if (cogInterior.rideCamera(&rideEye, &rideTarget, drawMs))
            player.overrideCamera(rideEye, rideTarget);
        // Start on the last covered frame, as soon as ownership is ready.
        // Continue one mesh per frame while the camera faces the tunnel.
        if ((zonePhase == ZonePhase::Streaming || transition.arriving()) &&
            place.kind() == tt::world::PlaceKind::Street)
            place.zone().prepareStreetMask(cogBuildings.streetMaskRevision());
        pets.pumpAssets();
        cogInterior.pumpAssets();
        minigame.pumpAssets();
        suits.pumpAssets();
        battleFx.cogAttacks().pumpAssets();
        golf.pumpAssets();
        racing.pumpAssets();
        estate.pumpAssets();
        tt::prof::lap(tt::prof::kLoads);
        if (shotName) {
            // Previous frame is complete after FrameBegin; dump it before clearing.
            char path[96];
            snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/shot_%s_top.bin", shotName);
            tt::shot::dumpTarget(renderer.topLeft(), path);
            if (stereoActive) { // right eye too, to check the parallax
                snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/shot_%s_right.bin", shotName);
                tt::shot::dumpTarget(renderer.topRight(), path);
            }
            snprintf(path, sizeof(path), "sdmc:/3ds/toontown3ds/shot_%s_bottom.bin", shotName);
            tt::shot::dumpTarget(bottom, path);
            shotName = nullptr;
            tt::prof::lap(tt::prof::kCapture);
        }
        renderer.resetStats();
        C3D_Mtx m;
        const int eyes = stereoActive ? 2 : 1;
        C3D_FVec eyeRows[2];
        const bool placeScene = !golf.active() && !level.active() && !racing.active() && !estate.active() &&
                                !cogInterior.active() && (!minigame.active() || minigame.photoScene());
        const bool localHidden = tutorial.toonHidden() || minigame.toonHidden();
        const bool showLocalToon = !localHidden && transition.isToonVisible() &&
                                   player.cameraDistance() > kHideToonCameraDistance;
        tt::world::RemoteToons::Visible visibleRemotes{};
        constexpr int kToonShadows = tt::world::RemoteToons::kMax + 1;
        float shadowPos[4 * (kToonShadows + tt::net::kMaxNpcs + tt::net::kMaxTreasures + tt::net::kMaxCChars + tt::net::kMaxSuits)];
        tt::world::ShadowSlope slopes[kToonShadows + tt::net::kMaxCChars];
        int toonShadows = 0, shadowCount = 0;
        for (int e = 0; e < eyes; e++) {
            C3D_RenderTarget* target = e == 0 ? renderer.topLeft() : renderer.topRight();
            const int eyeSign = stereoActive ? (e == 0 ? -1 : 1) : 0;
            // Indoors (interiors, facilities) gaps show OTPGlobals.DefaultBackgroundColor (0.3 grey),
            // not the playground sky blue.
            // Outdoors the clear and the draw-distance fog take the hood sky's horizon colour
            // (TT blue, BR grey, MM sunset, DL night), so distant chunks fade into the dome.
            const float* hz = sky.horizon();
            const auto hzByte = [](float v) { return u32(v * 255.0f + 0.5f); };
            renderer.setBackground(indoors ? 0x4C4C4CFF
                                           : hzByte(hz[0]) << 24 | hzByte(hz[1]) << 16 | hzByte(hz[2]) << 8 | 0xFF);
            if (minigame.active()) minigame.applyWorld(renderer);
            else {
                minigame.releaseWorld(renderer); // far plane 0 restores the quality profile
                static bool golfFov = false; // camLens.setFov(60, 46.8265) while the board is up
                if (level.active() && level.games().golfPlaying()) {
                    renderer.setFovY(tt::world::BustACog::kCameraFovY);
                    golfFov = true;
                } else if (golfFov) {
                    renderer.setFovY(0.0f);
                    golfFov = false;
                }
                // Outdoor sky fog fades the draw-distance cutoff. Donald's Dock white fog and
                // underwater fog are already on (world/water.cpp); do not replace them. Indoors
                // keep the flat grey clear. Stereo uses this same LUT for both eyes.
                // Hoods with an upstream camera far (Cog HQs, Acorn Acres, Goofy Speedway) have no
                // draw-distance fog; Acorn Acres' underwater fog stays.
                const tt::render::Quality& q = tt::render::activeQuality();
                if (racing.active() && racing.urban())
                    renderer.setFog(0.6f, 0.7f, 0.8f, 200.0f, 650.0f); // DistributedRace.loadFog TrackFog
                else if (indoors) renderer.clearFog();
                else if (water.fogActive()) {
                } else if (tt::render::fogDisabled(q)) renderer.clearFog();
                else renderer.setFog(hz[0], hz[1], hz[2], q.fogStart, q.fogEnd); // no-op when unchanged
            }
            renderer.beginWorld(target, player.cameraEye(), player.cameraTarget(), slider, eyeSign);
            eyeRows[e] = renderer.horizontalProjection();
            if (zonePhase != ZonePhase::Idle) {
                zoneLoad.drawCard(renderer, player.cameraEye(), player.cameraTarget());
                continue;
            }
            if (e == 0) suits.selectStreetWalkers(renderer, player.x(), player.y(), stereoActive);

            if (golf.active()) {
                golf.draw(renderer);
                tt::prof::lap(tt::prof::kGolfDraw);
            } else if (minigame.active()) {
                // ---- qafix: Photo uses the real hood, not a viewfinder model as scenery ----
                if (minigame.photoScene()) place.draw(renderer, player.cameraEye());
                // ---- end qafix ----
                minigame.draw(renderer);
                suits.draw(renderer); // ---- minigame Cogs (MinigameSession::cogs) ----
                {
                    // The other participants a game places from its own state (Race, Pattern).
                    tt::game::MinigamePlayer placed[tt::net::kMinigamePlayers];
                    const int numPlaced = minigame.placedPlayers(net, drawMs, placed, tt::net::kMinigamePlayers);
                    for (int i = 0; i < numPlaced; ++i)
                        remoteToons.placeExternal(placed[i].doId, placed[i].x, placed[i].y, placed[i].z, placed[i].h);
                    if (numPlaced > 0) {
                        float tx, ty, tz, th;
                        minigame.toonPose(&tx, &ty, &tz, &th);
                        remoteToons.draw(renderer, tx, ty);
                    }
                }
                if (minigame.inGame() && minigame.smoothedPlayers()) {
                    // The other participants, at their broadcast poses (startSmooth games).
                    float tx, ty, tz, th;
                    minigame.toonPose(&tx, &ty, &tz, &th);
                    remoteToons.draw(renderer, tx, ty);
                }
                tt::prof::lap(tt::prof::kMinigameDraw); // the playground is hidden while we are away
            } else if (level.active()) {
                level.draw(renderer, player.cameraEye());
            } else if (racing.active()) {
                sky.draw(renderer, player.cameraEye(), false); // startCloudSky, setFogOff
                racing.drawBackground(renderer);
                racing.draw(renderer, net);
                tt::prof::lap(tt::prof::kRacingDraw);
            } else if (estate.active()) {
                estate.draw(renderer, net);
                tt::prof::lap(tt::prof::kEstateDraw);
            } else if (cogInterior.active()) {
                cogInterior.draw(renderer, drawMs);
            } else {
                // Donald's Dock's white / underwater fog (world/water.cpp) covers its sky too.
                sky.draw(renderer, player.cameraEye(), water.fogActive());
                place.draw(renderer, player.cameraEye());
                if (autotest.traceOrbit() && e == eyes - 1 && place.streamed()) {
                    // One trace per applied motion input, after the last eye.
                    char plan[240];
                    place.zone().describePlan(plan, sizeof(plan));
                    TT_LOG("orbit trace: %s", plan);
                }
            }
            // ---- clerks: preview the selected body/equipped accessory components ----
            if (clerkKartPreview.active())
                clerkKartPreview.draw(renderer, player.x() + 5, player.y() + 6, player.z(),
                                      float(drawMs % 12000) * .03f);
            // ---- end clerks ----
            pets.draw(renderer, net);
            tt::prof::lap(tt::prof::kDrawPlace);

            // Share selection and floor contacts across both eyes. Minigames can
            // re-pose their players per eye above and use their own stage.
            // The purchase room detaches the reward lineup. Do not project
            // the old playground floor or its shadows onto the shop wall.
            if (!minigame.toonHidden() && (e == 0 || minigame.active())) {
                visibleRemotes = remoteToons.selectVisible(player.x(), player.y());
                shadowPos[0] = player.x();
                shadowPos[1] = player.y();
                shadowPos[2] = player.groundZ();
                shadowPos[3] = localLook.valid() ? localLook.scale : 1.0f;
                slopes[0] = tt::world::ShadowSlope::fromNormal(player.groundNormal());
                toonShadows = 1 + remoteToons.shadowPositions(shadowPos + 4, visibleRemotes);
                const bool inPlace = placeScene && !minigame.active();
                for (int i = 1; i < toonShadows; ++i) {
                    slopes[i] = inPlace && visibleRemotes.project[i - 1]
                                    ? tt::world::projectRemoteShadow(place.collision(), shadowPos + 4 * i)
                                    : tt::world::ShadowSlope{0, 0};
                }
                // The character walking past TTC HQ also crosses the sloping
                // paving. Keep scripted heights in other hoods untouched.
                shadowCount = toonShadows + cchars.shadowPositions(shadowPos + 4 * toonShadows, tt::net::kMaxCChars);
                if (inPlace && place.zoneId() == 2000) {
                    for (int i = toonShadows; i < shadowCount; ++i)
                        slopes[i] = tt::world::projectRemoteShadow(place.collision(), shadowPos + 4 * i);
                    toonShadows = shadowCount;
                }
                shadowCount += zoneActors.shadowPositions(shadowPos + 4 * shadowCount, tt::net::kMaxNpcs + tt::net::kMaxTreasures);
                shadowCount += suits.shadowPositions(shadowPos + 4 * shadowCount, tt::net::kMaxSuits);
            }
            {
                renderer.setBaseTint(0.0f, 0.0f, 0.0f, kShadowGray);
                for (int i = tutorial.toonHidden() ? 1 : 0; i < shadowCount; i++) {
                    const float* pos = shadowPos + 4 * i;
                    const float sc = kShadowScale * pos[3];
                    Mtx_Identity(&m);
                    Mtx_Translate(&m, pos[0], pos[1], pos[2] + 0.05f, true);
                    Mtx_Scale(&m, sc, sc, sc);
                    if (i < toonShadows) {
                        m.r[2].x = sc * slopes[i].x;
                        m.r[2].y = sc * slopes[i].y;
                    }
                    renderer.drawModel(dropShadow, m);
                }
                renderer.setBaseTint(1.0f, 1.0f, 1.0f, 1.0f);
            }
            tt::prof::lap(tt::prof::kDrawShadow);
            player.worldMatrix(&m);
            if (level.active() && level.games().moleFlight().active) {
                // The throw's spins: geomNode H turns inside rotNode, whose P turns about half height.
                using LG = tt::world::LevelGames;
                const LG::MoleFlight& fl = level.games().moleFlight();
                float u = (int32_t(drawMs - fl.startMs) / 1000.0f - LG::kMoleFlightWait) /
                          LG::kMoleFlightDur;
                u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
                const float half = player.cameraHeight() * 0.5f; // about toon.getHeight() / 2
                Mtx_Translate(&m, 0.0f, 0.0f, half, true);
                Mtx_RotateX(&m, fl.pRot * 2.0f * 3.14159265f * u, true);
                Mtx_Translate(&m, 0.0f, 0.0f, -half, true);
                Mtx_RotateZ(&m, fl.hRot * 2.0f * 3.14159265f * u, true);
            }
            if (squishAge >= 0.0f && squishAge < 1.7f) {
                // Toon.enterSquish: to (2, 2, 0.025) in 0.1 s, hold 1 s, then after 0.4 s pop
                // 1.4 -> 0.8 -> 1 (0.1 / 0.05 / 0.033 s).
                auto smooth = [](float u) { return u * u * (3 - 2 * u); };
                const float t = squishAge;
                float sx = 1, sz = 1;
                if (t < 0.1f) {
                    const float u = smooth(t / 0.1f);
                    sx = 1 + u, sz = 1 + (0.025f - 1) * u;
                } else if (t < 1.5f) {
                    sx = 2, sz = 0.025f;
                } else if (t < 1.6f) {
                    const float u = smooth((t - 1.5f) / 0.1f);
                    sx = 2 + (1.4f - 2) * u, sz = 0.025f + (1.4f - 0.025f) * u;
                } else if (t < 1.65f) {
                    sx = sz = 1.4f + (0.8f - 1.4f) * smooth((t - 1.6f) / 0.05f);
                } else {
                    sx = sz = 0.8f + 0.2f * smooth(std::min(1.0f, (t - 1.65f) / 0.033f));
                }
                Mtx_Scale(&m, sx, sx, sz);
            }
            // Like upstream's camera-too-close fade: don't draw the toon around the camera.
            // The Toon tab colour picker is an offline preview; online the server's DNA wins.
            if (!racing.driving() && showLocalToon) {
                if (transition.toonScale() != 1.0f) {
                    const float ts = transition.toonScale();
                    Mtx_Scale(&m, ts, ts, ts);
                }
                localToon.draw(renderer, m, localLookFromServer ? nullptr : &tints);
                if (minigame.inScene()) minigame.drawHeld(renderer, localToon);
            }
            // ---- racing2 ----
            if (racing.driving() && !racing.active())
                racing.draw(renderer, net);
            if (racing.driving())
                racing.drawToons(renderer, localToon, remoteToons, net.avatarId());
            else
                remoteToons.draw(renderer, visibleRemotes);
            // ---- end racing2 ----
            tt::prof::lap(tt::prof::kDrawToons);
            zoneActors.draw(renderer, player.cameraEye());
            // [interior life]
            interiorLife.draw(renderer);
            // [end interior life]
            trophies.draw(renderer);
            // A minigame's scene replaces the playground (only Photo Fun shoots the real hood): the
            // place's own props and movers stay out of it (the TTC HQ telescope stood in the Ring Game).
            const bool placeShown = !cogInterior.active() && (!minigame.inScene() || minigame.photoScene());
            if (placeShown) boat.draw(renderer);
            cchars.draw(renderer);
            // ---- tutorial ----
            if (tutorial.charShown() && tutorialChar.ensure(tutorial.femaleChar())) tutorialChar.draw(renderer, tutorial);
            else if (!tutorial.active() && tutorialChar.loaded()) tutorialChar.unload(); // UNLOAD_CHAR
            // ---- end tutorial ----
            // The car stands parked with no DistributedTrolley too (offline), as the playground shows it.
            if (placeShown) {
                if (!golf.active()) trolley.draw(renderer, net, drawMs);
                waterfall.draw(renderer, drawMs);
                animProps.draw(renderer, player.cameraEye().x, player.cameraEye().y, drawMs);
                gsBlimp.draw(renderer, drawMs);
                cashbotTrains.draw(renderer);
                brSnow.draw(renderer, player.cameraEye(), drawMs);
                if (netStarted) butterflies.draw(renderer, net, player.cameraEye().x, player.cameraEye().y, drawMs);
                dgFlower.draw(renderer, drawMs);
            }
            if (netStarted && !golf.active()) golf.drawKart(renderer, net);
            fishing.draw(renderer);
            suits.draw(renderer);
            if (battle.active()) {
                battleFx.draw(renderer, &battle, localLook.valid() ? &localLook : nullptr);
            }
            if (netStarted && placeScene) cogBuildings.draw(renderer, net, drawMs);
            if (autotest.active() && !strncmp(autotest.label(), "cog showcase", 12)) {
                // Test-only: four real Cogs in front of the toon: one per department, or for
                // "cog showcase N" (1..8) the Nth four of SuitDNA.suitHeadTypes.
                static const char* const kDepts[4] = {"f", "bf", "sc", "cc"};
                static const char* const kAll[32] = {"f",  "p",  "ym", "mm", "ds", "hh", "cr", "tbc",
                                                     "bf", "b",  "dt", "ac", "bs", "sd", "le", "bw",
                                                     "sc", "pp", "tw", "bc", "nc", "mb", "ls", "rb",
                                                     "cc", "tm", "nd", "gh", "ms", "tf", "m",  "mh"};
                const int set = autotest.label()[12] == ' ' ? atoi(autotest.label() + 13) : 0;
                const char* const* kShow = set >= 1 && set <= 8 ? kAll + (set - 1) * 4 : kDepts;
                const float hh = player.headingDeg() * kDegToRad;
                for (int i = 0; i < 4; i++) {
                    const float side = (i - 1.5f) * 4.0f, ahead = 12.0f;
                    suits.drawShowcase(renderer, kShow[i], player.x() - sinf(hh) * ahead + cosf(hh) * side,
                                       player.y() + cosf(hh) * ahead + sinf(hh) * side, player.z(),
                                       player.headingDeg() + 180.0f, i % 2 == 1, static_cast<float>(drawMs % 100000) / 1000.0f);
                    if (set >= 1 && (drawMs / 1500) % 2) {
                        // Every other 1.5 s, the battle hit splats over the Cogs: squirt splash,
                        // then each pie splat (the Cogs show clean in between).
                        static const int kSplat[4][2] = {{5, 0}, {4, 0}, {4, 1}, {4, 2}};
                        battleFx.drawSplatDemo(renderer, kSplat[i][0], kSplat[i][1],
                                               player.x() - sinf(hh) * ahead + cosf(hh) * side,
                                               player.y() + cosf(hh) * ahead + sinf(hh) * side, player.z() + 2.0f,
                                               player.headingDeg() + 180.0f, 0.2f);
                    }
                }
            }
            tt::prof::lap(tt::prof::kDrawActors);
            // Stress toons: a grid in front of the player, facing it, so they are on screen.
            const float h = player.headingDeg() * kDegToRad;
            const float fx = -sinf(h), fy = cosf(h); // forward
            for (int i = 0; i < uiState.stressToons && i < kMaxStressToons; i++) {
                const float side = (i % kStressCols - (kStressCols - 1) * 0.5f) * kStressSpacing;
                const float ahead = 10.0f + (i / kStressCols) * kStressSpacing;
                const Prop p{nullptr, player.x() + fx * ahead + fy * side, player.y() + fy * ahead - fx * side,
                             player.z(), player.headingDeg() + 180.0f};
                propMatrix(p, &m);
                stressToons[i].draw(renderer, m, localLookFromServer ? nullptr : &tints);
            }
            tt::prof::lap(tt::prof::kDrawToons);
            transition.drawWorld(renderer);
        }
        renderer.endWorld();
        if (zonePhase == ZonePhase::Idle) {
        lastStats = renderer.stats();
        lastCmdBufUsage = C3D_GetCmdBufUsage();

        // citro2d state must be re-bound after our custom shader.
        C2D_Prepare();
        {
            // Nametag + speech balloon over the head (toon height + 0.5, Avatar.py).
            C3D_Mtx proj, view;
            // The world pass's lens (a minigame may set its own, MinigameSession::applyWorld).
            Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(renderer.fovY()), C3D_AspectRatioTop,
                          tt::render::Renderer::kNear, renderer.farPlane(), false);
            Mtx_LookAt(&view, player.cameraEye(), player.cameraTarget(), FVec3_New(0.0f, 0.0f, 1.0f), false);
            balloons.begin();
            float sx, sy, depth;
            // ---- tutorial ---- HIDE localToon (tutorial_blocker's close-up) hides the whole Toon, nametag too
            // Toon.putOnSuit: SuitBaseNameWithLevel at the suit's height + 1.3.
            const tt::world::SuitInfo* mySuit = nullptr;
            for (const tt::world::SuitInfo& info : tt::world::kSuitTypes)
                if (localToon.disguise() && !strcmp(info.code, localToon.disguise())) mySuit = &info;
            const float myTagZ = mySuit ? mySuit->height + 1.3f : localLook.nametagHeight;
            // Drivers are drawn on the kart. A hidden body has no floating
            // name, but live speech can still use a visible head anchor.
            if (!localHidden && (showLocalToon || racing.driving() || balloons.showingSpeech(myPhrase, myPhraseAge)) &&
                tt::ui::projectToScreen(proj, view, player.x(), player.y(), player.z() + myTagZ, &sx, &sy, &depth)) {
                // Offline there is no server name: show the one the server gives an unnamed Toon
                // of this look (the Toon tab's body colour is an allColorsList index).
                static char offlineName[32];
                static int offlineColor = -1;
                if (offlineColor != uiState.bodyColor) {
                    tt::world::ToonDna dna = tt::world::defaultToonDna();
                    dna.headColor = static_cast<uint8_t>(uiState.bodyColor);
                    tt::world::defaultName(dna, offlineName, sizeof offlineName);
                    offlineColor = uiState.bodyColor;
                }
                const char* myName = netStarted && net.avatarName()[0] ? net.avatarName() : offlineName;
                static char suitLabel[96];
                if (mySuit) {
                    const char d = mySuit->dept;
                    const int dept = d == 'c' ? 0 : d == 'l' ? 1 : d == 'm' ? 2 : 3;
                    snprintf(suitLabel, sizeof suitLabel, "%s\n%s\nLevel %d", myName, mySuit->name,
                             net.ownBook().cogLevels[dept] + 1);
                    myName = suitLabel;
                }
                balloons.addSpeaker(sx, sy, myName, myPhrase, myPhraseAge, depth);
            }
            // ---- tutorial ---- Mickey / Minnie's lines over their own head (CC_CHAT_CONFIRM classicChar)
            if (tutorial.charShown() && tutorialChar.loaded() && tutorial.speaker() == tt::quest::ScriptVar::ClassicChar &&
                tutorial.text()[0]) {
                const tt::quest::ScriptXform& cx = tutorial.xform(tt::quest::ScriptVar::ClassicChar);
                float csx, csy, cdepth;
                if (tt::ui::projectToScreen(proj, view, cx.pos[0], cx.pos[1], cx.pos[2] + tt::world::TutorialChar::kHeight + 0.5f,
                                            &csx, &csy, &cdepth))
                    balloons.addSpeaker(csx, csy, tutorialChar.name(), tutorial.text(), 0.0f, cdepth);
            // ---- end tutorial ----
            }
            // ---- racing2 ----
            if (racing.active())
                racing.addBalloons(balloons, proj, view, net);
            else if (!minigame.toonHidden())
                remoteToons.addBalloons(balloons, proj, view, net);
            // ---- end racing2 ----
            {
                u32 talker = 0;
                const char* said = talk.speech(&talker);
                // ---- tutorial ----
                // tutorial_mickey ends on LOCAL_CHAT_PERSIST "Come here!": it stays over Tom until
                // the player walks up to him (quest_assign_101 opens with CLEAR_CHAT npc).
                if (talk.locked()) tutorial.dropPersist();
                if ((tutorial.active() || tutorial.persisting()) && tutorial.text()[0] &&
                    talk.phase() != tt::quest::Talk::Phase::Script &&
                    !(tutorial.speaker() == tt::quest::ScriptVar::ClassicChar && tutorialChar.loaded())) {
                    // Mickey's intro is said over Tom (no classic-char actor in his room); Flippy's
                    // SpeedChat lesson over Flippy.
                    talker = tutorialSpeaker ? tutorialSpeaker : net.tutorialInterior().npcDoId;
                    said = tutorial.text();
                }
                // ---- end tutorial ----
                if (!said) said = shop.clerkSpeech(tt::net::plat::nowMs(), &talker);
                if (!said) said = tailor.tailorSpeech(tt::net::plat::nowMs(), &talker);
                if (!said) said = serviceClerks.clerkSpeech(tt::net::plat::nowMs(), &talker);
                zoneActors.setSpeech(talker, said, said && tutorial.reversed() && !strcmp(said, tutorial.text()));
                // ---- tutorial ---- the reward movie's Tom (setLocalPageChat / setChatAbsolute)
                if (const char* line = tutorialReward.tomLine()) zoneActors.setSpeech(tt::world::TutorialReward::kTomId, line);
            }
            zoneActors.addBalloons(balloons, proj, view);
            cchars.addBalloons(balloons, proj, view);
            suits.addBalloons(balloons, proj, view);
            // [interior life]
            interiorLife.addBalloons(balloons, proj, view, localLook.valid() ? localLook.nametagHeight : 4.0f);
            // [end interior life]
            for (int i = 0; i < battle.numPopups(); i++) { // damage numbers over the fighters
                const tt::world::BattlePopup& p = battle.popup(i);
                float sx, sy, depth;
                if (tt::ui::projectToScreen(proj, view, p.x, p.y, p.z, &sx, &sy, &depth)) {
                    balloons.addSpeaker(sx, sy - p.rise * p.age, p.text, nullptr, 99.0f, 0.0f, p.color);
                }
            }
            // DistributedToon.showHpText: toonUp / takeDamage (HQ Harry's +1 Laff, treasures, the playground heal)
            // rises from half the Toon's height to height + 1.5 in 1 s (easeOut), stays 0.85 s, then goes
            char hpText[8]; // addSpeaker borrows the string until balloons.draw below
            if (netStarted && !battle.active() && !tutorial.toonHidden()) {
                const tt::net::OwnStats& st = net.ownStats();
                const uint32_t age = tt::net::plat::nowMs() - st.hpTextMs;
                if (st.hpTextMs && st.hpTextValue && age < 1950) {
                    const float h = localLook.valid() ? localLook.nametagHeight - 0.5f : 3.5f;
                    const float u = age < 1000 ? age / 1000.0f : 1.0f;
                    const float z = h * 0.5f + (h * 0.5f + 1.5f) * (3.0f * u - u * u * u) * 0.5f;
                    float hx, hy, hd;
                    if (tt::ui::projectToScreen(proj, view, player.x(), player.y(), player.z() + z, &hx, &hy, &hd)) {
                        snprintf(hpText, sizeof(hpText), st.hpTextValue > 0 ? "+%d" : "%d", int(st.hpTextValue));
                        // green (0, 0.9, 0) / red (0.9, 0, 0), ABGR as ui::Balloons takes it
                        balloons.addSpeaker(hx, hy, hpText, nullptr, 99.0f, 0.0f, st.hpTextValue > 0 ? 0xFF00E600 : 0xFF0000E6);
                    }
                }
            }
            auto* right = stereoActive ? renderer.topRight() : nullptr;
            const bool trolleyClock = netStarted && placeScene && trolley.countdown(net, drawMs) >= 0;
            const bool cogClock = netStarted && placeScene && cogBuildings.hasCountdown(net);
            if (placeScene && (trolleyClock || cogClock || (netStarted && gsBoards.hasText()) ||
                               interiorLife.hasText() || trophies.hasText())) {
                tt::ui::drawTopOverlay(renderer.topLeft(), right, [&](int eye) {
                    C3D_Mtx lens = proj;
                    lens.r[1] = eyeRows[eye];
                    if (netStarted) gsBoards.draw2D(net, lens, view);
                    if (trolleyClock) trolley.draw2D(net, lens, view, drawMs);
                    if (cogClock) cogBuildings.draw2D(net, lens, view, player.cameraEye(), drawMs);
                    interiorLife.draw2D(lens, view);
                    trophies.draw2D(lens, view);
                });
            }
            if (netStarted && minigame.hasOverlay()) {
                tt::ui::drawTopOverlay(renderer.topLeft(), right, [&](int eye) {
                    minigame.draw2D(net, eye ? right : renderer.topLeft());
                });
            }
            if (!minigame.nametagsCovered()) {
                balloons.draw(renderer.topLeft(), right, eyeRows);
            }
            tt::prof::lap(tt::prof::kBalloons);
            tt::ui::HudValues hv;
            hv.online = netStarted && net.inZone();
            if (hv.online) {
                const tt::net::OwnStats& st = net.ownStats();
                hv.hp = st.hp;
                hv.maxHp = st.maxHp;
                hv.money = st.money;
                hv.maxMoney = st.maxMoney;
                for (int i = 0; i < 3; i++) hv.headRgb[i] = localLook.tints.rgba[tt::render::kTintHead][i];
                tt::world::ToonDna hudDna;
                if (tt::world::parseNetString(net.avatarDna(), tt::net::kDnaSize, &hudDna)) {
                    hv.species = static_cast<int>(tt::world::species(hudDna)); // the laff meter's head
                }
            }
            hv.laffOnBottom = ui.laffShown();
            hv.laffHidden = !tutorial.laffShown(); // enterTutorialHood: laffMeter.obscure(1)
            // exitTrolley stops (hides) the laff meter and no minigame starts it while on stage.
            if (minigame.inScene()) hv.laffHidden = true;
            {
                int demoHp = -1, demoMax = 15;
                float grow = 0.0f;
                if (tutorial.laffDemo(&demoHp, &demoMax, &grow)) {
                    if (demoHp >= 0) {
                        hv.hp = demoHp;
                        hv.maxHp = demoMax;
                    }
                    hv.laffGrow = grow;
                    hv.laffOnBottom = false; // the lesson's meter is on the top screen, over Tom's room
                }
            }
            hv.toast = toast;
            hv.fishing = fishing.view();
            if (level.active()) { // the country club's info line and the mole game's score and clock
                const u32 now = tt::net::plat::nowMs();
                hv.infoText = level.games().infoText(now, &hv.infoAlpha);
                const char* label;
                int secs;
                if (level.games().gameHud(&label, &secs, now)) {
                    hv.gameLabel = label;
                    hv.timerBelowSeconds = secs;
                }
                hv.golfExit = level.games().golfPlaying();
                hv.bonusText = level.games().bonusBoard(now, &hv.bonusTrack, &hv.bonusLevel);
            }
            if (battle.active() && netStarted) hv.timerSeconds = battleView.secondsLeft;
            if (const tt::ui::MinigamePurchasePanel* buy = tt::ui::MinigamePurchasePanel::activeInstance())
                hv.timerSeconds = buy->secondsLeft(tt::net::plat::nowMs());
            if (ui.shop().active()) hv.timerSeconds = ui.shop().secondsLeft(tt::net::plat::nowMs());
            hv.photoViewfinder = minigame.active() && minigame.photoScene() && !minigame.loadingAssets();
            if (racing.driving() || racing.active()) {
                hv.racing = true;
                racing.fillHud(&hv.race, net);
                // The racetrack has no Place, so the laff meter is never started there; RaceGUI's
                // place number sits in its corner.
                if (hv.race.active) hv.laffHidden = true;
            }
            hud.draw(renderer.topLeft(), right, hv);
            transition.drawFade(renderer, stereoActive);
            tt::prof::lap(tt::prof::kHud);
        }
        // ---- racing2 ----
        static tt::ui::RacingView racingView;
        if (racing.active())
            racing.fillView(&racingView, net);
        // ---- end racing2 ----
        tt::ui::Context ctx{};
        if (racing.hudVisible()) { // ---- racing2 ----
            ctx.racing = racing.active() ? &racingView : nullptr; // ---- racing2 ----
            ctx.infoTitle = racing.hudTitle();
            ctx.infoLines[0] = racing.hudLine(0);
            ctx.infoLines[1] = racing.hudLine(1);
            ctx.infoLines[2] = racing.hudLine(2);
        }
        ctx.playerX = player.x();
        ctx.playerY = player.y();
        ctx.playerHeadingDeg = player.headingDeg();
        ctx.zoneMinX = place.boundsMin()[0];
        ctx.zoneMinY = place.boundsMin()[1];
        ctx.zoneMaxX = place.boundsMax()[0];
        ctx.zoneMaxY = place.boundsMax()[1];
        // Static landmarks plus other players (blue).
        tt::ui::MapMarker mapMarkers[kMaxMapMarkers];
        int numMapMarkers = 0;
        if (place.zoneId() != placeMarkersZone) {
            placeMarkersZone = place.zoneId();
            numPlaceMarkers = 0;
            if (place.kind() != tt::world::PlaceKind::Interior) {
                static const char* names[tt::world::Place::kMaxPoints];
                static float xy[2 * tt::world::Place::kMaxPoints];
                const int n = place.numPoints();
                for (int i = 0; i < n; i++) {
                    names[i] = place.pointAt(i).name;
                    xy[2 * i] = place.pointAt(i).x;
                    xy[2 * i + 1] = place.pointAt(i).y;
                }
                numPlaceMarkers = tt::ui::placeMarkers(place.kind() == tt::world::PlaceKind::Playground, names, xy, n,
                                                       placeMarkerList, kMaxMapMarkers / 2);
                // Older TTC anchor sets (romfs) predate trolley_station: use the trolley's own.
                bool trolleyShown = false;
                for (int i = 0; i < numPlaceMarkers; i++) trolleyShown |= placeMarkerList[i].color == tt::ui::kMarkTrolley;
                if (!trolleyShown && trolley.hasStation() && trolley.hood() == place.zoneId() &&
                    numPlaceMarkers < kMaxMapMarkers / 2)
                    placeMarkerList[numPlaceMarkers++] = {trolley.stationX(), trolley.stationY(), tt::ui::kMarkTrolley};
            }
        }
        for (int i = 0; i < numPlaceMarkers; i++) mapMarkers[numMapMarkers++] = placeMarkerList[i];
        // The place outside, as we last saw it: indoors the Map keeps showing it, with the arrow
        // where we went in (an interior is zone - zone % 100 + 500 + block of its street / playground).
        const u32 hereZone = place.zoneId();
        u32 mapIndoorsFile = 0; // the minimap file shown inside a building
        if (place.kind() == tt::world::PlaceKind::Playground || place.kind() == tt::world::PlaceKind::Street) {
            mapOutsideFile = place.kind() == tt::world::PlaceKind::Street ? hereZone - hereZone % 100 : hereZone;
            mapOutsideX = player.x(), mapOutsideY = player.y(), mapOutsideH = player.headingDeg();
            for (int k = 0; k < 2; k++) mapOutsideMin[k] = place.boundsMin()[k], mapOutsideMax[k] = place.boundsMax()[k];
            mapOutsideCount = numPlaceMarkers;
            for (int i = 0; i < numPlaceMarkers; i++) mapOutsideMarkers[i] = placeMarkerList[i];
        } else if (place.kind() == tt::world::PlaceKind::Interior && hereZone % 1000 >= 500 && mapOutsideFile &&
                   hereZone - hereZone % 100 - 500 == mapOutsideFile) {
            ctx.mapOutside = true;
            mapIndoorsFile = mapOutsideFile;
            ctx.playerX = mapOutsideX, ctx.playerY = mapOutsideY, ctx.playerHeadingDeg = mapOutsideH;
            ctx.zoneMinX = mapOutsideMin[0], ctx.zoneMinY = mapOutsideMin[1];
            ctx.zoneMaxX = mapOutsideMax[0], ctx.zoneMaxY = mapOutsideMax[1];
            numMapMarkers = 0;
            for (int i = 0; i < mapOutsideCount; i++) mapMarkers[numMapMarkers++] = mapOutsideMarkers[i];
        } else if (place.kind() == tt::world::PlaceKind::Interior && hereZone % 1000 >= 500) {
            // Arrived indoors without walking in (teleport, reconnect): the outside map alone.
            ctx.mapOutside = ctx.mapNoArrow = true;
            mapIndoorsFile = hereZone - hereZone % 100 - 500;
            numMapMarkers = 0;
        }
        float remoteXY[2 * kMaxMapMarkers];
        const int numRemote = ctx.mapOutside ? 0 : remoteToons.mapPositions(remoteXY, kMaxMapMarkers - numMapMarkers);
        for (int i = 0; i < numRemote; i++) {
            mapMarkers[numMapMarkers++] = {remoteXY[2 * i], remoteXY[2 * i + 1], tt::ui::kMarkToon};
        }
        ctx.markers = mapMarkers;
        ctx.numMarkers = numMapMarkers;
        ctx.fps = fps;
        ctx.targetFps = uiState.highFrameRate ? 60 : 30;
        ctx.frameIntervals = pacing.intervals;
        ctx.lateFrames = pacing.missed;
        ctx.cpuMs = frameCpuMs();
        ctx.gpuMs = C3D_GetDrawingTime();
        ctx.drawCalls = lastStats.drawCalls;
        ctx.triangles = lastStats.triangles;
        ctx.modelsDrawn = lastStats.modelsDrawn;
        ctx.modelsCulled = lastStats.modelsCulled;
        ctx.isNew3ds = isNew3ds;
        ctx.zoneId = place.zoneId();
        ctx.currentZone = place.zoneId();
        ctx.currentHood = tt::world::hoodOf(place.zoneId());
        ctx.hoodsAvailable = hoodsAvailable;
        if (netStarted) {
            ctx.netState = tt::net::stateName(net.state());
            ctx.netInBps = netInBps;
            ctx.netOutBps = netOutBps;
            ctx.remoteToons = remoteToons.count();
            // ---- clerks: authoritative Doodle owner state in the Toon tab ----
            ctx.clerkProfile = &net.clerkProfile();
            for (int slot = 0; slot < tt::net::kMaxPets; ++slot) {
                const auto &pet = net.petSlot(slot);
                if (pet.active && pet.doId == net.clerkProfile().petId)
                    ctx.petName = pet.name;
            }
            // ---- end clerks ----
            ctx.stats = &net.ownStats();
            // MapPage: teleportAccess and hoodsVisited. The world script's teleport steps run with
            // fresh test toons, so scripted runs keep every hood open (main logs it once).
            static bool loggedScriptHoods = false;
            if (autotest.active() && !loggedScriptHoods) {
                TT_LOG("map: autotest keeps every hood teleportable (players need teleportAccess)");
                loggedScriptHoods = true;
            }
            if (net.ownStats().hasTeleportAccess && !autotest.active()) {
                ctx.hoodsTeleport = ctx.hoodsVisited = 0;
                for (int i = 0; i < tt::ui::kNumTeleportHoods; i++) {
                    const unsigned bit = 1u << (tt::ui::kTeleportHoods[i] / 1000);
                    if (net.ownStats().teleportAccess & bit) ctx.hoodsTeleport |= 1u << i;
                    if (net.ownStats().hoodsVisited & bit) ctx.hoodsVisited |= 1u << i;
                }
            }
            ctx.homeAvailable = net.hasEstateManager();
            ctx.toonName = net.avatarName();
            for (int i = 0; i < 3; i++) ctx.headRgb[i] = localLook.tints.rgba[tt::render::kTintHead][i];
            ctx.groups = &net.groups();
            ctx.selfId = net.avatarId();
            {
                tt::world::ToonDna tabDna;
                if (tt::world::parseNetString(net.avatarDna(), tt::net::kDnaSize, &tabDna))
                    ctx.species = static_cast<int>(tt::world::species(tabDna)); // the Toon tab's laff meter
            }
            ctx.book = &net.ownBook();
            ctx.fish = &net.ownFish();
            ctx.districts = net.districts();
            ctx.numDistricts = net.numDistricts();
            const tt::net::OwnStats& st = net.ownStats();
            if (st.hasGags) {
                ctx.gagExp = st.experience;
                ctx.gagCount = st.inventory;
                ctx.trackAccess = st.trackAccess;
                ctx.maxCarry = st.maxCarry;
            }
        }
        {
            // Baked minimap per exterior zone file: playgrounds by id, street cells by branch.
            const u32 z = place.zoneId();
            const tt::world::PlaceKind kind = tt::world::placeKind(z);
            ui.setMapZone(kind == tt::world::PlaceKind::Interior ? mapIndoorsFile
                          : kind == tt::world::PlaceKind::Street ? z - z % 100 : z, &place.mapPreview());
        }
        ctx.fishing = fishing.view();
        if (netStarted && net.inZone()) {
            ctx.quests = &net.ownQuests();
            // "book: tasks demo N" steps show sample QuestPosters of every kind (cog head,
            // department, any cog, visit, complete with the NPC to return to, gags, items).
            if (autotest.active() && !strncmp(autotest.label(), "book: tasks demo ", 17)) {
                static tt::net::OwnQuests demo;
                static const uint32_t kDemo[3][2][3] = {{{101, 0, 1000}, {166, 1, 3}},   // Flunky, Bossbots
                                                        {{164, 0, 2002}, {101, 1, 1000}}, // visit; complete
                                                        {{2159, 0, 1}, {1044, 2, 3}}};    // gags; recover
                const int n = (autotest.label()[17] - '1') % 3;
                demo.count = 2;
                demo.carryLimit = 2;
                for (int i = 0; i < 2; i++) {
                    demo.quests[i] = tt::net::QuestEntry{};
                    demo.quests[i].questId = kDemo[n][i][0];
                    demo.quests[i].progress = kDemo[n][i][1];
                    demo.quests[i].toNpc = kDemo[n][i][2];
                    demo.quests[i].reward = 100;
                }
                demo.version = 1000 + n;
                ctx.quests = &demo;
            }
            for (int i = 0; i < tt::net::kMaxRemoteToons && ctx.numNearby < 8; i++) {
                const tt::net::RemoteToon& t = net.remoteToonSlot(i);
                if (!t.active) continue;
                ctx.nearbyIds[ctx.numNearby] = t.doId;
                ctx.nearbyNames[ctx.numNearby++] = t.name;
            }
        }
        // ---- qafix: trolley owns its panel before the minigame hand-off ----
        if (trolley.seated()) {
            // Trolley.enterTrolleyBoarded: the countdown and the Hop off button (TTLocalizer.TrolleyHopOff).
            const int left = trolley.countdown(net, tt::net::plat::nowMs());
            ctx.infoTitle = "Trolley";
            ctx.infoLines[0] = "Waiting for the trolley to leave...";
            if (left >= 0) {
                snprintf(infoTimeBuf, sizeof(infoTimeBuf), "Time: %d", left);
                ctx.infoLines[1] = infoTimeBuf;
                ctx.infoButton = "Hop off";
            }
        }
        // ---- end qafix ----
        if (cogInterior.seated()) {
            const int left = cogInterior.elevatorCountdown(net, tt::net::plat::nowMs());
            ctx.infoTitle = "Cog elevator";
            ctx.infoLines[0] = left >= 0 ? "Leaving in a few seconds..." : "Riding to the next floor...";
            if (left >= 0) {
                snprintf(infoTimeBuf, sizeof(infoTimeBuf), "Time: %d", left);
                ctx.infoLines[1] = infoTimeBuf;
                ctx.infoButton = "Leave elevator"; // B as before
            }
        }
        if (minigame.active()) {
            ctx.infoTitle = minigame.title();
            for (int i = 0; i < 3; i++) ctx.infoLines[i] = minigame.line(i);
        }
        if (golf.active()) {
            ctx.infoTitle = golf.title();
            ctx.infoButton = golf.canSwing() && !golf.loadingAssets() ? "Swing" : nullptr;
            for (int i = 0; i < 3; i++) ctx.infoLines[i] = golf.line(i);
        }
        if (level.active() && level.loadingAssets()) {
            ctx.infoTitle = "Loading facility props";
            ctx.infoLines[0] = "Reading models and animations from SD...";
        }
        if ((golf.active() && golf.loadingAssets()) || (racing.active() && racing.loadingAssets()) ||
            (estate.active() && estate.loadingAssets())) {
            ctx.infoTitle = "Loading scene models";
            ctx.infoLines[0] = "Reading models from SD...";
        }
        if (minigame.inScene() && minigame.loadingAssets()) {
            ctx.infoTitle = "Loading minigame";
            ctx.infoLines[0] = "Reading models before ready...";
        }
        if (cogInterior.active() && cogInterior.loadingAssets()) {
            ctx.infoTitle = "Loading Cog building";
            ctx.infoLines[0] = "Reading floor models...";
        }
        if (suits.loadingAssets() && !ctx.infoTitle && !battle.inBattle()) {
            ctx.infoTitle = "Streaming Cog actors";
            ctx.infoLines[0] = "Reading models and clips...";
        }
        ui.draw(bottom, uiState, ctx);
        tt::prof::lap(tt::prof::kBottomUi);
        } else {
            const float prog = zonePhase == ZonePhase::Streaming ? place.streamProgress() : 0.12f;
            C2D_Prepare();
            zoneLoad.drawUi(renderer, bottom, stereoActive, zoneDest, prog);
            if (autotest.captureEnabled() && !zoneShotArmed) {
                zoneShotArmed = true;
                if (!shotName) shotName = "zone_load";
            }
        }

        ::tt::gpu::frameEnd();
        tt::prof::lap(tt::prof::kFrameEnd);
        tt::audio::update();
        tt::prof::lap(tt::prof::kAudio);
    }

    // Exit (HOME -> Close, power menu, START on a fatal screen). Bounded: every wait below
    // either has a timeout or is skipped once VBlank is gone (tt::gpu::frameSync), and teardown
    // runs in reverse init order: network (last up) first, audio before citro2d/citro3d.
    TT_LOG("exit: begin (vblank %s)", tt::gpu::vblankLive() ? "live" : "off");
    tt::log::setFlushEveryLine(true);
    ::tt::gpu::frameSync();
    tt::world::Place::shutdownPreview();
    sky.preview(0);
    if (netStarted) net.stop();
    if (netConnReady) netConn.shutdown();
    TT_LOG("exit: network down");
    if (latestLoadProfile[0] && !tt::loadprof::dump("sdmc:/3ds/toontown3ds/load_profile.txt", latestLoadProfile))
        TT_LOG("load: could not write load_profile.txt");
    frontEnd.shutdown();
    hud.shutdown();
    zoneActors.shutdown();
    cchars.shutdown();
    fishing.shutdown();
    minigame.shutdown();
    golf.shutdown();
    racing.shutdown(); // ---- racing2: release before AssetLoader and ToonCache ----
    trolley.shutdown();
    boat.setZone(0); // unloads the piers
    boat.shutdown();
    // ---- clerks: release preview before the loader ----
    clerkKartPreview.shutdown();
    // ---- end clerks ----
    tt::audio::cancelPreparedSfx(); // release the optional SD open before the loader stops
    tutorialChar.cancelPreview();
    tt::ui::cancelTutorialArtPreparation();
    tt::audio::cancelPreparedMusic();
    animProps.shutdown();
    cogBuildings.shutdown();
    tt::world::AssetLoader::shutdown();
    suits.shutdown();
    // [interior life]
    interiorLife.shutdown();
    trophies.shutdown();
    gsBoards.shutdown();
    cashbotTrains.shutdown();
    brSnow.shutdown();
    // [end interior life]
    battleFx.shutdown();
    TT_LOG("exit: world released");
    remoteToons.clear();
    toonCache.release(&localLook);
    toonCache.shutdown();
    transition.shutdown();
    dropShadow.unload();
    place.unload();
    balloons.shutdown();
    ui.shutdown();
    renderer.shutdown();
    tt::audio::shutdown(); // inited after C3D_Init: stop it first
    TT_LOG("exit: audio down");
    C2D_Fini();
    C3D_Fini();
    TT_LOG("exit: done");
    aptUnhook(&gAptCookie);
    tt::log::shutdown();
    // A worker left behind on HOME Close can still be reading the mount.
    // In that case the process owns it until teardown.
    if (tt::gpu::allWorkersJoined()) romfsExit();
    gfxExit();
    return 0;
}
