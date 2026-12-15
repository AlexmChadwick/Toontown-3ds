#include "world/anim_props.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "render/quality.h"
#include "render/renderer.h"
#include "world/file_ahead.h"
#include "world/place.h"

namespace tt::world {

namespace {

constexpr float kSourceFps = 24.0f; // HQ_periscope-chan / HQ_telescope-chan

// HQPeriscopeAnimatedProp / HQTelescopeAnimatedProp.track, looped: Wait(wait) then
// actorInterval('anim', startFrame=from, endFrame=to); a negative 'from' is the final Wait.
struct Segment {
    float wait;
    int from, to;
};
constexpr Segment kPeriscope[] = {{2.0f, 0, 40},   {0.7f, 40, 90}, {0.7f, 91, 121}, {0.7f, 121, 91},
                                  {0.7f, 90, 40},  {0.7f, 40, 90}, {0.7f, 91, 121}, {0.5f, 121, 148},
                                  {3.0f, -1, -1}};
constexpr Segment kTelescope[] = {{5.0f, 0, 32},   {0.5f, 32, 78}, {0.5f, 79, 112}, {0.5f, 112, 79},
                                  {0.5f, 78, 32},  {0.5f, 32, 78}, {0.5f, 79, 112}, {0.5f, 112, 148},
                                  {4.0f, -1, -1}};

// ActorInterval duration: (|to - from| + 1) frames at the anim's rate.
float segmentSeconds(const Segment& s) {
    return s.wait + (s.from < 0 ? 0.0f : float(std::abs(s.to - s.from) + 1) / kSourceFps);
}

// The source frame the track shows at time t (seconds).
float trackFrame(const Segment* segs, int n, float t) {
    float total = 0.0f;
    for (int i = 0; i < n; ++i) total += segmentSeconds(segs[i]);
    t = std::fmod(t, total);
    float held = 0.0f; // a Wait holds the last frame shown
    for (int i = 0; i < n; ++i) {
        const Segment& s = segs[i];
        if (t < s.wait) return held;
        t -= s.wait;
        if (s.from < 0) return held;
        const float span = float(std::abs(s.to - s.from));
        const float dur = (span + 1.0f) / kSourceFps;
        if (t < dur) {
            const float f = t * kSourceFps < span ? t * kSourceFps : span;
            return s.to >= s.from ? s.from + f : s.from - f;
        }
        t -= dur;
        held = float(s.to);
    }
    return held;
}

} // namespace

void AnimProps::shutdown() {
    for (Kind& k : kinds_) {
        if (k.modelTicket != kNoTicket) AssetLoader::cancel(k.modelTicket);
        if (k.animTicket != kNoTicket) AssetLoader::cancel(k.animTicket);
        k.modelTicket = k.animTicket = kNoTicket;
        k.state = KindState::Queued;
        k.model.unload();
        k.anim.unload();
        k.stem[0] = 0;
    }
    queuedMs_ = 0;
    numKinds_ = count_ = 0;
    zone_ = 0;
    parked_ = false;
    hold_ = false;
    holdSeconds_ = 0.0f;
}

void AnimProps::holdTime(float seconds) {
    if (!hold_ || holdSeconds_ != seconds)
        TT_LOG("animprops: autotest hold %.3fs", double(seconds));
    hold_ = true;
    holdSeconds_ = seconds;
}

void AnimProps::releaseTime() { hold_ = false; }

namespace {
void tapPath(char* out, size_t n, uint32_t fileZone) {
    snprintf(out, n, "sdmc:/3ds/toontown3ds/data/zones/%lu.tap", static_cast<unsigned long>(fileZone));
}
} // namespace

void AnimProps::prefetch(uint32_t zoneId) const {
    zoneId = fileZoneOf(zoneId);
    if (placeKind(zoneId) == PlaceKind::Interior || zoneId == zone_) return;
    char path[96];
    tapPath(path, sizeof(path), zoneId);
    file_ahead::request(path);
}

void AnimProps::setZone(uint32_t zoneId) {
    // A street's props are baked for the whole branch: a tunnel into cell 2226 had looked for
    // 2226.tap and left Loopy Lane without its animated hydrants, mailboxes and trash cans.
    zoneId = fileZoneOf(zoneId);
    // Interiors have no .tap (anim_props.py runs from bake_street.py only). Inside one of the
    // same hood the street's or playground's set is parked, not freed: walking back out read the
    // .tap again and re-queued every kind (28 to 33 ms of the load frame in Old Azahar), and the
    // interior's own probe was a failed SD open (16 ms).
    if (placeKind(zoneId) == PlaceKind::Interior && zone_ && zoneId / 1000 == zone_ / 1000) {
        parked_ = true;
        return;
    }
    parked_ = false;
    if (zoneId == zone_) return;
    shutdown();
    if (placeKind(zoneId) == PlaceKind::Interior) return;
    zone_ = zoneId;
    char path[96];
    tapPath(path, sizeof(path), zoneId);
    AheadFile ahead(path, "r"); // read ahead during the departure movie when there was one
    FILE* f = ahead.get();
    if (!f) return;
    char line[512];
    while (count_ < kMaxInstances && std::fgets(line, sizeof(line), f)) {
        char stem[64];
        int track = 0, used = 0;
        float m[12];
        if (std::sscanf(line, "%63s %d%n", stem, &track, &used) != 2) continue;
        const char* p = line + used;
        bool ok = true;
        for (int i = 0; i < 12 && ok; ++i) {
            char* end = nullptr;
            m[i] = std::strtof(p, &end);
            ok = end != p;
            p = end;
        }
        if (!ok) continue;
        int kind = -1;
        for (int i = 0; i < numKinds_; ++i)
            if (!std::strcmp(kinds_[i].stem, stem)) kind = i;
        if (kind < 0) {
            if (numKinds_ == kMaxKinds) continue;
            Kind& k = kinds_[numKinds_];
            std::snprintf(k.stem, sizeof(k.stem), "%s", stem);
            k.state = KindState::Queued;
            kind = numKinds_++;
        }
        Instance& in = instances_[count_++];
        Mtx_Identity(&in.world);
        for (int r = 0; r < 3; ++r) {
            in.world.r[r].x = m[r * 4 + 0];
            in.world.r[r].y = m[r * 4 + 1];
            in.world.r[r].z = m[r * 4 + 2];
            in.world.r[r].w = m[r * 4 + 3];
        }
        in.x = m[3];
        in.y = m[7];
        float s2 = 1.0f;
        for (int i = 0; i < 3; ++i) {
            const float col2 = m[i] * m[i] + m[4 + i] * m[4 + i] + m[8 + i] * m[8 + i];
            if (col2 > s2) s2 = col2;
        }
        in.scale2 = s2;
        in.centre = FVec4_New(in.x, in.y, m[11], 1.0f);
        in.radius = 0.0f;
        in.kind = uint8_t(kind);
        in.track = uint8_t(track);
    }
    TT_LOG("animprops: zone %lu, %d props of %d kinds", static_cast<unsigned long>(zoneId), count_, numKinds_);
    if (numKinds_) {
        queuedMs_ = osGetTime();
        pump();
    }
}

void AnimProps::pump() {
    int loading = 0;
    for (int i = 0; i < numKinds_; ++i) {
        Kind& k = kinds_[i];
        if (k.state != KindState::Loading) continue;
        const LoadStatus ms = k.modelTicket != kNoTicket ? AssetLoader::poll(k.modelTicket) : LoadStatus::Ready;
        const LoadStatus as = k.animTicket != kNoTicket ? AssetLoader::poll(k.animTicket) : LoadStatus::Ready;
        if (ms == LoadStatus::Pending || as == LoadStatus::Pending) {
            ++loading;
            continue;
        }
        bool ok = ms == LoadStatus::Ready && as == LoadStatus::Ready;
        if (ok && k.modelTicket != kNoTicket) ok = AssetLoader::takeModel(k.modelTicket, k.model);
        if (ok && k.animTicket != kNoTicket) ok = AssetLoader::takeAnim(k.animTicket, k.anim);
        if (!ok) {
            if (k.modelTicket != kNoTicket) AssetLoader::cancel(k.modelTicket);
            if (k.animTicket != kNoTicket) AssetLoader::cancel(k.animTicket);
        }
        k.modelTicket = k.animTicket = kNoTicket;
        if (!ok || k.anim.numVertices() != k.model.numVertices()) {
            TT_LOG("animprops: cannot load %s", k.stem);
            k.model.unload();
            k.anim.unload();
            k.state = KindState::Failed;
            continue;
        }
        // Each prop's bounding sphere over every frame of its clip, in world space.
        const render::Anim& a = k.anim;
        for (int j = 0; j < count_; ++j) {
            Instance& in = instances_[j];
            if (in.kind != i) continue;
            float c[3], r2 = 0.0f;
            for (int d = 0; d < 3; ++d) {
                c[d] = a.posOffset()[d];
                r2 += 32767.0f * a.posScale()[d] * 32767.0f * a.posScale()[d];
            }
            in.centre = Mtx_MultiplyFVec4(&in.world, FVec4_New(c[0], c[1], c[2], 1.0f));
            in.radius = std::sqrt(r2 * in.scale2);
        }
        k.state = KindState::Ready;
    }
    bool queued = false;
    for (int i = 0; i < numKinds_ && loading < kKindsInFlight; ++i) {
        Kind& k = kinds_[i];
        if (k.state != KindState::Queued) continue;
        queued = true;
        char file[128];
        if (k.modelTicket == kNoTicket) {
            snprintf(file, sizeof(file), "sdmc:/3ds/toontown3ds/data/animprops/%s.ttm", k.stem);
            k.modelTicket = AssetLoader::requestModel(file);
        }
        if (k.animTicket == kNoTicket) {
            snprintf(file, sizeof(file), "sdmc:/3ds/toontown3ds/data/animprops/%s.tta", k.stem);
            k.animTicket = AssetLoader::requestAnim(file);
        }
        if (k.modelTicket == kNoTicket || k.animTicket == kNoTicket) break; // slots busy: next frame
        k.state = KindState::Loading;
        ++loading;
    }
    if (queuedMs_ && !loading && !queued) {
        TT_LOG("animprops: %d kinds read on the loader in %u ms", numKinds_, unsigned(osGetTime() - queuedMs_));
        queuedMs_ = 0;
    }
}

void AnimProps::draw(render::Renderer& renderer, float eyeX, float eyeY, uint32_t nowMs) {
    if (!count_ || parked_) return;
    const float maxDist = render::activeQuality().drawDistance;
    // Nearest first, kMaxDrawn at most: a long Dreamland street holds 22 trash cans.
    int order[kMaxDrawn];
    float dist[kMaxDrawn];
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        if (kinds_[instances_[i].kind].state != KindState::Ready) continue;
        const float dx = instances_[i].x - eyeX, dy = instances_[i].y - eyeY;
        const float d2 = dx * dx + dy * dy;
        if (d2 > maxDist * maxDist || !renderer.inView(instances_[i].centre, instances_[i].radius)) continue;
        int at = n < kMaxDrawn ? n++ : kMaxDrawn;
        if (at == kMaxDrawn) {
            if (d2 >= dist[kMaxDrawn - 1]) continue;
            at = kMaxDrawn - 1;
        }
        while (at > 0 && dist[at - 1] > d2) {
            dist[at] = dist[at - 1];
            order[at] = order[at - 1];
            --at;
        }
        dist[at] = d2;
        order[at] = i;
    }
    // holdTime pins the phase. nowMs is the 3DS system tick, which does not stay locked to the
    // autotest step's log clock, so Old and New grabs of one view otherwise sample different frames.
    const float t = hold_ ? holdSeconds_ : float(nowMs % 3600000u) * 0.001f;
    u32 triangles = 0;
    for (int j = 0; j < n; ++j) {
        const Instance& in = instances_[order[j]];
        Kind& k = kinds_[in.kind];
        triangles += k.model.numTriangles();
        if (triangles > kTriangleBudget) break;
        const u32 frames = k.anim.numFrames();
        float pos; // in baked (12 fps) frames
        if (in.track == 1 || in.track == 2) {
            const float src = in.track == 1 ? trackFrame(kPeriscope, int(sizeof(kPeriscope) / sizeof(kPeriscope[0])), t)
                                            : trackFrame(kTelescope, int(sizeof(kTelescope) / sizeof(kTelescope[0])), t);
            pos = src * k.anim.fps() / kSourceFps;
            if (pos > float(frames - 1)) pos = float(frames - 1);
        } else {
            pos = std::fmod(t * k.anim.fps(), float(frames)); // Actor.loop('anim')
        }
        const u32 fa = u32(pos) % frames;
        const u32 fb = in.track ? (fa + 1 < frames ? fa + 1 : fa) : (fa + 1) % frames;
        renderer.drawMorph(k.model, k.anim, fa, fb, pos - std::floor(pos), in.world);
    }
}

} // namespace tt::world
