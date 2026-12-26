// Animated toon: legs, torso and head parts from the ToonCache, composed through the
// per-frame attach tracks baked by tools/pipeline/bake_toon.py.
#pragma once

#include <3ds.h>
#include <citro3d.h>

#include "render/renderer.h"
#include "world/toon_cache.h"
#include "world/toon_playback.h"
#include "world/toon_emote.h"

namespace tt::world {

class SuitActors;

static_assert(kAnimCount == kToonAnimCount, "clip table size");

// Extra clips for one toon's parts, loaded on demand (battle clips for the local toon) instead
// of with every look: <part key>_<name>.tta from the SD set, one per part (legs, torso, head).
struct ToonClipSet {
    static constexpr int kMax = 32; // the battle set has 26 (it was 8, dropping duck / slip)
    ToonAnim clips[kMax] = {};
    int count = 0;
    const ToonLook* look = nullptr;
    // Compatibility booking only; actual battle IO uses the bounded shared streamer.
    void load(const ToonLook& look, const char* const* names, int n);
    void unload();
};

class ToonAvatar {
public:
    // look: this toon's parts; fallback: drawn while `look` is still loading.
    void setLook(const ToonLook* look, const ToonLook* fallback = nullptr) {
        look_ = look;
        fallback_ = fallback;
    }
    const ToonLook* look() const { return look_; }
    // Keep labels on the same body selected for drawing while parts stream.
    const ToonLook* displayLook() const {
        if (look_ && look_->ready()) return look_;
        return fallback_ && fallback_->ready() ? fallback_ : nullptr;
    }
    float nametagHeight() const {
        const ToonLook* body = displayLook();
        return body ? body->nametagHeight : ToonLook{}.nametagHeight;
    }
    // Switches clip (restarting it) only when the clip changes; rate may be negative.
    void play(ToonAnim anim, float rate);
    // Plays clip `index` of `set` (held on its last frame unless `loop`); play() goes back.
    void playClip(const ToonClipSet* set, int index, bool loop);
    void playAction(ToonAnim anim, ClipMode mode, float rate=1, float start=0, float end=-1,
                    bool restart=false, float seek=0);
    void seek(float elapsed) { playback_.elapsed=elapsed>=0?elapsed:0; }
    void hold(ToonAnim anim,float sourceTime) { playAction(anim,ClipMode::Hold,0,sourceTime); }
    bool finished() const;
    bool actionActive() const { return playback_.mode==ClipMode::Once && !finished(); }
    u32 token() const { return playback_.token; }
    void cancel();
    bool playEmote(int id,float elapsed=0);
    bool emoteActive() const { return emote_>=0; }
    bool bodyLocked() const { return bodyEmote(emote_); }
    bool popEmoteFinished() { const bool done=emoteFinished_; emoteFinished_=false; return done; }
    void update(float dt);
    void setHeadOnly(bool on) { headOnly_=on; }
    // Toon.putOnSuit (DistributedToon.setCogIndex, DistributedBossCog.putToonInCogSuit): drawn as
    // the body of Cog `code` (nullptr: the Toon itself) with this Toon's head on its joint_head.
    void setDisguise(const char* code, bool rental=false) { disguise_=code; disguiseRental_=rental; }
    const char* disguise() const { return disguise_; }
    bool disguiseRental() const { return disguiseRental_; }
    static SuitActors* disguiseSuits; // the Cog bodies disguises draw with (main.cpp)
    // The geometry's roll about y, then pitch about x, then z offset, in the toon's frame.
    void setBodyPose(float pitch=0,float z=0,float roll=0) { bodyPitch_=pitch;bodyZ_=z;bodyRoll_=roll; }
    void setHeadPitch(float pitch) { headPitch_=pitch; }
    // ToonHead's eyelids FSM and blink task. Moods only pick the textures the next eyelid
    // change uses (sadEyes/angryEyes/normalEyes); blinkEyes() shows them at once.
    enum class EyeMood : u8 { Normal, Sad, Angry };
    void setEyeMood(EyeMood mood) { eyeMood_=mood; }
    void openEyes() { setLids(Lids::Open); }
    void closeEyes() { setLids(Lids::Closed); }
    void surpriseEyes() { setLids(Lids::Surprised); }
    void blinkEyes(); // closed now, open after 0.1 s, then the regular blink cycle
    void setBlink(bool on); // startBlink / stopBlink (stop leaves the eyes open)
    // `world` places the toon's feet; body scale and clothing come from the look.
    // tintOverride (optional) replaces the look's DNA colours (offline colour picker).
    void draw(render::Renderer& renderer, const C3D_Mtx& world, const render::Tints* tintOverride = nullptr) const;
    ToonAnim anim() const { return anim_; }
    // The torso part's world transform, clip and clip time from the latest draw(): battle
    // props attach to its JNT hand joints (torso_<key>_<clip>.jnt, relative to this frame).
    struct TorsoFrame { C3D_Mtx world; ToonAnim anim; float time; const char* torsoKey; };
    bool torsoFrame(TorsoFrame* out) const { if (!torsoValid_) return false; *out=torso_; return true; }
    float rate() const { return rate_; }

private:
    enum class Lids : u8 { Open, Closed, Surprised };
    void setLids(Lids lids);
    float blinkRandom();
    const ToonLook* look_ = nullptr;
    const ToonLook* fallback_ = nullptr;
    ToonAnim anim_ = kAnimNeutral;
    float rate_ = 1.0f;
    ToonPlayback playback_;
    mutable TorsoFrame torso_{};
    mutable bool torsoValid_ = false;
    int emote_ = -1;
    float emoteAge_ = 0;
    bool emoteFinished_ = false, headOnly_ = false;
    const char* disguise_ = nullptr;
    bool disguiseRental_ = false;
    float disguiseTime_ = 0; // the suit's neutral / walk loop clock
    float bodyPitch_=0,bodyZ_=0,bodyRoll_=0,headPitch_=-45;
    Lids lids_=Lids::Open;
    EyeMood eyeMood_=EyeMood::Normal;
    u8 lidTex_=ToonCache::kEyesOpen; // eyes.ttx texture shown, chosen when the lids changed
    bool blinking_=true;
    float blinkIn_=-1; // seconds to the next blink task step (<0: not scheduled yet)
    u32 blinkSeed_=0;
};

} // namespace tt::world
