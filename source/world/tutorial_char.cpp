#include "world/tutorial_char.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "render/renderer.h"

namespace tt::world {

namespace {

constexpr float kDegToRad = 3.14159265f / 180.0f;

} // namespace

bool TutorialChar::ensure(bool female) {
    if (model_.loaded() && female == female_) return true;
    if (tried_ && female == female_) {
        preview_.cancel();
        return model_.loaded();
    }
    unload();
    tried_ = true;
    female_ = female;
    char path[96];
    TutorialPreview::pathFor(path, female, -1);
    const bool prepared = preview_.takeModel(female, model_);
    if (!prepared && !model_.load(path)) {
        TT_LOG("tutorial: no %s", path);
        return false;
    }
    int ready = 0;
    for (int i = 0; i < kClips; ++i) {
        if (preview_.takeClip(i, clips_[i])) {
            ++ready;
            continue;
        }
        preview_.cancel(); // discard outstanding tickets before falling back
        TutorialPreview::pathFor(path, female, i);
        if (!clips_[i].load(path)) TT_LOG("tutorial: no %s", path);
    }
    if (prepared) TT_LOG("tutorial: prepared character and %d clips", ready);
    TT_LOG("tutorial: %s loaded for the intro", name());
    return true;
}

void TutorialChar::unload() {
    model_.unload();
    for (render::Anim& c : clips_) c.unload();
    tried_ = false;
}

void TutorialChar::draw(render::Renderer& renderer, const TutorialFlow& flow) {
    if (!model_.loaded() || !flow.charShown()) return;
    const quest::ScriptXform& x = flow.xform(quest::ScriptVar::ClassicChar);
    C3D_Mtx m;
    Mtx_Identity(&m);
    Mtx_Translate(&m, x.pos[0], x.pos[1], x.pos[2], true);
    Mtx_RotateZ(&m, x.hpr[0] * kDegToRad, true);
    const TutorialFlow::ActorAnim& a = flow.charAnim();
    const render::Anim* clip = &clips_[0];
    for (int i = 0; i < kClips; ++i)
        if (!strcmp(a.name, TutorialPreview::kNames[i]) && clips_[i].loaded()) clip = &clips_[i];
    if (!clip->loaded() || clip->numVertices() != model_.numVertices()) {
        renderer.drawModel(model_, m);
        return;
    }
    // Actor.loop / play(rate): a negative rate plays backwards; a played clip holds its last frame.
    const float dur = clip->duration();
    float t = (flow.time() - a.start) * fabsf(a.rate);
    if (!a.loop && t > dur - 0.001f) t = dur - 0.001f;
    if (a.rate < 0.0f) t = (a.loop ? -t : dur - 0.001f - t);
    u32 fa, fb;
    float blend;
    render::sampleClip(*clip, t, &fa, &fb, &blend);
    if (!a.loop && fb < fa) fb = fa; // no wrap back to frame 0 at the end of a one-shot clip
    renderer.drawMorph(model_, *clip, fa, fb, blend, m);
}

} // namespace tt::world
