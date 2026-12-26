#include "core/config.h"

#include <cstdio>
#include <cstring>
#include <cerrno>
#include <unistd.h>

#include "core/log.h"

namespace tt::config {

namespace {

bool copyValue(char* destination, size_t capacity, const char* value) {
    const size_t length = strlen(value);
    if (length >= capacity) return false;
    memcpy(destination, value, length + 1);
    return true;
}

bool parseNumber(const char* value, unsigned maximum, unsigned& result) {
    if (!*value) return false;
    unsigned parsed = 0;
    for (const char* digit = value; *digit; ++digit) {
        if (*digit < '0' || *digit > '9') return false;
        const unsigned next = static_cast<unsigned>(*digit - '0');
        if (next > maximum || parsed > (maximum - next) / 10) return false;
        parsed = parsed * 10 + next;
    }
    result = parsed;
    return true;
}

bool readLine(FILE* file, char* line, size_t capacity, bool& hasLine) {
    size_t length = 0;
    hasLine = false;
    int byte = 0;
    while ((byte = fgetc(file)) != EOF) {
        if (byte == '\0') return false;
        if (byte == '\n') {
            hasLine = true;
            break;
        }
        if (length + 1 >= capacity) return false;
        line[length++] = static_cast<char>(byte);
    }
    if (ferror(file)) return false;
    if (byte == EOF && length) hasLine = true;
    line[length] = '\0';
    return true;
}

char* trim(char* s) {
    while (*s == ' ' || *s == '\t') s++;
    char* end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) *--end = '\0';
    return s;
}

} // namespace

namespace {

Settings loadServer(const char* path);

// Platform-badge debug override: platform.txt beside server.txt (first word wins).
void loadPlatformOverride(const char* serverPath, Settings& s) {
    char path[256];
    if (!serverPath || snprintf(path, sizeof(path), "%s", serverPath) >= int(sizeof(path))) return;
    char* slash = strrchr(path, '/');
    if (!slash) return;
    const size_t suffixCapacity = sizeof(path) - size_t(slash + 1 - path);
    if (snprintf(slash + 1, suffixCapacity, "platform.txt") >= int(suffixCapacity)) return;
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[32];
    bool hasLine = false;
    bool valid = readLine(f, line, sizeof(line), hasLine) && hasLine;
    if (ferror(f)) valid = false;
    if (fclose(f) != 0) valid = false;
    if (valid) {
        if (char* hash = strchr(line, '#')) *hash = '\0';
        const char* v = trim(line);
        const bool oneWord = strpbrk(v, " \t\r\n") == nullptr;
        if (*v && oneWord && copyValue(s.platform, sizeof(s.platform), v)) {
            TT_LOG("config: platform override '%s' (%s)", s.platform, path);
            return;
        }
    }
    TT_LOG("config: invalid platform override ignored (%s)", path);
}

} // namespace

Settings load(const char* path) {
    Settings s = loadServer(path);
    loadPlatformOverride(path, s);
    return s;
}

bool highFrameRate(const char* path) {
    if (!path || !path[0]) return false;
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    char value[5]{};
    const auto n = fread(value, 1, sizeof(value), file);
    const bool enabled = !ferror(file) &&
        ((n == 2 && !memcmp(value, "60", 2)) ||
         (n == 3 && !memcmp(value, "60\n", 3)) ||
         (n == 4 && !memcmp(value, "60\r\n", 4)));
    return fclose(file) == 0 && enabled;
}

bool saveFrameRate(bool high, const char* path) {
    if (!path || !path[0]) return false;
    char temporary[512];
    const int length = snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    if (length < 0 || length >= int(sizeof(temporary))) {
        TT_LOG("config: frame-rate path is too long");
        return false;
    }

    FILE* file = fopen(temporary, "wb");
    if (!file) {
        TT_LOG("config: cannot open frame-rate temporary file (%d)", errno);
        return false;
    }
    const bool written = fwrite(high ? "60\n" : "30\n", 1, 3, file) == 3 &&
        fflush(file) == 0 && fsync(fileno(file)) == 0;
    const bool closed = fclose(file) == 0;
    if (!written || !closed) {
        const int error = errno;
        if (remove(temporary) != 0 && errno != ENOENT)
            TT_LOG("config: cannot remove frame-rate temporary file (%d)", errno);
        TT_LOG("config: frame-rate write failed (%d)", error);
        return false;
    }
    if (rename(temporary, path) != 0) {
        const int error = errno;
        if (remove(temporary) != 0 && errno != ENOENT)
            TT_LOG("config: cannot remove frame-rate temporary file (%d)", errno);
        TT_LOG("config: cannot publish frame-rate file (%d)", error);
        return false;
    }
    return true;
}

namespace {

Settings loadServer(const char* path) {
    Settings s;
    if (!path) return s;
    FILE* f = fopen(path, "r");
    if (!f) {
        TT_LOG("config: %s not found, using defaults (host %s)", path, s.host);
        return s;
    }
    Settings candidate = s;
    char line[160];
    bool valid = true;
    while (valid) {
        bool hasLine = false;
        if (!readLine(f, line, sizeof(line), hasLine)) {
            valid = false;
            break;
        }
        if (!hasLine) break;
        if (char* hash = strchr(line, '#')) *hash = '\0';
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* key = trim(line);
        const char* value = trim(eq + 1);
        if (!strcmp(key, "host")) {
            if (!*value || !copyValue(candidate.host, sizeof(candidate.host), value)) valid = false;
        } else if (!strcmp(key, "port")) {
            unsigned number = 0;
            if (!parseNumber(value, 65535, number) || number == 0) valid = false;
            else candidate.port = static_cast<int>(number);
        } else if (!strcmp(key, "token")) {
            if (!copyValue(candidate.token, sizeof(candidate.token), value)) valid = false;
        } else if (!strcmp(key, "online")) {
            if (!strcmp(value, "0")) candidate.online = false;
            else if (!strcmp(value, "1")) candidate.online = true;
            else valid = false;
        } else if (!strcmp(key, "groups")) {
            if (!strcmp(value, "0")) candidate.groups = false;
            else if (!strcmp(value, "1")) candidate.groups = true;
            else valid = false;
        } else if (!strcmp(key, "badges")) {
            if (!strcmp(value, "0")) candidate.badges = false;
            else if (!strcmp(value, "1")) candidate.badges = true;
            else valid = false;
        } else if (!strcmp(key, "platform")) {
            if (!copyValue(candidate.platform, sizeof(candidate.platform), value)) valid = false;
        }
        if (!valid) break;
    }
    if (ferror(f)) valid = false;
    if (fclose(f) != 0) valid = false;
    if (!valid) {
        TT_LOG("config: invalid %s, using defaults (host %s)", path, s.host);
        return s;
    }
    s = candidate;
    TT_LOG("config: server %s:%d%s", s.host, s.port, s.online ? "" : " (offline)");
    return s;
}

} // namespace

} // namespace tt::config
