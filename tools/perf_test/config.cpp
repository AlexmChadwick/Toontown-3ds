// Pass an unused file in a private temporary directory.
#include "core/config.h"
#include "core/log.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace tt::log {
void write(const char* fmt, ...) {
    char message[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);
    assert(!strstr(message, "fixture-sentinel"));
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    auto settings = tt::config::load(argv[1]);
    assert(!settings.badges && !settings.groups);
    FILE* f = fopen(argv[1], "wx");
    assert(f);
    fputs("host=127.0.0.1\n" "token=fixture-sentinel\n" "badges=1\ngroups=1\n", f);
    assert(fclose(f) == 0);
    settings = tt::config::load(argv[1]);
    assert(settings.badges && settings.groups);
    assert(!strcmp(settings.token, "fixture-sentinel"));
    char path[1024];
    assert(snprintf(path, sizeof(path), "%s.fps", argv[1]) < int(sizeof(path)));
    assert(!tt::config::highFrameRate(path));
    for (bool high : {true, false, true}) {
        assert(tt::config::saveFrameRate(high, path));
        assert(tt::config::highFrameRate(path) == high);
        assert(tt::config::load(argv[1]).groups);
    }
    for (const char* invalid : {"", "6", "60x", "600", "60\n4", "120"}) {
        f = fopen(path, "wb");
        assert(f && fputs(invalid, f) >= 0 && fclose(f) == 0);
        assert(!tt::config::highFrameRate(path));
    }
}
