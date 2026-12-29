// Top-screen nametags and SpeedChat speech balloons (citro2d, drawn after the 3D pass).
//
// Per frame:
//   balloons.begin();
//   for each visible toon: projectToScreen(...) -> balloons.addSpeaker(sx, sy, name, phrase, age, depth);
//   renderer.endWorld(); C2D_Prepare();
//   balloons.draw(renderer.topLeft()); // pass topRight() and both eye rows in stereo
//
// Keep strings alive until draw(), which caches them and parses only changes.
// Speech replaces the nametag while it is shown, as in Toontown.
#pragma once

#include <3ds.h>
#include <citro2d.h>

#include "ui/nametag_layout.h"
#include "ui/projection.h"

namespace tt::ui {

class Balloons {
public:
    static constexpr int kMaxSpeakers = 32;
    static constexpr float kHoldSec = 10.0f; // CFTimeout: balloon visible this long ...
    static constexpr float kFadeSec = 0.6f;  // ... then fades out over this long
    static bool showingSpeech(const char* phrase, float age) {
        return phrase && phrase[0] && age < kHoldSec + kFadeSec;
    }
    static constexpr float kMaxTextW = 160.0f;
    // Approximation of libotp's CCNormal nametag (the C++ nametag code is not in ref/).
    static constexpr u32 kNameColorToon = 0xFFC04020; // ABGR: RGB(0x20,0x40,0xC0)
    // NametagGlobals CCNonPlayer name fg, inactive state (0.6, 0.4, 0.2): NPC Toons are never pickable
    // (DistributedNPCToonBase setPickable(0)), so libotp draws their names inactive
    static constexpr u32 kNameColorNpc = 0xFF336699; // ABGR: RGB(0x99,0x66,0x33)

    bool init();
    void shutdown();

    // Clears the speaker list for this frame.
    void begin();
    bool full() const { return numSpeakers_ >= kMaxSpeakers; }
    // (sx, sy): top-screen pixel just above the head (projectToScreen of head-top + ~0.5
    // units). phrase may be null/empty for "nametag only". ageSec is the time since the
    // phrase was said; past kHoldSec + kFadeSec the nametag is shown instead. depth (eye
    // distance, from projectToScreen) orders drawing far-to-near. Extra speakers beyond
    // kMaxSpeakers are dropped (callers should add nearest first). reversed (chat flag CFReversed)
    // puts the bubble up-and-left of its tail instead of up-and-right, as ChatBalloon mirrors it.
    // A crowd name may yield to closer tags if no nearby row fits. Speech bypasses this rule.
    void addSpeaker(float sx, float sy, const char* name, const char* phrase, float ageSec, float depth = 0.0f,
                    u32 nameColor = kNameColorToon, bool reversed = false, u8 badge = 0,
                    bool crowdName = false);
    void addPopup(float sx, float sy, const char* text, float depth, u32 color);
    // Draws on the top target. Must be inside C3D_FrameBegin/End, after Renderer::endWorld()
    // and C2D_Prepare(). Stereo uses each eye's horizontal world projection.
    void draw(C3D_RenderTarget* top, C3D_RenderTarget* right = nullptr, const C3D_FVec* eyeRows = nullptr);

private:
    static constexpr int kCacheSlots = 40;
    static constexpr int kMaxStr = 160;
    static constexpr int kGlyphCapacity = 3072;

    struct Entry {
        char str[kMaxStr]; // source string (unwrapped)
        u8 wrapped;        // 1 = word-wrapped to kMaxTextW (phrases), 0 = single line (names)
        u8 used;
        C2D_Text text;
        float w, h; // at the draw scale
    };
    struct Speaker {
        float sx, sy, age;
        LabelDepth depth;
        const char* text;
        u32 nameColor;
        int entry = -1; // Previous slot is only a hint until resolve checks the current text.
        bool speech;
        bool reversed;
        u8 badge;
        bool crowdName;
    };
    struct Layout {
        u8 order[kMaxSpeakers];
        NameRect tags[kMaxSpeakers];
        int tagCount;
    };

    int resolve(const char* s, bool wrap, int hint); // -1 if the cache must be flushed first
    void flush();
    void wrapInto(const char* src, char* dst, int cap) const;

    void drawEye(C3D_RenderTarget* top, const Layout& layout, const C3D_FVec* eyeRow, bool right);
    void drawBadge(u8 platform, float x, float y) const;

    C3D_Tex plateTex_{};
    bool plateReady_ = false;
    C3D_Tex badgeTex_{}; // platform badges (ui/platform_badges_atlas.h), 128x16 RGBA4
    bool badgeReady_ = false;
    C2D_TextBuf buf_ = nullptr;
    Entry* cache_ = nullptr; // kCacheSlots, heap (keeps the object small)
    Speaker speakers_[kMaxSpeakers];
    int numSpeakers_ = 0;
    float fontScale_ = 1.0f; // citro2d's 30 / cellHeight for the active UI font
};

} // namespace tt::ui
