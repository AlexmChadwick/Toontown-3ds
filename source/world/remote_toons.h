// Other players' toons: spawned/updated from tt::net::Client events, smoothed
// toward their latest network pose, animated and labelled.
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "net/client.h"
#include "render/model.h"
#include "render/renderer.h"
#include "ui/balloons.h"
#include "world/boat.h"
#include "world/toon_avatar.h"
#include "world/toon_cache.h"
#include "world/toon_dna.h"

namespace tt::world {

class RemoteToons {
public:
    static constexpr int kMax = 8; // nearest-first visible cap (AGENTS.md M3.5 suggests 8-16)

    void init(ToonCache* cache) { cache_ = cache; }
    // Toons whose setParent token is kParentDonaldsBoat have boat-local poses; drawn through this boat.
    void setBoat(const BoatActor* boat) { boat_ = boat; }
    void handleEvent(const net::Event& ev, const net::Client& client);
    void clear();
    // Puts a phrase in a remote toon's chat balloon (avatar.setChatAbsolute), e.g. the
    // knock-knock lines; ignored for toons that are not here.
    void say(u32 doId, const char* phrase);
    void update(float dt);
    // A game that places players from its own state (Race lanes, Cannon shots) owns the pose
    // instead of the last broadcast sample. Call once per frame after update() and before
    // selectVisible(): this publishes the pose that both eyes, the shadows and the labels use.
    // With glide the toon snaps to its first placement and walks (smoothed) to later ones.
    void placeExternal(u32 doId, float x, float y, float z, float h, bool glide = false);
    // DistributedBattle runs the movie on every client: a Toon in our battle stands where the
    // battle puts it and plays the movie's clip (once from clipStartMs, or looped), this frame.
    void setBattlePose(u32 doId, float x, float y, float z, float h, ToonAnim anim, bool once, u32 clipStartMs);
    void clearBattlePoses();
    // DistributedBossCog.putToonInCogSuit / loseCogSuits for every toon in the scene: draw() suits
    // them in department `dept` (0..3), or none (-1), instead of their setCogIndex (kSuitNet).
    static constexpr int kSuitNet = -2;
    void setSuitMode(int dept) { suitMode_ = dept; }
    // A frame's nearest bodies. Their shadows and both eyes share the same
    // selection. Scripted cameras can still select from their own position.
    struct Visible {
        int count = 0;
        u8 slot[kMax];
        bool project[kMax];
    };
    Visible selectVisible(float cx, float cy);
    void draw(render::Renderer& renderer, const Visible& visible);
    void draw(render::Renderer& renderer, float cx, float cy) { draw(renderer, selectVisible(cx, cy)); }
    // Adds nametags/balloons for toons in front of the camera.
    // net supplies each toon's platform badge (net::Client::badgePlatformFor).
    void addBalloons(ui::Balloons& balloons, const C3D_Mtx& proj, const C3D_Mtx& view, const net::Client& net) const;
    int count() const { return count_; }
    const ToonAvatar* avatar(u32 doId) const; // nullptr if not visible
    // Appends up to maxOut map markers (x, y) for active toons; returns how many were written.
    int mapPositions(float* xy, int maxOut) const;
    // Feet positions + body scale (x, y, z, scale) of the selected toons.
    int shadowPositions(float* xyzs, const Visible& visible) const;

private:
    struct Remote {
        bool active = false;
        bool showName = false; // shares the current body and shadow selection
        u32 doId = 0;
        float x = 0, y = 0, z = 0, h = 0;     // displayed, in the parent's frame (boat-local while parent is the boat)
        float wx = 0, wy = 0, wz = 0, wh = 0; // displayed pose in the world (== x.. unless parented to the boat)
        u32 parent = 0;                       // setParent token last applied to the pose
        float tx = 0, ty = 0, tz = 0, th = 0; // latest network sample
        char name[32] = {};
        // Balloons keeps a pointer through both eyes. Do not pass a stack label.
        mutable char suitLabel[96] = {};
        u8 cogTypes[4] = {};   // setCogTypes / setCogParts: the suit a boss scene puts on
        u32 cogParts[4] = {};
        u8 cogLevels[4] = {};
        const char* netSuit = nullptr; // setCogIndex's disguise
        const char* shownSuit = nullptr; // the suit draw() put on (nametag)
        bool netRental = false;
        const char* phrase = nullptr;
        float phraseAge = 99.0f;
        ToonDna dna = defaultToonDna();
        bool hasDna = false;
        ToonLod lod = ToonLod::High;
        ToonLook look;
        ToonAvatar avatar;
        bool locomotion = true; // anim state "run"/"walk"/"Happy": clip follows speed
        ToonAnim stateAnim = kAnimNeutral;
        bool swimPitch = false; // Toon.enterSwim: geomNode P -89 (not swimhold)
        float stateRate = 1;
        u32 emoteSerial = 0;
        float catchFallAge = 2;
        float speed = 0;        // smoothed forward speed (units/s), for walk/run choice
        float gaitSpeed = 0;    // filtered only for walk/run selection between packets
        float turnRate = 0;
        float distSq = 0;
        // Tunnel transition playback (source/world/transition.*)
        float px = 0, py = 0, ph = 0; // game-placed pose at the last update, for the gait
        bool gamePlaced = false; // placeExternal owns the pose; broadcast samples are ignored
        bool battlePosed = false; // setBattlePose owns pose and clip this frame
        ToonAnim battleAnim = kAnimNeutral;
        bool battleOnce = false;
        u32 battleClipMs = 0;
        bool inTunnelTrack = false;
        bool isTunnelOut = false;
        bool tunnelHasPose = false; // a newer broadcast may take over after the track
        enum class Smoothing : u8 { Follow, AwaitPose, Snap };
        Smoothing smoothing = Smoothing::Follow;
        float tunnelAge = 0.0f;
        float tunnelDuration = 0.0f;
        float tunnelStraightDur = 0.0f;
        float tunnelStartX = 0.0f, tunnelStartY = 0.0f;
        float tunnelEndX = 0.0f;
        float tunnelOriginX = 0.0f, tunnelOriginY = 0.0f, tunnelOriginZ = 0.0f, tunnelOriginH = 0.0f;
    };
    Remote* find(u32 doId);
    void applyDisguise(Remote& r, const net::RemoteToon& t);
    int suitMode_ = kSuitNet;
    void applyDna(Remote& r, const net::RemoteToon& t);
    void refreshLook(Remote& r);
    void despawn(Remote& r);
    void updateWorldPose(Remote& r) const;

    ToonCache* cache_ = nullptr;
    const BoatActor* boat_ = nullptr;
    Remote toons_[net::kMaxRemoteToons];
    int count_ = 0;
};

// Maps a network anim *state* (ToontownGlobals.ToonAnimStates) to a clip. Sets
// *locomotion when the state means "pick walk/run/neutral from movement" (Toon.enterHappy).
ToonAnim animFromState(const char* state, bool* locomotion);

} // namespace tt::world
