#pragma once
// Draw submitted triangles into a small depth buffer with the PICA200's
// precision: uniforms and vertex arithmetic in 24-bit floats (16 mantissa
// bits), depth in 24-bit fixed point. Each pixel also keeps the exact distance
// of every surface, so a test can ask whether the right one won.
#include <citro3d.h>
#include <cstdio>
#include <vector>

struct Surface {
    unsigned draw;   // submission order
    double w;        // exact distance
    double dx, dy;   // exact 1/w slope per pixel
    unsigned depth;  // 24-bit, after the depth map
    float bias;
};

struct Submitted {
    const void* vertices;
    const u16* indices;
    u32 count;
    C3D_Mtx modelView;
    GpuDepth state;
};

constexpr int kWide = 300, kHigh = 180;
inline std::vector<Surface> surfaces[kWide * kHigh];
inline int winner[kWide * kHigh]; // index into surfaces, -1 for the clear colour
inline int shown[kWide * kHigh];  // draw that last wrote colour
inline unsigned depthBuffer[kWide * kHigh];
inline std::vector<Submitted> submitted;

void clearPicture() {
    submitted.clear();
    for (int i = 0; i < kWide * kHigh; ++i) {
        surfaces[i].clear();
        winner[i] = shown[i] = -1;
        depthBuffer[i] = 0;
    }
}

inline double f24(double v) {
    if (v == 0) return 0;
    int e;
    const double m = std::frexp(v, &e);
    return std::ldexp(std::nearbyint(m * 131072), e - 17);
}
struct Corner { double exact[4], gpu[4]; };
inline void transform(const C3D_Mtx& m, const double* in, double* out, bool gpu) {
    for (int r = 0; r < 4; ++r) {
        const double row[4] = {m.r[r].x, m.r[r].y, m.r[r].z, m.r[r].w};
        double sum = 0;
        for (int k = 0; k < 4; ++k) {
            const double term = gpu ? f24(f24(row[k]) * in[k]) : row[k] * in[k];
            sum = gpu ? f24(sum + term) : sum + term;
        }
        out[r] = sum;
    }
}

void C3D_DrawElements(int, u32 count, int, const u16* indices) {
    const auto* vertices = static_cast<const uint8_t*>(activeBuffers.data[0]);
    const unsigned draw = unsigned(submitted.size());
    submitted.push_back({vertices, indices, count, uploadedMatrix, gpuDepth});
    for (u32 i = 0; i + 2 < count; i += 3) {
        std::vector<Corner> poly;
        for (int c = 0; c < 3; ++c) {
            int16_t q[3];
            std::memcpy(q, vertices + 16 * indices[i + c], sizeof(q));
            const double in[4] = {double(q[0]), double(q[1]), double(q[2]), 1};
            Corner v;
            for (bool gpu : {false, true}) {
                double* out = gpu ? v.gpu : v.exact;
                transform(uploadedMatrix, in, out, gpu);
                if (gpuHasProjection) {
                    double eye[4];
                    std::memcpy(eye, out, sizeof(eye));
                    transform(gpuProjection, eye, out, gpu);
                }
            }
            poly.push_back(v);
        }
        // Clip at the near plane (z = -w).
        std::vector<Corner> in;
        in.swap(poly);
        for (size_t a = 0; a < in.size(); ++a) {
            const Corner &p = in[a], &q = in[(a + 1) % in.size()];
            const double dp = p.exact[2] + p.exact[3], dq = q.exact[2] + q.exact[3];
            if (dp >= 0) poly.push_back(p);
            if (dp * dq < 0) {
                const double t = dp / (dp - dq);
                Corner mid;
                for (int k = 0; k < 4; ++k) {
                    mid.exact[k] = p.exact[k] + (q.exact[k] - p.exact[k]) * t;
                    mid.gpu[k] = p.gpu[k] + (q.gpu[k] - p.gpu[k]) * t;
                }
                poly.push_back(mid);
            }
        }
        for (size_t f = 2; f < poly.size(); ++f) {
            const Corner* v[3] = {&poly[0], &poly[f - 1], &poly[f]};
            double x[3], y[3], inv[3], z[3];
            for (int c = 0; c < 3; ++c) {
                const double* p = v[c]->exact;
                // Undo the quarter turn: the framebuffer is sideways.
                x[c] = (-p[1] / p[3] * 0.5 + 0.5) * kWide;
                y[c] = (p[0] / p[3] * 0.5 + 0.5) * kHigh;
                inv[c] = 1 / p[3];
                z[c] = f24(v[c]->gpu[2] / v[c]->gpu[3]);
            }
            const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-9 || (gpuDepth.cull == GPU_CULL_BACK_CCW && area < 0)) continue;
            auto plane = [&](const double* s, double* gx, double* gy) {
                *gx = ((s[1] - s[0]) * (y[2] - y[0]) - (s[2] - s[0]) * (y[1] - y[0])) / area;
                *gy = ((s[2] - s[0]) * (x[1] - x[0]) - (s[1] - s[0]) * (x[2] - x[0])) / area;
            };
            double wx, wy, zx, zy;
            plane(inv, &wx, &wy);
            plane(z, &zx, &zy);
            auto span = [](const double* s, int limit, int* lo, int* hi) {
                const double a = std::fmin(s[0], std::fmin(s[1], s[2])), b = std::fmax(s[0], std::fmax(s[1], s[2]));
                *lo = a < 0 ? 0 : a > limit ? limit : int(a);
                *hi = b < 0 ? 0 : b > limit - 1 ? limit : int(b) + 1;
            };
            int x0, x1, y0, y1;
            span(x, kWide, &x0, &x1);
            span(y, kHigh, &y0, &y1);
            for (int py = y0; py < y1; ++py) for (int px = x0; px < x1; ++px) {
                const double cx = px + 0.5, cy = py + 0.5;
                bool inside = true;
                for (int c = 0; c < 3 && inside; ++c) {
                    const int d = (c + 1) % 3;
                    const double e = (x[d] - x[c]) * (cy - y[c]) - (y[d] - y[c]) * (cx - x[c]);
                    // A centre on the edge two neighbours share belongs to one of
                    // them on the GPU. Here it belongs to neither. Half a step of
                    // the PICA's 1/16 pixel vertex grid covers rounding slivers.
                    inside = (area > 0 ? e : -e) > std::hypot(x[d] - x[c], y[d] - y[c]) / 32;
                }
                if (!inside) continue;
                const double iw = inv[0] + wx * (cx - x[0]) + wy * (cy - y[0]);
                const double zw = z[0] + zx * (cx - x[0]) + zy * (cy - y[0]);
                double value = gpuDepth.scale * zw + gpuDepth.offset;
                value = value < 0 ? 0 : value > 1 ? 1 : value;
                const unsigned depth = unsigned(value * 16777215.0);
                const int at = py * kWide + px;
                assert(gpuDepth.test && (gpuDepth.func == GPU_GREATER || gpuDepth.func == GPU_ALWAYS));
                const bool pass = gpuDepth.func == GPU_ALWAYS || depth > depthBuffer[at];
                if (gpuDepth.mask == GPU_WRITE_ALL) {
                    surfaces[at].push_back({draw, 1 / iw, wx, wy, depth, gpuDepth.offset});
                    if (pass) {
                        depthBuffer[at] = depth;
                        winner[at] = int(surfaces[at].size()) - 1;
                    }
                }
                if (pass) shown[at] = int(draw);
            }
        }
    }
}

// The plane's unit normal in view space: 1/w is linear over the picture.
inline void normal(const Surface& s, int at, double out[3]) {
    const double x = (at % kWide + 0.5 - kWide * 0.5), y = (at / kWide + 0.5 - kHigh * 0.5);
    out[0] = s.dx * kWide * 0.5 / lensWide;
    out[1] = s.dy * kHigh * 0.5 / lensHigh;
    out[2] = 1 / s.w - s.dx * x - s.dy * y;
    const double length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    for (int k = 0; k < 3; ++k) out[k] /= length;
}

// Pixels where two parallel surfaces of different draws lie within a quarter
// unit, and how many of those cannot tell them apart or show the farther one.
// Walls that cross at an angle meet in one fixed line and are not counted.
struct Contest { unsigned pixels = 0, lost = 0; double closest = 1e30; };
inline void contest(Contest& out) {
    for (int at = 0; at < kWide * kHigh; ++at) {
        if (winner[at] < 0) continue;
        const Surface& top = surfaces[at][size_t(winner[at])];
        for (const Surface& s : surfaces[at]) {
            if (s.draw == top.draw) continue;
            const double gap = s.w - top.w; // positive: the winner is nearer
            if (std::fabs(gap) > 0.25) continue;
            double a[3], b[3];
            normal(top, at, a);
            normal(s, at, b);
            if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] < 0.9998) continue; // about one degree
            ++out.pixels;
            if (std::fabs(gap) < out.closest) out.closest = std::fabs(gap);
            // A decal on a higher layer wins by its bias.
            if (top.bias > s.bias) continue;
            if (gap < 0.015) ++out.lost;
        }
    }
}
