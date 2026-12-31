#pragma once
#include <citro3d.h>
namespace tt::world {
enum ToonAnim { kAnimSwim, kAnimSlipForward, kAnimRun, kAnimNeutral, kAnimTugOWar, kAnimSit, kAnimJumpIdle };
constexpr const char* kToonAnimNames[7] = {};
enum class ClipMode { Loop };
class ToonAvatar {
public:
    struct TorsoFrame { const char* torsoKey; ToonAnim anim; float time; C3D_Mtx world; };
    bool torsoFrame(TorsoFrame*) const { return false; }
    struct Look { float nametagHeight; };
    const Look* look() const { return nullptr; }
    void setHeadOnly(bool) {}
    void setHeadPitch(float) {}
    void setBodyPose(float, float) {}
    void playAction(ToonAnim, ClipMode, float = 1) {}
    void hold(ToonAnim, float) {}
};
}
