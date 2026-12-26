// Drive the real mixer and stream worker with a deterministic clock and DSP.
#include <3ds.h>
#include "audio/audio.h"
#include "audio/sfx_stage.h"
#include <unistd.h>

namespace tt::mem {
void linearLock() { assert(!locked); locked = true; }
void linearUnlock() { assert(locked); locked = false; }
}
namespace tt::crash {
void installForThisThread() {}
}

using namespace tt::audio;

namespace {
constexpr char kMusic[] = "romfs/baked/audio/ttc_nbrhood.tsnd";
constexpr char kEffect[] = "romfs/baked/audio/gui_click.tsnd";

void badFiles() {
    SfxStage stage;
    assert(!stage.readChunk(1) && !readSfxPrefix(nullptr, stage.prefix));
    char path[] = "/tmp/tt-audio-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    SfxPrefix prefix{};
    auto& h = prefix.header;
    memcpy(h.magic, kTsndMagic, 4);
    h.version = kTsndVersion;
    h.encoding = kEncPcm16;
    h.channels = 1;
    h.sampleRate = 16000;
    h.loopEnd = h.numSamples = h.blockSamples = 4;
    h.numBlocks = 1;
    h.dataOffset = 128;
    auto reject = [&](u32 bytes, bool truncated = false) {
        h.blockBytes = bytes;
        h.dataSize = h.blockStride = kBlockHeaderBytes + bytes;
        FILE* f = fopen(path, "wb");
        assert(f && fwrite(&prefix, sizeof(prefix), 1, f) == 1);
        if (!truncated) assert(fwrite("12345678", 8, 1, f) == 1);
        fclose(f);
        assert(loadSfx(path) == kInvalidSfx && !playMusic(path));
        assert(linearBytesUsed() == kMusicRingBytes);
    };
    reject(8, true);
    reject(4);
    h.loopEnd = h.numSamples = 5;
    reject(8); // declared samples run past the single block
    h.blockSamples = 0x80000004u;
    reject(8); // PCM byte count must not wrap
    h.blockSamples = 5;
    reject(UINT32_MAX - 31); // stride wraps to zero
    reject(2 * 1024 * 1024);
    unlink(path);
}

VoiceHandle effects() {
    prepareSfx(kEffect);
    update();
    update();
    assert(linearBytesUsed() > kMusicRingBytes);
    assert(loadSfx(nullptr) == kInvalidSfx);
    stopZoneLoops();
    assert(linearBytesUsed() == kMusicRingBytes);
    failAlloc = true;
    assert(loadSfx(kEffect) == kInvalidSfx);
    failAlloc = false;
    const SfxId id = loadSfx(kEffect);
    assert(id != kInvalidSfx);
    const auto loop = playSfx(id, 1, 0, true);
    const auto first = playSfx(id);
    assert(loop && first);
    for (int i = 2; i < kNumSfxVoices; ++i) assert(playSfx(id));
    assert(!freeVoices());
    const auto replacement = playSfx(id, 1, 1);
    assert(!voicePlaying(first) && voicePlaying(loop));
    stopVoice(first);
    setVoiceVolume(first, 0);
    assert(voicePlaying(replacement) && channel(3).right == 1 && channel(3).left == 0);
    setVoiceVolume(replacement, 0.25f, -1);
    assert(channel(3).left == 0.25f && channel(3).right == 0);
    stopZoneLoops();
    assert(!voicePlaying(loop) && voicePlaying(replacement) && freeVoices() == 1);
    freeSfx(id);
    freeSfx(id);
    assert(freeVoices() == kNumSfxVoices && linearBytesUsed() == kMusicRingBytes);
    assert(!playSfx(id));
    return loop;
}

void fades() {
    setMusicVolume(1);
    assert(playMusic(kMusic, true, 200));
    assert(channel(0).count && channel(1).count && !channel(0).left);
    clockMs += 100;
    update();
    assert(channel(0).left == 0.5f && channel(1).right == 0.5f);
    stopMusic(100);
    assert(playMusic(kMusic));
    clockMs += 50;
    update();
    assert(channel(0).left == 0.25f);
    stopMusic(100);
    assert(playMusic(kEffect, false, 100)); // newest destination wins
    assert(!playMusic("missing-audio.tsnd"));
    clockMs += 50;
    update();
    assert(musicPlaying() && !channel(1).count && channel(0).left == 0);
    clockMs += 100;
    update();
    assert(channel(0).left == 1 && channel(0).right == 1);
    assert(!playMusic(nullptr) && musicPlaying());
    stopMusic(200);
    assert(playMusic(kMusic));
    stopMusic();
    clockMs += 500;
    update();
    assert(!musicPlaying() && !channel(0).count && !channel(1).count);
}
}

int main(int argc, char**) {
    mapped = false;
    assert(!init());
    mapped = true;
    firmware = false;
    assert(!init());
    firmware = true;
    failAlloc = true;
    assert(!init() && !dsp && !available());
    update();
    shutdown();
    failAlloc = false;
    failThread = true;
    assert(init() && !playMusic(kMusic));
    const auto old = effects();
    shutdown();
    failThread = false;
    assert(init() && init());
    badFiles();
    const auto current = playSfx(loadSfx(kEffect));
    assert(current && current != old && !voicePlaying(old));
    fades();
    assert(playMusic(kMusic));
    stopMusic(100);
    assert(playMusic(kEffect));
    timeoutJoin = argc > 1;
    shutdown();
    shutdown();
    assert(!available());
    if (timeoutJoin) {
        assert(dsp && !init() && linearBytesUsed() == kMusicRingBytes);
        _exit(0); // simulate process teardown with an unjoined worker
    }
    assert(!dsp && !linearBytesUsed());
    puts("audio lifecycle passed");
}
