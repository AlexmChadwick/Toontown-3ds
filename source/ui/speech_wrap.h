#pragma once

#include <cstdint>
#include <cstring>

namespace tt::ui {

inline float fitTextScale(float scale, float width, float space) {
    return width > space && width > 0 ? scale * space / width : scale;
}

// Work in the drawing font's advance units. Keep a word intact if it
// fits on a fresh line. A longer word may break only between glyphs.
template<class Advance>
void wrapSpeech(const char* src, int sourceLimit, char* dst, int capacity, float limit, int maxLines, Advance advance) {
    if (capacity <= 0) return;
    int n = 0, space = -1, lines = 1;
    float width = 0, word = 0;
    const auto* p = reinterpret_cast<const unsigned char*>(src);
    while (sourceLimit > 0 && *p && n < capacity - 1) {
        const unsigned char lead = *p;
        int bytes = lead < 0x80 ? 1 : lead < 0xc2 || lead > 0xf4 ? 0 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (bytes > sourceLimit) break;
        uint32_t code = bytes <= 1 ? lead : lead & (0x7f >> bytes);
        for (int i = 1; i < bytes; ++i) {
            if ((p[i] & 0xc0) != 0x80) {
                bytes = 0;
                break;
            }
            code = (code << 6) | (p[i] & 63);
        }
        if ((bytes == 3 && code < 0x800) || (bytes == 4 && code < 0x10000) ||
            (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff) bytes = 0;
        const bool bad = !bytes;
        if (bad) {
            bytes = 1;
            code = '?';
        }
        p += bytes;
        sourceLimit -= bytes;
        if (code == '\n') {
            if (lines == maxLines) break;
            if (n && dst[n - 1] == ' ') --n;
            ++lines;
            dst[n++] = '\n';
            width = word = 0;
            space = -1;
            continue;
        }
        if (code == ' ' && (!n || dst[n - 1] == ' ' || dst[n - 1] == '\n')) continue;
        const float step = advance(code);
        if (code != ' ' && width + step > limit && width > 0) {
            if (lines == maxLines) {
                if (space >= 0) n = space;
                break;
            }
            ++lines;
            if (space >= 0) {
                dst[space] = '\n';
                width = word;
                space = -1;
            } else {
                if (n + 1 + bytes >= capacity) break;
                dst[n++] = '\n';
                width = word = 0;
            }
        }
        if (n + bytes >= capacity) break;
        if (code == ' ') {
            space = n;
            word = 0;
        } else word += step;
        width += step;
        if (bad) dst[n++] = '?';
        else {
            std::memcpy(dst + n, p - bytes, bytes);
            n += bytes;
        }
    }
    if (n && dst[n - 1] == ' ') --n;
    dst[n] = 0;
}

} // namespace tt::ui
