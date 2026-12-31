#include "core/config.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef __3DS__
#include <3ds.h>
#endif

#include "core/log.h"

namespace tt::config {

namespace {

char* trim(char* s) {
    while (*s == ' ' || *s == '\t') s++;
    char* end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) *--end = '\0';
    return s;
}

} // namespace

namespace {

Settings loadServer(const char* path);

// The stock development server uses the entire play token as the account key.
// Save a new key before using it. Never replace a damaged or unreadable one.
bool loadGuest(const char* serverPath, Settings& s) {
    char path[512];
    const char* slash = strrchr(serverPath, '/');
    const size_t dir = slash ? size_t(slash + 1 - serverPath) : 0;
    if (dir + sizeof("guest.bin") > sizeof(path)) return false;
    memcpy(path, serverPath, dir);
    memcpy(path + dir, "guest.bin", sizeof("guest.bin"));

    unsigned char id[16]{};
    FILE* file = fopen(path, "rb");
    if (file) {
        const bool ok = fread(id, 1, sizeof(id), file) == sizeof(id) &&
                        fgetc(file) == EOF && !ferror(file);
        fclose(file);
        if (!ok) return false;
    } else {
#ifdef __3DS__
        if (R_FAILED(sslcInit(0))) return false;
        const bool generated = R_SUCCEEDED(sslcGenerateRandomData(id, sizeof(id)));
        sslcExit();
#else
        FILE* random = fopen("/dev/urandom", "rb");
        if (!random) return false;
        const bool generated = fread(id, 1, sizeof(id), random) == sizeof(id);
        fclose(random);
#endif
        if (!generated) return false;
        file = fopen(path, "wbx");
        if (!file) return false;
        const bool written = fwrite(id, 1, sizeof(id), file) == sizeof(id);
        if (fclose(file) || !written) {
            remove(path);
            return false;
        }
    }
    strcpy(s.token, "3ds-");
    for (size_t i = 0; i < sizeof(id); ++i)
        snprintf(s.token + 4 + 2 * i, 3, "%02x", unsigned(id[i]));
    return true;
}

// Platform-badge debug override: platform.txt beside server.txt (first word wins).
void loadPlatformOverride(const char* serverPath, Settings& s) {
    char path[128];
    snprintf(path, sizeof(path), "%s", serverPath);
    char* slash = strrchr(path, '/');
    if (!slash) return;
    snprintf(slash + 1, sizeof(path) - size_t(slash + 1 - path), "platform.txt");
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[32];
    if (fgets(line, sizeof(line), f)) {
        if (char* hash = strchr(line, '#')) *hash = '\0';
        const char* v = trim(line);
        if (*v) snprintf(s.platform, sizeof(s.platform), "%s", v);
    }
    fclose(f);
    TT_LOG("config: platform override '%s' (%s)", s.platform, path);
}

} // namespace

Settings load(const char* path) {
    Settings s = loadServer(path);
    if (s.online && !s.token[0] && !loadGuest(path, s))
        TT_LOG("config: could not read or create guest.bin, online play unavailable");
    loadPlatformOverride(path, s);
    return s;
}

bool highFrameRate(const char* path) {
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    char value[5]{};
    const auto n = fread(value, 1, sizeof(value), file);
    const bool enabled = !ferror(file) &&
        ((n == 2 && !memcmp(value, "60", 2)) ||
         (n == 3 && !memcmp(value, "60\n", 3)) ||
         (n == 4 && !memcmp(value, "60\r\n", 4)));
    fclose(file);
    return enabled;
}

bool saveFrameRate(bool high, const char* path) {
    FILE* file = fopen(path, "wb");
    if (!file) return false;
    const bool ok = fwrite(high ? "60\n" : "30\n", 1, 3, file) == 3;
    return fclose(file) == 0 && ok;
}

namespace {

Settings loadServer(const char* path) {
    Settings s;
    FILE* f = fopen(path, "r");
    if (!f) {
        TT_LOG("config: %s not found, using defaults (host %s)", path, s.host);
        return s;
    }
    char line[160];
    while (fgets(line, sizeof(line), f)) {
        if (char* hash = strchr(line, '#')) *hash = '\0';
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* key = trim(line);
        const char* value = trim(eq + 1);
        if (!strcmp(key, "host")) {
            snprintf(s.host, sizeof(s.host), "%s", value);
        } else if (!strcmp(key, "port")) {
            s.port = atoi(value);
        } else if (!strcmp(key, "token")) {
            snprintf(s.token, sizeof(s.token), "%s", value);
        } else if (!strcmp(key, "online")) {
            s.online = atoi(value) != 0;
        } else if (!strcmp(key, "groups")) {
            s.groups = !strcmp(value, "1");
        } else if (!strcmp(key, "badges")) {
            s.badges = !strcmp(value, "1");
        } else if (!strcmp(key, "platform")) {
            snprintf(s.platform, sizeof(s.platform), "%s", value);
        }
    }
    fclose(f);
    TT_LOG("config: server %s:%d%s", s.host, s.port, s.online ? "" : " (offline)");
    return s;
}

} // namespace

} // namespace tt::config
