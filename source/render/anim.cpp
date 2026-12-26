#include "render/anim.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "core/log.h"
#include "core/memory.h"
#include "world/toon_playback.h"

namespace tt::render {

struct AnimHeader {
    char magic[4];
    u16 version;
    u16 flags;
    u32 numVertices;
    u16 numFrames;
    u16 reserved0;
    float fps;
    float posScale[3];
    float posOffset[3];
    u32 framesOffset;
    u32 frameStride;
    u32 attachOffset;
    u32 reserved[2];
};
static_assert(sizeof(AnimHeader) == 64, "must match tta.py header");

namespace {
constexpr u16 kVersion = 1;

bool validWindow(const AnimHeader& h, size_t size, u32 vertices) {
    if (memcmp(h.magic,"TTA1",4) || h.version!=kVersion || (h.flags&~1u) || h.reserved0 ||
        h.numVertices!=vertices || !vertices || vertices>512 || !h.numFrames || h.numFrames>4096 ||
        !std::isfinite(h.fps) || h.fps<=0 || h.fps>240 || h.frameStride!=vertices*8 ||
        h.framesOffset<sizeof(h)) return false;
    const uint64_t end=uint64_t(h.framesOffset)+uint64_t(h.numFrames)*h.frameStride;
    if (end>size || end>UINT32_MAX) return false;
    if (h.flags&1) {
        const uint64_t last=uint64_t(h.attachOffset)+uint64_t(h.numFrames)*48;
        if (h.attachOffset<end || last>size || last>UINT32_MAX) return false;
    }
    for (int i=0;i<3;i++)
        if (!std::isfinite(h.posScale[i]) || h.posScale[i]<=0 || !std::isfinite(h.posOffset[i])) return false;
    return true;
}

bool readAt(FILE* f, u32 offset, void* dst, u32 size) {
    return fseek(f, offset, SEEK_SET) == 0 && fread(dst, 1, size, f) == size;
}

} // namespace

Anim::~Anim() { unload(); }

void Anim::unload() {
    if (frames_) {
        mem::LinearGuard g;
        linearFree(frames_);
    }
    free(attach_);
    frames_ = nullptr;
    attach_ = nullptr;
    numVertices_ = numFrames_ = frameStride_ = capacity_ = sourceFrames_ = 0;
    attachEnabled_ = false;
}

void Anim::swap(Anim& o) {
    std::swap(numVertices_, o.numVertices_);
    std::swap(numFrames_, o.numFrames_);
    std::swap(frameStride_, o.frameStride_);
    std::swap(fps_, o.fps_);
    for (int i = 0; i < 3; i++) {
        std::swap(posScale_[i], o.posScale_[i]);
        std::swap(posOffset_[i], o.posOffset_[i]);
    }
    std::swap(capacity_, o.capacity_);
    std::swap(sourceFrames_, o.sourceFrames_);
    std::swap(sourcePeriod_, o.sourcePeriod_);
    std::swap(sourceA_, o.sourceA_);
    std::swap(sourceB_, o.sourceB_);
    std::swap(attachEnabled_, o.attachEnabled_);
    std::swap(frames_, o.frames_);
    std::swap(attach_, o.attach_);
}

bool Anim::load(const char* path) {
    unload();
    FILE* f = fopen(path, "rb");
    if (!f) {
        TT_LOG("anim: cannot open %s", path);
        return false;
    }
    AnimHeader h;
    bool ok = readAt(f, 0, &h, sizeof(h)) && memcmp(h.magic, "TTA1", 4) == 0 && h.version == kVersion &&
              h.numFrames > 0 && std::isfinite(h.fps) && h.fps > 0.0f && h.numVertices > 0 &&
              uint64_t(h.numVertices) * 8 == h.frameStride && h.frameStride <= UINT32_MAX / h.numFrames;
    if (ok) {
        attachEnabled_ = (h.flags & 1) != 0;
        numVertices_ = h.numVertices;
        numFrames_ = h.numFrames;
        frameStride_ = h.frameStride;
        fps_ = h.fps;
        memcpy(posScale_, h.posScale, sizeof(posScale_));
        memcpy(posOffset_, h.posOffset, sizeof(posOffset_));
        const u32 bytes = numFrames_ * frameStride_;
        {
            mem::LinearGuard g;
            frames_ = linearAlloc(bytes);
        }
        ok = frames_ && readAt(f, h.framesOffset, frames_, bytes);
        if (ok) GSPGPU_FlushDataCache(frames_, bytes);
        if (ok && (h.flags & 1)) {
            attach_ = static_cast<float*>(malloc(numFrames_ * 12 * sizeof(float)));
            ok = attach_ && readAt(f, h.attachOffset, attach_, numFrames_ * 12 * sizeof(float));
        }
    }
    fclose(f);
    if (!ok) {
        TT_LOG("anim: failed to load %s", path);
        unload();
    }
    return ok;
}

bool Anim::reserveWindow(u32 maxVertices) {
    unload();
    if (!maxVertices || maxVertices>512) return false;
    { mem::LinearGuard guard; frames_ = linearAlloc(maxVertices*16); }
    attach_ = static_cast<float*>(malloc(96));
    if (!frames_ || !attach_) { unload(); return false; }
    capacity_ = maxVertices;
    return true;
}

bool AnimSource::bind(const void* data, size_t bytes, u32 vertices) {
    clear();
    AnimHeader h;
    if (!data || bytes<sizeof(h)) return false;
    memcpy(&h,data,sizeof(h));
    if (!validWindow(h,bytes,vertices)) return false;
    const auto* raw=static_cast<const u8*>(data);
    if (h.flags&1) {
        // Storage need not be float-aligned. Check the entire track once.
        for (u32 i=0;i<h.numFrames;i++) {
            float m[12];
            memcpy(m,raw+h.attachOffset+i*sizeof(m),sizeof(m));
            for (float value:m) if (!std::isfinite(value)) return false;
        }
    }
    data_=raw;
    return true;
}

void Anim::WindowQuery::resolve(float fps, u32 frames, float period) {
    // All validated clips have at least one frame. Before the first
    // resolve, frames_ == 0 and the remaining fields are unused.
    if (frames_ && frames_==frames && fps_==fps && period_==period) return;
    const auto sample=world::clipSample(time_,fps,frames,loop_,period);
    frames_=frames; fps_=fps; period_=period;
    a=sample.a; b=sample.b; blend=sample.blend;
}

bool Anim::readWindow(FILE* file, float time, bool loop, u32 vertices, float period) {
    clearWindow();
    AnimHeader h;
    if (!file || !capacity_ || vertices>capacity_ || !readAt(file,0,&h,sizeof(h)) ||
        fseek(file,0,SEEK_END)!=0) return false;
    const long size=ftell(file);
    if (size<0 || !validWindow(h,static_cast<size_t>(size),vertices)) return false;
    WindowQuery query(time,loop);
    return fillWindow<false>(h,query,period,[file](u32 offset,void* dst,u32 n) {
        return readAt(file,offset,dst,n);
    });
}

bool Anim::readMemory(const AnimSource& source, WindowQuery& query, float period) {
    clearWindow();
    if (!source.ready()) return false;
    AnimHeader h;
    memcpy(&h,source.data_,sizeof(h));
    if (h.numVertices>capacity_) return false;
    return fillWindow<true>(h,query,period,[&source](u32 offset,void* dst,u32 n) {
        memcpy(dst,source.data_+offset,n);
        return true;
    });
}

template<bool Validated, class Read>
bool Anim::fillWindow(const AnimHeader& h, WindowQuery& sample, float period, Read read) {
    sample.resolve(h.fps,h.numFrames,period);
    // Adjacent keys are contiguous on SD. Only a loop boundary needs a second seek.
    auto readPair = [&](u32 offset, u32 stride, void* dst) {
        const u32 first = offset + sample.a * stride;
        if (sample.b == sample.a + 1) return read(first, dst, 2 * stride);
        if (!read(first, dst, stride)) return false;
        auto* second = static_cast<u8*>(dst) + stride;
        if (sample.a != sample.b) return read(offset + sample.b * stride, second, stride);
        memcpy(second, dst, stride);
        return true;
    };
    if (!readPair(h.framesOffset, h.frameStride, frames_)) return false;
    if (h.flags&1) {
        if (!readPair(h.attachOffset, 48, attach_)) return false;
        if constexpr (!Validated) {
            for (int i=0;i<24;i++) if (!std::isfinite(attach_[i])) return false;
        }
    }
    numVertices_=h.numVertices; numFrames_=2; frameStride_=h.frameStride; fps_=h.fps;
    sourcePeriod_=period;
    sourceFrames_=h.numFrames; sourceA_=sample.a; sourceB_=sample.b;
    attachEnabled_=(h.flags&1)!=0;
    memcpy(posScale_,h.posScale,sizeof(posScale_)); memcpy(posOffset_,h.posOffset,sizeof(posOffset_));
    GSPGPU_FlushDataCache(frames_,2*frameStride_);
    return true;
}

bool Anim::windowMatches(WindowQuery& sample, float* blend) const {
    if (!loaded() || !sourceFrames_) return false;
    sample.resolve(fps_,sourceFrames_,sourcePeriod_);
    if (sample.a!=sourceA_ || sample.b!=sourceB_) return false;
    if (blend) *blend=sample.blend;
    return true;
}

bool Anim::windowBlend(WindowQuery& sample, float* blend) const {
    if (!loaded() || !sourceFrames_ || !blend) return false;
    sample.resolve(fps_,sourceFrames_,sourcePeriod_);
    if (sample.a==sourceA_ && sample.b==sourceB_) *blend=sample.blend;
    else if (sample.a==sourceB_ && sample.b==sourceA_) *blend=1.0f-sample.blend;
    else if (sample.a==sourceB_) *blend=1.0f;
    else if (sample.b==sourceA_) *blend=0.0f;
    else return false;
    return true;
}

void Anim::attach(u32 a, u32 b, float t, C3D_Mtx* out) const {
    if (!attachEnabled_ || a >= numFrames_ || b >= numFrames_) {
        Mtx_Identity(out);
        return;
    }
    t = clampBlend(t);
    const float* ma = attach_ + a * 12;
    const float* mb = attach_ + b * 12;
    // Component-wise lerp: fine for the small per-frame deltas of 12 fps clips.
    for (int row = 0; row < 3; row++) {
        const float* ra = ma + row * 4;
        const float* rb = mb + row * 4;
        out->r[row].x = ra[0] + (rb[0] - ra[0]) * t;
        out->r[row].y = ra[1] + (rb[1] - ra[1]) * t;
        out->r[row].z = ra[2] + (rb[2] - ra[2]) * t;
        out->r[row].w = ra[3] + (rb[3] - ra[3]) * t;
    }
    out->r[3] = FVec4_New(0.0f, 0.0f, 0.0f, 1.0f);
}

void sampleClip(const Anim& anim, float t, u32* a, u32* b, float* blend, bool loop) {
    const u32 n = anim.numFrames();
    if (n <= 1) {
        *a = *b = 0;
        *blend = 0;
        return;
    }
    if (!loop) {
        const auto sample = world::clipSample(t, anim.fps(), n, false);
        *a = sample.a;
        *b = sample.b;
        *blend = sample.blend;
        return;
    }
    float f = t * anim.fps();
    if (!(f >= 0.0f && f < n)) {
        f = std::isfinite(f) ? fmodf(f, static_cast<float>(n)) : 0.0f;
        if (f < 0.0f) f += n; // negative play rates (walking backwards)
    }
    // Adding n to a tiny negative remainder can round to n. Wrap the
    // frame index only, keeping the original integer part for the blend.
    const u32 i = static_cast<u32>(f);
    const u32 first = i < n ? i : 0;
    *a = first;
    *b = first + 1 < n ? first + 1 : 0;
    *blend = f - static_cast<float>(i);
}

} // namespace tt::render
