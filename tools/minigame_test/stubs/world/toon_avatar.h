#pragma once
namespace tt::world {
enum ToonAnim { kAnimSwim, kAnimSlipForward, kAnimRun, kAnimNeutral, kAnimTugOWar };
enum class ClipMode { Loop };
struct ToonAvatar {
    struct Look { float nametagHeight; };
    const Look* look() const { return nullptr; }
    void setHeadOnly(bool) {}
    void setHeadPitch(float) {}
    void setBodyPose(float, float) {}
    void playAction(ToonAnim, ClipMode, float = 1) {}
    void hold(ToonAnim, float) {}
};
}
