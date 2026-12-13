// User settings read from sdmc:/3ds/toontown3ds/server.txt (key=value lines, '#' comments):
//
//   host=192.168.1.20   # Open Toontown server (astrond client agent)
//   port=7198
//   token=my-toon       # dev servers create an account per token
//   online=1            # 0 = offline (no network at all)
//
// With no server.txt the build's baked-in server is used (TT_DEFAULT_HOST / _PORT / _TOKEN,
// set by the release build), so a fresh install needs nothing on the SD card.
//   platform=mac        # debug: platform-badge platform we report (default n3ds)
//
// sdmc:/3ds/toontown3ds/platform.txt (one word: a name or enum number) overrides platform=.
#pragma once

#ifndef TT_DEFAULT_HOST
#define TT_DEFAULT_HOST "2.25.74.62"
#endif
#ifndef TT_DEFAULT_PORT
#define TT_DEFAULT_PORT 7198
#endif
#ifndef TT_DEFAULT_TOKEN
#define TT_DEFAULT_TOKEN "alex-3ds"
#endif

namespace tt::config {

// Separate from network settings. Missing or incomplete writes select 30.
inline constexpr char kFrameRateFile[] = "sdmc:/3ds/toontown3ds/fps.txt";
bool highFrameRate(const char* path = kFrameRateFile);
bool saveFrameRate(bool high, const char* path = kFrameRateFile);

struct Settings {
    char host[64] = TT_DEFAULT_HOST;
    int port = TT_DEFAULT_PORT;
    char token[64] = TT_DEFAULT_TOKEN;
    bool online = true;
    bool groups = false; // groups=1 only on servers with TTGroupsManager
    bool badges = false; // badges=1 only on servers with TTPlatformManager
    char platform[16] = ""; // empty = N3DS (net/platform_badge.h names)
};

// Missing file or unknown keys are fine; defaults stay.
Settings load(const char* path = "sdmc:/3ds/toontown3ds/server.txt");

} // namespace tt::config
