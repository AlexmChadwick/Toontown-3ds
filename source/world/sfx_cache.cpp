#include "world/sfx_cache.h"

#ifdef __3DS__
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.h"

namespace tt::world {

void SfxCache::path(const char* name, char* out, int size) {
    snprintf(out, size_t(size), "sdmc:/3ds/toontown3ds/data/audio/%.31s.tsnd", name);
}

void SfxCache::release(Slot& s) {
    if (s.ticket != kNoTicket) AssetLoader::cancel(s.ticket);
    if (s.id != audio::kInvalidSfx) audio::freeSfx(s.id);
    s = Slot{};
}

void SfxCache::clear() {
    for (Slot& s : slots_) release(s);
}

void SfxCache::play(const char* name, float volume, uint32_t nowMs) { request(name, volume, nowMs, true); }

void SfxCache::prefetch(const char* name, uint32_t nowMs) { request(name, 1.0f, nowMs, false); }

void SfxCache::request(const char* name, float volume, uint32_t nowMs, bool playNow) {
    if (!name || !name[0] || !audio::available()) return;
    int best = -1;
    for (int i = 0; i < kSlots; ++i) {
        Slot& s = slots_[i];
        if (s.state != State::Empty && !strcmp(s.name, name)) {
            s.lastUsed = nowMs;
            if (!playNow) return;
            if (s.state == State::Ready) {
                s.voice = audio::playSfx(s.id, volume);
            } else if (s.state == State::Loading) {
                s.wantPlay = true; // the latest request sets the time and level
                s.askedMs = nowMs;
                s.volume = volume;
            }
            return;
        }
        // Victim: an empty slot, else one not playing, else the least recently used. A load in
        // flight is kept (its cue is about to play).
        if (s.state == State::Loading) continue;
        if (best < 0) {
            best = i;
            continue;
        }
        const Slot& b = slots_[best];
        if (b.state == State::Empty) continue;
        if (s.state == State::Empty || (!audio::voicePlaying(s.voice) && audio::voicePlaying(b.voice)) ||
            s.lastUsed < b.lastUsed)
            best = i;
    }
    if (best < 0) return; // every slot loading: drop this cue
    Slot& s = slots_[best];
    release(s);
    snprintf(s.name, sizeof(s.name), "%s", name);
    s.state = State::Loading;
    s.askedMs = nowMs;
    s.lastUsed = nowMs;
    s.volume = volume;
    s.wantPlay = playNow;
    char p[96];
    path(name, p, sizeof(p));
    s.ticket = AssetLoader::requestBytes(p); // loader full: pump asks again
}

void SfxCache::pump(uint32_t nowMs) {
    for (Slot& s : slots_) {
        if (s.state != State::Loading) continue;
        char p[96];
        path(s.name, p, sizeof(p));
        if (s.ticket == kNoTicket) {
            s.ticket = AssetLoader::requestBytes(p);
            if (s.ticket == kNoTicket) {
                if (nowMs - s.askedMs > kGiveUpMs) release(s);
                continue;
            }
        }
        const LoadStatus st = AssetLoader::poll(s.ticket);
        if (st == LoadStatus::Pending) continue;
        uint8_t* data = nullptr;
        u32 size = 0;
        const bool got = st == LoadStatus::Ready && AssetLoader::takeBytes(s.ticket, data, size);
        AssetLoader::cancel(s.ticket); // frees the ticket (no-op once taken)
        s.ticket = kNoTicket;
        s.id = got && data ? audio::loadSfxMemory(data, size, p) : audio::kInvalidSfx;
        free(data);
        if (s.id == audio::kInvalidSfx) {
            s.state = State::Missing; // absent or bad: not asked for again
            TT_LOG("sfx cache: %s unavailable", s.name);
            continue;
        }
        s.state = State::Ready;
        const uint32_t late = nowMs - s.askedMs;
        const bool playNow = s.wantPlay && late <= kLateMs;
        if (playNow) s.voice = audio::playSfx(s.id, s.volume);
        TT_LOG("sfx cache: %s loaded in %lu ms (%s)", s.name, static_cast<unsigned long>(late),
               playNow ? "played" : s.wantPlay ? "too late, kept" : "kept");
        s.wantPlay = false;
    }
}

} // namespace tt::world
#endif
