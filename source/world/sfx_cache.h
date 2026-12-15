// Bounded cache of named one-shot sounds that never reads the SD card on the main thread.
//
// Battle cues and Cog attack sounds (80 to 170 KB each) were loaded with audio::loadSfx at the
// moment they played: 50 to 67 ms frames in an Old Azahar four-Cog battle with audio on. A cue
// that is not resident now asks the shared AssetLoader for the file and plays when the bytes
// arrive (if that is within kLateMs of the request; the old synchronous load delayed the sound
// by the frame it froze anyway). A missing file is remembered, so it is not asked for again.
#pragma once

#ifdef __3DS__
#include <cstdint>

#include "audio/audio.h"
#include "world/asset_loader.h"

namespace tt::world {

class SfxCache {
public:
    static constexpr int kSlots = 8;
    static constexpr uint32_t kLateMs = 400;  // play a cue that arrives this late, else only keep it
    static constexpr uint32_t kGiveUpMs = 3000; // loader never took the job: drop the request

    SfxCache() = default;
    ~SfxCache() { clear(); }
    SfxCache(const SfxCache&) = delete;
    SfxCache& operator=(const SfxCache&) = delete;

    // name: file stem under sdmc:/3ds/toontown3ds/data/audio/ (no extension).
    void play(const char* name, float volume, uint32_t nowMs);
    // Starts the load of a cue that will play soon (no sound now).
    void prefetch(const char* name, uint32_t nowMs);
    // Main thread, once per frame: request, poll and install loads in flight.
    void pump(uint32_t nowMs);
    void clear();

private:
    enum class State : uint8_t { Empty, Loading, Ready, Missing };
    struct Slot {
        char name[32] = {};
        State state = State::Empty;
        audio::SfxId id = audio::kInvalidSfx;
        audio::VoiceHandle voice = audio::kNoVoice;
        LoadTicket ticket = kNoTicket;
        uint32_t lastUsed = 0;
        uint32_t askedMs = 0;
        float volume = 1.0f;
        bool wantPlay = false;
    };
    Slot slots_[kSlots];
    static void path(const char* name, char* out, int size);
    void release(Slot& s);
    void request(const char* name, float volume, uint32_t nowMs, bool playNow);
};

} // namespace tt::world
#endif
