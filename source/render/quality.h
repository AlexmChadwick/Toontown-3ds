// Runtime render profile. Old 3DS is the baseline; New 3DS (APT_CheckNew3DS) keeps
// the high LOD farther and draws farther. Distances are toon units. The playground
// baker's --distance 760 plus a 78-unit margin (camera orbit plus the coarsest
// far-mesh snap) covers the New 3DS draw distance.
// Old 3DS loads a shorter radius of that same set.
#pragma once

namespace tt::render {

// ToonBase: camLens.setFov(DefaultCameraFov = 52) across a 4:3 window, so 40.2 degrees
// vertically (Renderer::kFovYDeg; here so host-built streaming code can use it).
constexpr float kTopFovYDeg = 40.2f;

// Main thread. Only whole windows of sustained play count toward lower detail.
// A sustained miss is expensive at one vblank per frame. Latch the lighter
// tier until the next place or explicit frame-rate change to avoid LOD churn.
struct DetailPressure {
    unsigned lateWindows = 0;
    unsigned zone = 0;
    bool steadyFrame = false;
    bool eligible = false;

    // Call on every loop, including the front end (place 0). A visit
    // change clears the latch. Other interruptions only break a streak.
    bool trackFrame(unsigned place, bool playing) {
        const bool changed = place != zone;
        zone = place;
        steadyFrame = place && !changed && playing;
        if (!steadyFrame) {
            eligible = false;
            if (changed || lateWindows < 2) lateWindows = 0;
        }
        return changed;
    }

    // FrameBegin records the next interval after this sample. A wake or
    // loading frame at the boundary can therefore affect both windows.
    bool endWindow() {
        const bool complete = eligible;
        eligible = steadyFrame;
        return complete;
    }

    bool observe(unsigned starts, unsigned missed) {
        if (lateWindows >= 2) return false;
        if (starts < 8 || missed < 3) lateWindows = 0;
        else ++lateWindows;
        return lateWindows == 2;
    }
};

struct Quality {
    float farPlane;
    float drawDistance;
    float lodNear; // upgrade a chunk to the high mesh inside this distance
    float lodKeep; // hysteresis: a chunk already high stays high out to here
    // Chunks this close are the ones the nearer-first sort upgrades before anything
    // farther. They still share the 130-draw cap of what the frame submits. A separate
    // 150-draw envelope for this band counted chunks behind the camera and overran DD.
    float lodMust;
    float fogStart;
    float fogEnd;
    bool new3ds;
    bool fast = false; // Old 3DS at 60 only
    bool constrained = false; // sustained missed vblanks in this place
    constexpr unsigned detailTris() const { return constrained ? 6000 : 8500; }
    constexpr unsigned detailDraws() const { return constrained ? 56 : 80; }

    // One resident mesh and matching morph tracks per Cog body, including defeat models.
    constexpr const char* cogLod() const { return new3ds ? "full" : "low"; }
};

// The far plane sits past the fog so the sky is the fog colour, not a clip edge.
// High LOD stays near the camera; past lodNear the chunk is the coarse far mesh.
// Fog is already falling there, which hides the swap. New 3DS keeps the sharp
// range and the cutoff farther. A chunk whose mesh carries MickeyFont sign letters
// (`palette_2tmlc`) upgrades out to twice lodNear, ahead of a generic chunk, so
// Donald's Dock's far building does not stay on the 14-triangle far letters.
// When a camera is set, Zone spends the 15k-triangle and 130-draw caps
// (Zone::kDrawBudget) on near upgrades, and the submitted set also stays within
// 150 draws. A resident near mesh inside lodMust may stay up to that 150.
// lodKeep does not bypass the cap. Chunks outside the cone keep their near mesh
// until the retain budget evicts it, and that mesh is not replaced by the far
// blob. Their far textures do not count against a sign's upgrade. Inside the
// cone every chunk that fits draws at least its far mesh. A mesh that is in
// view is not evicted or swapped out until its replacement is published.
// The loading card waits for close coverage and the largest distant chunks.
// The cell and close street chunks read near directly. Other playground grid
// chunks fill with far meshes first. Up to two on-screen signs, ranked by
// letter-texel density, may demote the generic near mesh blocking them. The
// submitted set counts the mesh on screen (150 draws and 15k triangles), so a
// published far stays up while its near mesh is still loading. With no camera
// the whole cell stays inside 15k triangles and 150 draws.
constexpr Quality qualityFor(bool new3ds, bool highRate = false, bool constrained = false) {
    if (new3ds) return {900.0f, 740.0f, 260.0f, 290.0f, 64.0f, 180.0f, 680.0f, true};
    // Keep a stable horizon under load. Only the optional detail ring changes.
    if (highRate) return {520.0f, 320.0f, constrained ? 28.0f : 52.0f,
                          constrained ? 44.0f : 68.0f, constrained ? 16.0f : 24.0f, 96.0f, 280.0f, false, true, constrained};
    return {520.0f, 440.0f, 160.0f, 185.0f, 48.0f, 110.0f, 400.0f, false};
}

inline Quality& activeQuality() {
    static Quality q = qualityFor(false);
    return q;
}

// The device profile without a place override (warm rings, budgets that must not grow).
inline Quality& baseQuality() {
    static Quality q = qualityFor(false);
    return q;
}

inline void setActiveQuality(bool new3ds, bool highRate = false, bool constrained = false) {
    activeQuality() = baseQuality() = qualityFor(new3ds, highRate, constrained);
}

// Cog HQ hoods set the camera far for the whole hood (CogHQ / CashbotHQ / LawbotHQ /
// BossbotHQ.enter: 900, 2000, 3000, 3000) and have no fog, so the far end of a courtyard
// (Cashbot's vault facade is 985 units from the drop point) is on screen in the PC game.
// Acorn Acres and Goofy Speedway use SpeedwayCameraFar 8000 (their mountain cards).
// Past lodNear those chunks are their far mesh; the frame caps still apply nearest first.
// `far` 0 restores the profile. Fog start past the far plane means no fog.
inline void setPlaceFar(float far) {
    Quality q = baseQuality();
    if (far > q.drawDistance) {
        q.drawDistance = far;
        q.farPlane = far + 80.0f;
        q.fogStart = q.fogEnd = 2.0f * q.farPlane;
    }
    Quality& a = activeQuality();
    if (a.drawDistance != q.drawDistance || a.farPlane != q.farPlane) a = q;
}

inline bool fogDisabled(const Quality& q) { return q.fogStart >= q.farPlane; }

} // namespace tt::render
