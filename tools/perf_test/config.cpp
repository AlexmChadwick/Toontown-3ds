// Pass an unused file in a private temporary directory.
#include "core/config.h"
#include "core/log.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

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

namespace {
void writeFile(const char* path, const char* text) {
    FILE* file = fopen(path, "wb");
    assert(file);
    const size_t size = strlen(text);
    assert(fwrite(text, 1, size, file) == size);
    assert(fclose(file) == 0);
}

void writeBytes(const char* path, const char* data, size_t size) {
    FILE* file = fopen(path, "wb");
    assert(file);
    assert(fwrite(data, 1, size, file) == size);
    assert(fclose(file) == 0);
}

std::string readFile(const char* path) {
    FILE* file = fopen(path, "rb");
    assert(file);
    char content[32]{};
    const size_t size = fread(content, 1, sizeof(content), file);
    assert(!ferror(file) && fclose(file) == 0);
    return std::string(content, size);
}

void checkDefaults(const tt::config::Settings& settings) {
    assert(!strcmp(settings.host, TT_DEFAULT_HOST));
    assert(settings.port == TT_DEFAULT_PORT);
    assert(!strcmp(settings.token, TT_DEFAULT_TOKEN));
    assert(settings.online);
    assert(!settings.groups && !settings.badges && !settings.platform[0]);
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const char* path = argv[1];
    checkDefaults(tt::config::load(path));

    char platformPath[1024];
    assert(snprintf(platformPath, sizeof(platformPath), "%s", path) < int(sizeof(platformPath)));
    char* slash = strrchr(platformPath, '/');
    assert(slash);
    snprintf(slash + 1, sizeof(platformPath) - size_t(slash + 1 - platformPath), "platform.txt");

    writeFile(path,
        "# config comments\n"
        "host = 127.0.0.1 # local\n"
        "port=7198\n"
        "token=fixture-sentinel\n"
        "online=0\n"
        "groups=1\n"
        "badges=1\n"
        "platform=server\n"
        "future_setting=ignored\n");
    auto settings = tt::config::load(path);
    assert(!strcmp(settings.host, "127.0.0.1"));
    assert(settings.port == 7198 && !settings.online);
    assert(settings.groups && settings.badges);
    assert(!strcmp(settings.token, "fixture-sentinel"));
    assert(!strcmp(settings.platform, "server"));

    writeFile(platformPath, "debug\nignored\n");
    settings = tt::config::load(path);
    assert(!strcmp(settings.platform, "debug"));
    const char embeddedNullPlatform[] = "debug\0invalid\n";
    writeBytes(platformPath, embeddedNullPlatform, sizeof(embeddedNullPlatform) - 1);
    settings = tt::config::load(path);
    assert(!strcmp(settings.platform, "server"));
    const std::string oversizedPlatform = std::string(40, 'p');
    writeFile(platformPath, oversizedPlatform.c_str());
    settings = tt::config::load(path);
    assert(!strcmp(settings.platform, "server"));
    assert(remove(platformPath) == 0);

    for (const char* invalid : {
             "host=127.0.0.1\nport=7198x\n",
             "host=127.0.0.1\nport=-1\n",
             "host=127.0.0.1\nport=0\n",
             "host=127.0.0.1\nonline=2\n",
             "host=127.0.0.1\ngroups=true\n",
             "host=127.0.0.1\nbadges=-1\n",
             "host=127.0.0.1\nport=65536\n",
             "host=\n",
             "host=127.0.0.1\nplatform=platform-name-too-long\n"}) {
        writeFile(path, invalid);
        checkDefaults(tt::config::load(path));
    }

    const std::string oversizedHost = "host=" + std::string(80, 'h') + "\n";
    writeFile(path, oversizedHost.c_str());
    checkDefaults(tt::config::load(path));
    const std::string oversizedLine = "unknown=" + std::string(200, 'x') + "\n";
    writeFile(path, oversizedLine.c_str());
    checkDefaults(tt::config::load(path));
    const char embeddedNull[] = "host=127.0.0.1\nport=7198\nonline=0\0online=1\n";
    writeBytes(path, embeddedNull, sizeof(embeddedNull) - 1);
    checkDefaults(tt::config::load(path));

    const std::string backupPath = std::string(path) + ".backup";
    assert(rename(path, backupPath.c_str()) == 0);
    assert(mkdir(path, 0700) == 0);
    checkDefaults(tt::config::load(path));
    assert(rmdir(path) == 0);
    assert(rename(backupPath.c_str(), path) == 0);

    char framePath[1024];
    assert(snprintf(framePath, sizeof(framePath), "%s.fps", path) < int(sizeof(framePath)));
    assert(!tt::config::highFrameRate(nullptr) && !tt::config::saveFrameRate(true, nullptr));
    assert(!tt::config::highFrameRate("") && !tt::config::saveFrameRate(true, ""));
    assert(!tt::config::highFrameRate(framePath));
    for (bool high : {true, false, true}) {
        assert(tt::config::saveFrameRate(high, framePath));
        assert(tt::config::highFrameRate(framePath) == high);
        assert(readFile(framePath) == (high ? "60\n" : "30\n"));
        assert(tt::config::load(path).groups == false);
    }
    for (const char* accepted : {"60", "60\n", "60\r\n"}) {
        writeFile(framePath, accepted);
        assert(tt::config::highFrameRate(framePath));
    }
    for (const char* invalid : {"", "6", "60x", "600", "60\n4", "120"}) {
        writeFile(framePath, invalid);
        assert(!tt::config::highFrameRate(framePath));
    }

    writeFile(framePath, "60\n");
    char temporaryPath[1056];
    assert(snprintf(temporaryPath, sizeof(temporaryPath), "%s.tmp", framePath) < int(sizeof(temporaryPath)));
    assert(mkdir(temporaryPath, 0700) == 0);
    assert(!tt::config::saveFrameRate(false, framePath));
    assert(tt::config::highFrameRate(framePath));
    assert(rmdir(temporaryPath) == 0);

    assert(remove(framePath) == 0);
    assert(mkdir(framePath, 0700) == 0);
    char markerPath[1056];
    assert(snprintf(markerPath, sizeof(markerPath), "%s/marker", framePath) < int(sizeof(markerPath)));
    writeFile(markerPath, "preserve");
    assert(!tt::config::saveFrameRate(false, framePath));
    assert(readFile(markerPath) == "preserve");
    FILE* leftover = fopen(temporaryPath, "rb");
    assert(!leftover);
    assert(remove(markerPath) == 0);
    assert(rmdir(framePath) == 0);

    assert(remove(path) == 0);
}
