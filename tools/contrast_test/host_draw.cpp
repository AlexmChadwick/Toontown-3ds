#include "host_draw.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "render/model.h"

namespace {

std::string gRoot;
int gW = 320, gH = 240;
std::vector<u32> gPixels;
std::vector<float> gDepth;
bool gDepthOn = true;
C2D_TintMode gTintMode = C2D_TintSolid;
std::vector<host::Label> gLabels;

constexpr u32 rgba(u32 r, u32 g, u32 b, u32 a) { return r | g << 8 | b << 16 | a << 24; }
u32 ch(u32 c, int i) { return c >> (8 * i) & 255; }

u32 blend(u32 under, u32 over) {
    const u32 a = ch(over, 3);
    u32 out = 0xFF000000;
    for (int i = 0; i < 3; ++i) out |= (ch(over, i) * a + ch(under, i) * (255 - a) + 127) / 255 << (8 * i);
    return out;
}

u32 lerp(u32 a, u32 b, float t) {
    u32 out = 0;
    for (int i = 0; i < 4; ++i) out |= u32(ch(a, i) + (float(ch(b, i)) - float(ch(a, i))) * t + 0.5f) << (8 * i);
    return out;
}

// GPU_GEQUAL with depth writes, citro2d's default state.
void put(int x, int y, float z, u32 c) {
    if (x < 0 || y < 0 || x >= gW || y >= gH) return;
    const size_t i = size_t(y) * gW + x;
    if (gDepthOn) {
        if (z < gDepth[i]) return;
        gDepth[i] = z;
    }
    gPixels[i] = blend(gPixels[i], c);
}

// Pixel centres inside the quad's parallelogram: o + s * u + t * v, s and t in 0..1.
template <class Shade>
void quad(float ox, float oy, float ux, float uy, float vx, float vy, float z, Shade shade) {
    const float det = ux * vy - uy * vx;
    if (std::fabs(det) < 1e-6f) return;
    const float xs[4] = {ox, ox + ux, ox + vx, ox + ux + vx}, ys[4] = {oy, oy + uy, oy + vy, oy + uy + vy};
    const int x0 = int(std::floor(*std::min_element(xs, xs + 4))), x1 = int(std::ceil(*std::max_element(xs, xs + 4)));
    const int y0 = int(std::floor(*std::min_element(ys, ys + 4))), y1 = int(std::ceil(*std::max_element(ys, ys + 4)));
    for (int y = std::max(y0, 0); y < std::min(y1, gH); ++y)
        for (int x = std::max(x0, 0); x < std::min(x1, gW); ++x) {
            const float px = x + 0.5f - ox, py = y + 0.5f - oy;
            const float s = (px * vy - py * vx) / det, t = (ux * py - uy * px) / det;
            if (s >= 0 && s < 1 && t >= 0 && t < 1) put(x, y, z, shade(s, t));
        }
}

// ---- textures ----
struct Image {
    int w = 0, h = 0;
    std::vector<u32> px; // row 0 = top
    u32 at(int x, int y) const {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return px[size_t(y) * w + x];
    }
    // Linear filter at texel position (x, y).
    u32 sample(float x, float y) const {
        x -= 0.5f;
        y -= 0.5f;
        const int ix = int(std::floor(x)), iy = int(std::floor(y));
        const float fx = x - ix, fy = y - iy;
        return lerp(lerp(at(ix, iy), at(ix + 1, iy), fx), lerp(at(ix, iy + 1), at(ix + 1, iy + 1), fx), fy);
    }
};

int morton(int x, int y) {
    int m = 0;
    for (int b = 0; b < 3; ++b) m |= (x >> b & 1) << (2 * b) | (y >> b & 1) << (2 * b + 1);
    return m;
}

// One 4x4 ETC1 block as the PICA stores it: a little-endian u64.
void etc1Block(u64 v, u32 out[16]) {
    static const int kTable[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};
    const bool flip = v >> 32 & 1, diff = v >> 33 & 1;
    const int table[2] = {int(v >> 37 & 7), int(v >> 34 & 7)};
    int base[2][3];
    for (int c = 0; c < 3; ++c) {
        const int shift = 56 - 8 * c;
        if (diff) {
            const int a = int(v >> (shift + 3) & 31);
            int d = int(v >> shift & 7);
            if (d >= 4) d -= 8;
            const int b = a + d;
            base[0][c] = a << 3 | a >> 2;
            base[1][c] = b << 3 | b >> 2;
        } else {
            base[0][c] = int(v >> (shift + 4) & 15) * 17;
            base[1][c] = int(v >> shift & 15) * 17;
        }
    }
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y) {
            const int i = x * 4 + y, half = (flip ? y : x) >= 2;
            const int mod = kTable[table[half]][v >> i & 1] * ((v >> (i + 16) & 1) ? -1 : 1);
            u32 p = 0xFF000000;
            for (int c = 0; c < 3; ++c) p |= u32(std::clamp(base[half][c] + mod, 0, 255)) << (8 * c);
            out[y * 4 + x] = p;
        }
}

Image decode(const std::vector<u8>& data, int w, int h, int format) {
    Image im;
    im.w = w;
    im.h = h;
    im.px.resize(size_t(w) * h);
    size_t at = 0;
    auto u16At = [&](size_t i) { return u32(data[at + i * 2]) | u32(data[at + i * 2 + 1]) << 8; };
    for (int ty = 0; ty < h; ty += 8)
        for (int tx = 0; tx < w; tx += 8) {
            if (format == GPU_ETC1 || format == GPU_ETC1A4) {
                for (int b = 0; b < 4; ++b) {
                    u64 alpha = ~u64(0), color = 0;
                    if (format == GPU_ETC1A4) {
                        std::memcpy(&alpha, &data.at(at), 8);
                        at += 8;
                    }
                    std::memcpy(&color, &data.at(at), 8);
                    at += 8;
                    u32 block[16];
                    etc1Block(color, block);
                    for (int y = 0; y < 4; ++y)
                        for (int x = 0; x < 4; ++x) {
                            const u32 a = u32(alpha >> (4 * (x * 4 + y)) & 15) * 17;
                            im.px[size_t(ty + (b >> 1) * 4 + y) * w + tx + (b & 1) * 4 + x] =
                                (block[y * 4 + x] & 0xFFFFFF) | a << 24;
                        }
                }
                continue;
            }
            size_t bytes = 128;
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    const int m = morton(x, y);
                    u32 p = 0;
                    if (format == GPU_RGBA4) {
                        const u32 v = u16At(m);
                        p = rgba((v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17);
                    } else if (format == GPU_RGBA5551) {
                        const u32 v = u16At(m);
                        p = rgba((v >> 11) * 255 / 31, (v >> 6 & 31) * 255 / 31, (v >> 1 & 31) * 255 / 31, (v & 1) * 255);
                    } else if (format == GPU_RGB565) {
                        const u32 v = u16At(m);
                        p = rgba((v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31, 255);
                    } else if (format == GPU_LA8) {
                        const u32 v = u16At(m);
                        p = rgba(v >> 8, v >> 8, v >> 8, v & 255);
                    } else if (format == GPU_RGBA8) {
                        bytes = 256;
                        const u8* q = &data.at(at + size_t(m) * 4);
                        p = rgba(q[3], q[2], q[1], q[0]);
                    } else if (format == GPU_A4) {
                        bytes = 32;
                        const u8 v = data.at(at + m / 2);
                        p = rgba(255, 255, 255, ((m & 1) ? v >> 4 : v & 15) * 17);
                    } else if (format == GPU_L8 || format == GPU_A8) {
                        bytes = 64;
                        const u32 v = data.at(at + m);
                        p = format == GPU_L8 ? rgba(v, v, v, 255) : rgba(255, 255, 255, v);
                    } else {
                        std::fprintf(stderr, "unsupported texture format %d\n", format);
                        std::abort();
                    }
                    im.px[size_t(ty + y) * w + tx + x] = p;
                }
            at += bytes;
        }
    return im;
}

// The Image behind each C3D_Tex (host pointers do not fit the u32 fields).
std::map<const C3D_Tex*, Image> gImages;

std::string hostPath(const char* path) {
    return std::strncmp(path, "romfs:/", 7) ? std::string(path) : gRoot + "/romfs/" + (path + 7);
}

bool readFile(const std::string& path, std::vector<u8>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    out.resize(size_t(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

template <class T>
T get(const std::vector<u8>& d, size_t at) {
    T v;
    assert(at + sizeof(T) <= d.size());
    std::memcpy(&v, d.data() + at, sizeof(T));
    return v;
}

} // namespace

// ---- fonts: the shipped .bcfnt files ----
struct C2D_Font_s {
    std::vector<u8> file;
    int cellW = 0, cellH = 0, baseline = 0, cols = 0, rows = 0, lineFeed = 0;
    u16 fallback = 0;
    std::vector<Image> sheets;
    std::map<u32, u16> glyphs;
    struct Width {
        s8 left;
        u8 glyph, advance;
    };
    std::map<u16, Width> widths;
    Width defaultWidth{};

    u16 glyph(u32 code) const {
        auto it = glyphs.find(code);
        return it == glyphs.end() ? fallback : it->second;
    }
    Width width(u16 g) const {
        auto it = widths.find(g);
        return it == widths.end() ? defaultWidth : it->second;
    }
    float unit() const { return 30.0f / cellH; } // citro2d's text scale: a cell is 30 px at 1.0
};

struct C2D_TextBuf_s {
    std::string chars;
};

namespace {

C2D_Font loadFont(const char* path) {
    auto* f = new C2D_Font_s;
    if (!readFile(hostPath(path), f->file)) {
        delete f;
        return nullptr;
    }
    const auto& d = f->file;
    const size_t finf = get<u16>(d, 6); // the header size
    f->lineFeed = d[finf + 9];
    f->fallback = get<u16>(d, finf + 10);
    f->defaultWidth = {s8(d[finf + 12]), d[finf + 13], d[finf + 14]};
    const u32 tglp = get<u32>(d, finf + 16);
    u32 cwdh = get<u32>(d, finf + 20), cmap = get<u32>(d, finf + 24);
    f->cellW = d[tglp];
    f->cellH = d[tglp + 1];
    f->baseline = d[tglp + 2];
    const u32 sheetSize = get<u32>(d, tglp + 4);
    const int count = get<u16>(d, tglp + 8), format = get<u16>(d, tglp + 10);
    f->cols = get<u16>(d, tglp + 12);
    f->rows = get<u16>(d, tglp + 14);
    const int w = get<u16>(d, tglp + 16), h = get<u16>(d, tglp + 18);
    const u32 pixels = get<u32>(d, tglp + 20);
    for (int i = 0; i < count; ++i) {
        const auto first = d.begin() + pixels + sheetSize * i;
        f->sheets.push_back(decode(std::vector<u8>(first, first + sheetSize), w, h, format));
    }
    for (; cwdh; cwdh = get<u32>(d, cwdh + 4)) {
        const u32 a = get<u16>(d, cwdh), b = get<u16>(d, cwdh + 2);
        for (u32 g = a; g <= b; ++g) {
            const size_t at = cwdh + 8 + (g - a) * 3;
            f->widths[u16(g)] = {s8(d[at]), d[at + 1], d[at + 2]};
        }
    }
    for (; cmap; cmap = get<u32>(d, cmap + 8)) {
        const u32 a = get<u16>(d, cmap), b = get<u16>(d, cmap + 2), type = get<u16>(d, cmap + 4);
        if (type == 0) {
            const u32 offset = get<u16>(d, cmap + 12);
            for (u32 c = a; c <= b; ++c) f->glyphs[c] = u16(offset + c - a);
        } else if (type == 1) {
            for (u32 c = a; c <= b; ++c) {
                const u16 g = get<u16>(d, cmap + 12 + (c - a) * 2);
                if (g != 0xFFFF) f->glyphs[c] = g;
            }
        } else {
            const u32 n = get<u16>(d, cmap + 12);
            for (u32 i = 0; i < n; ++i) f->glyphs[get<u16>(d, cmap + 14 + i * 4)] = get<u16>(d, cmap + 16 + i * 4);
        }
    }
    return f;
}

std::string stringOf(const C2D_Text* t) {
    return t->buf ? t->buf->chars.substr(t->begin, t->end - t->begin) : std::string();
}

float lineWidth(const C2D_Font_s& f, const std::string& s) {
    float w = 0;
    for (unsigned char c : s) w += f.width(f.glyph(c)).advance;
    return w * f.unit();
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out(1);
    for (char c : s) {
        if (c == '\n') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

std::vector<std::string> wrapped(const C2D_Font_s& f, const std::string& s, float maxW) {
    std::vector<std::string> out;
    for (const std::string& line : split(s)) {
        std::string row;
        for (size_t i = 0; i < line.size();) {
            size_t j = line.find(' ', i);
            if (j == std::string::npos) j = line.size();
            const std::string word = line.substr(i, j - i), next = row.empty() ? word : row + " " + word;
            if (!row.empty() && lineWidth(f, next) > maxW) {
                out.push_back(row);
                row = word;
            } else {
                row = next;
            }
            i = j + 1;
        }
        out.push_back(row);
    }
    return out;
}

double luminance(u32 c) {
    auto linear = [](u32 v) {
        const double s = v / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(ch(c, 0)) + 0.7152 * linear(ch(c, 1)) + 0.0722 * linear(ch(c, 2));
}

} // namespace

namespace host {

void setRoot(const std::string& root) { gRoot = root; }

void begin(int w, int h, u32 clear) {
    gW = w;
    gH = h;
    gPixels.assign(size_t(w) * h, clear);
    gDepth.assign(size_t(w) * h, 0.0f);
    gDepthOn = true;
    gTintMode = C2D_TintSolid;
    gLabels.clear();
}

double contrast(u32 a, u32 b) {
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

u32 pixel(int x, int y) { return gPixels.at(size_t(y) * gW + x); }

bool savePpm(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", gW, gH);
    for (u32 p : gPixels) {
        const u8 c[3] = {u8(p), u8(p >> 8), u8(p >> 16)};
        std::fwrite(c, 1, 3, f);
    }
    return std::fclose(f) == 0;
}

// An earlier pass of the same string in another colour within three pixels is an outline or a
// shadow. Only opaque passes on all four sides count as the label's background: a shadow on one
// side leaves the other edge of every glyph on whatever is behind it.
const std::vector<Label>& labels() {
    for (size_t i = 0; i < gLabels.size(); ++i) {
        Label& fill = gLabels[i];
        u32 outline = 0;
        bool left = false, right = false, up = false, down = false, single = true;
        for (size_t j = i; j-- > 0;) {
            Label& p = gLabels[j];
            if (p.text != fill.text || p.scale != fill.scale || std::fabs(p.x - fill.x) > 3 || std::fabs(p.y - fill.y) > 3) break;
            p.backing = true;
            if (p.color == fill.color) { // bold: judge the pass that had no ink of its own under it
                fill.ratio = p.ratio;
                fill.under = p.under;
                fill.visible = p.visible;
                continue;
            }
            if (ch(p.color, 3) != 255 || (outline && outline != p.color)) single = false;
            outline = p.color;
            left |= p.x < fill.x - 0.4f;
            right |= p.x > fill.x + 0.4f;
            up |= p.y < fill.y - 0.4f;
            down |= p.y > fill.y + 0.4f;
        }
        if (!single || !left || !right || !up || !down) continue;
        fill.outlined = true;
        fill.under = outline;
        fill.ratio = contrast(fill.color, outline);
    }
    return gLabels;
}

} // namespace host

// ---- render::Model, textures only ----
namespace tt::render {

bool loadTexture(FILE*, const TexEntry&, C3D_Tex*) { return false; }

bool Model::load(const char* path) {
    unload();
    std::vector<u8> d;
    if (!readFile(hostPath(path), d) || d.size() < 64 || std::memcmp(d.data(), "TTM1", 4)) return false;
    numTextures_ = get<u16>(d, 8);
    const u32 table = get<u32>(d, 44);
    textures_ = new C3D_Tex[numTextures_]{};
    for (int i = 0; i < numTextures_; ++i) {
        const auto e = get<TexEntry>(d, table + i * sizeof(TexEntry));
        textures_[i].width = e.width;
        textures_[i].height = e.height;
        gImages[&textures_[i]] = decode(std::vector<u8>(d.begin() + e.dataOffset, d.begin() + e.dataOffset + e.dataSize),
                                        e.width, e.height, e.format);
    }
    vertices_ = textures_; // loaded()
    return true;
}

void Model::unload() {
    for (int i = 0; i < numTextures_; ++i) gImages.erase(&textures_[i]);
    delete[] textures_;
    textures_ = nullptr;
    vertices_ = nullptr;
    numTextures_ = 0;
}

Model::~Model() { unload(); }

void Model::swap(Model& other) {
    std::swap(textures_, other.textures_);
    std::swap(vertices_, other.vertices_);
    std::swap(numTextures_, other.numTextures_);
}

} // namespace tt::render

// ---- citro2d ----
extern "C" {

void C2D_Prepare() {}
void C2D_Flush() {}
void C2D_SceneSize(u32, u32, bool) {}
bool C3D_FrameDrawOn(C3D_RenderTarget*) { return true; }
void C3D_SetScissor(GPU_SCISSORMODE, u32, u32, u32, u32) {}
void C3D_DepthTest(bool enable, GPU_TESTFUNC, GPU_WRITEMASK) { gDepthOn = enable; }

bool C2D_SetTintMode(C2D_TintMode mode) {
    gTintMode = mode;
    return true;
}

bool C2D_DrawRectangle(float x, float y, float z, float w, float h, u32 c0, u32 c1, u32 c2, u32 c3) {
    quad(x, y, w, 0, 0, h, z, [&](float s, float t) { return lerp(lerp(c0, c1, s), lerp(c2, c3, s), t); });
    return true;
}

bool C2D_DrawTriangle(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float x2, float y2, u32 c2, float z) {
    const float det = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (std::fabs(det) < 1e-6f) return true;
    const int left = int(std::floor(std::min({x0, x1, x2}))), right = int(std::ceil(std::max({x0, x1, x2})));
    const int top = int(std::floor(std::min({y0, y1, y2}))), bottom = int(std::ceil(std::max({y0, y1, y2})));
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x) {
            const float px = x + 0.5f - x0, py = y + 0.5f - y0;
            const float s = (px * (y2 - y0) - py * (x2 - x0)) / det, t = ((x1 - x0) * py - (y1 - y0) * px) / det;
            if (s < 0 || t < 0 || s + t > 1) continue;
            put(x, y, z, s + t > 0 ? lerp(c0, lerp(c1, c2, t / (s + t)), s + t) : c0);
        }
    return true;
}

bool C2D_DrawLine(float x0, float y0, u32 c0, float x1, float y1, u32 c1, float thickness, float z) {
    const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0) return true;
    const float nx = -dy / len * thickness, ny = dx / len * thickness;
    quad(x0 - nx / 2, y0 - ny / 2, dx, dy, nx, ny, z, [&](float s, float) { return lerp(c0, c1, s); });
    return true;
}

bool C2D_DrawEllipse(float x, float y, float z, float w, float h, u32 c0, u32 c1, u32 c2, u32 c3) {
    quad(x, y, w, 0, 0, h, z, [&](float s, float t) {
        const float a = s * 2 - 1, b = t * 2 - 1;
        return a * a + b * b > 1 ? 0u : lerp(lerp(c0, c1, s), lerp(c2, c3, s), t);
    });
    return true;
}

bool C2D_DrawImage(C2D_Image img, const C2D_DrawParams* p, const C2D_ImageTint* tint) {
    auto it = gImages.find(img.tex);
    if (it == gImages.end()) return false;
    const Image& im = it->second;
    const float w = std::fabs(p->pos.w), h = std::fabs(p->pos.h), c = std::cos(p->angle), s = std::sin(p->angle);
    const float ox = p->pos.x - p->center.x * c + p->center.y * s, oy = p->pos.y - p->center.x * s - p->center.y * c;
    const auto& sub = *img.subtex;
    quad(ox, oy, w * c, w * s, -h * s, h * c, p->depth, [&](float a, float b) {
        if (p->pos.w < 0) a = 1 - a;
        if (p->pos.h < 0) b = 1 - b;
        u32 px = im.sample((sub.left + (sub.right - sub.left) * a) * im.w,
                           (1 - (sub.top + (sub.bottom - sub.top) * b)) * im.h);
        if (!tint) return px;
        const u32 k = tint->corners[0].color;
        u32 mixed = k;
        if (gTintMode == C2D_TintMult) {
            mixed = 0;
            for (int i = 0; i < 3; ++i) mixed |= ch(px, i) * ch(k, i) / 255 << (8 * i);
        }
        return (lerp(px, mixed, tint->corners[0].blend) & 0xFFFFFF) | ch(px, 3) * ch(k, 3) / 255 << 24;
    });
    return true;
}

// Textures the client paints itself (map and tab controls): decoded when they are flushed.
bool C3D_TexInitWithParams(C3D_Tex* tex, C3D_TexCube*, C3D_TexInitParams p) {
    *tex = {};
    tex->width = p.width;
    tex->height = p.height;
    tex->fmt = p.format;
    tex->size = u32(p.width) * p.height * 4;
    tex->data = std::calloc(1, tex->size);
    return p.format == GPU_RGBA8;
}
void C3D_TexFlush(C3D_Tex* tex) {
    const u8* bytes = static_cast<const u8*>(tex->data);
    gImages[tex] = decode(std::vector<u8>(bytes, bytes + tex->size), tex->width, tex->height, GPU_RGBA8);
}

C2D_Font C2D_FontLoad(const char* path) { return loadFont(path); }
void C2D_FontFree(C2D_Font) {}
void C2D_FontSetFilter(C2D_Font, GPU_TEXTURE_FILTER_PARAM, GPU_TEXTURE_FILTER_PARAM) {}

C2D_TextBuf C2D_TextBufNew(size_t) { return new C2D_TextBuf_s; }
void C2D_TextBufDelete(C2D_TextBuf b) { delete b; }
void C2D_TextBufClear(C2D_TextBuf b) { b->chars.clear(); }
size_t C2D_TextBufGetNumGlyphs(C2D_TextBuf b) { return b->chars.size(); }
void C2D_TextOptimize(const C2D_Text*) {}

const char* C2D_TextFontParse(C2D_Text* t, C2D_Font font, C2D_TextBuf buf, const char* str) {
    assert(font && "the shipped fonts must load");
    t->buf = buf;
    t->font = font;
    t->begin = buf->chars.size();
    buf->chars += str;
    t->end = buf->chars.size();
    t->lines = 0;
    t->width = 0;
    for (const auto& line : split(str)) {
        ++t->lines;
        t->width = std::max(t->width, lineWidth(*font, line));
    }
    return str + std::strlen(str);
}

void C2D_TextGetDimensions(const C2D_Text* t, float sx, float sy, float* w, float* h) {
    if (w) *w = sx * t->width;
    if (h) *h = std::ceil(sy * t->font->unit() * t->font->lineFeed) * t->lines;
}

void C2D_DrawText(const C2D_Text* t, u32 flags, float x, float y, float z, float sx, float sy, ...) {
    u32 color = 0xFF000000;
    float maxW = 0;
    va_list ap;
    va_start(ap, sy);
    if (flags & C2D_WithColor) color = va_arg(ap, u32);
    if (flags & C2D_WordWrap) maxW = float(va_arg(ap, double));
    va_end(ap);
    const std::string str = stringOf(t);
    if (str.find_first_not_of(" \n") == std::string::npos) return;
    const C2D_Font_s& f = *t->font;
    const auto lines = maxW > 0 ? wrapped(f, str, maxW / sx) : split(str);
    const float kx = sx * f.unit(), ky = sy * f.unit(), feed = std::ceil(ky * f.lineFeed);

    struct Glyph {
        const Image* sheet;
        float x, y, w, h, u, v, tw;
    };
    std::vector<Glyph> glyphs;
    float top = (flags & C2D_AtBaseline) ? y - f.baseline * ky : y;
    for (const auto& line : lines) {
        float pen = x;
        const float w = lineWidth(f, line) * sx;
        if (flags & C2D_AlignRight) pen -= w;
        else if ((flags & C2D_AlignMask) == C2D_AlignCenter) pen -= w / 2;
        for (unsigned char c : line) {
            const u16 g = f.glyph(c);
            const auto cw = f.width(g);
            const int per = f.cols * f.rows, cell = g % per;
            if (c != ' ')
                glyphs.push_back({&f.sheets.at(g / per), pen + cw.left * kx, top, cw.glyph * kx, f.cellH * ky,
                                  float(cell % f.cols * (f.cellW + 1) + 1), float(cell / f.cols * (f.cellH + 1) + 1),
                                  float(cw.glyph)});
            pen += cw.advance * kx;
        }
        top += feed;
    }
    auto coverage = [&](const Glyph& g, float s, float v) {
        return ch(g.sheet->sample(g.u + s * g.tw, g.v + v * f.cellH), 3);
    };

    // The ink box, then the pixels in it before this label covers them.
    host::Label label{str, x, y, 1e9f, 1e9f, -1e9f, -1e9f, sx, color, 0, 0, 0};
    const bool depth = gDepthOn;
    for (const Glyph& g : glyphs)
        for (int py = int(std::floor(g.y)); py < g.y + g.h; ++py)
            for (int px = int(std::floor(g.x)); px < g.x + g.w; ++px) {
                const float s = (px + 0.5f - g.x) / g.w, v = (py + 0.5f - g.y) / g.h;
                if (s < 0 || s >= 1 || v < 0 || v >= 1 || coverage(g, s, v) < 64) continue;
                label.left = std::min(label.left, float(px));
                label.right = std::max(label.right, px + 1.0f);
                label.top = std::min(label.top, float(py));
                label.bottom = std::max(label.bottom, py + 1.0f);
            }
    std::vector<std::pair<double, u32>> under;
    int total = 0, shown = 0;
    for (int py = int(label.top); py < label.bottom; ++py)
        for (int px = int(label.left); px < label.right; ++px) {
            ++total;
            if (px < 0 || py < 0 || px >= gW || py >= gH) continue;
            const size_t i = size_t(py) * gW + px;
            if (depth && z < gDepth[i]) continue;
            ++shown;
            under.emplace_back(host::contrast(blend(gPixels[i], color), gPixels[i]), gPixels[i]);
        }
    if (!under.empty()) {
        std::sort(under.begin(), under.end());
        label.ratio = under[under.size() / 10].first;
        label.under = under[under.size() / 10].second;
    }
    label.visible = total ? float(shown) / total : 0;
    gLabels.push_back(label);

    for (const Glyph& g : glyphs)
        quad(g.x, g.y, g.w, 0, 0, g.h, z, [&](float s, float v) {
            return (color & 0xFFFFFF) | coverage(g, s, v) * ch(color, 3) / 255 << 24;
        });
}

} // extern "C"
