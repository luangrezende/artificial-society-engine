#pragma once

// Vector maths and flat-shaded mesh building shared by the 3D map and the building composer.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace ase::viewer::geom {


struct V3 {
    float x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline V3 normalize(V3 a) {
    const float l = std::sqrt(dot(a, a));
    return l > 0 ? a * (1.0f / l) : V3{0, 1, 0};
}
inline V3 lerp(V3 a, V3 b, float t) { return a + (b - a) * t; }

struct M4 {
    std::array<float, 16> m{};  // column-major
    static M4 identity() {
        M4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
        return r;
    }
    float& at(int row, int col) { return m[static_cast<std::size_t>(col * 4 + row)]; }
    float at(int row, int col) const { return m[static_cast<std::size_t>(col * 4 + row)]; }
};

inline M4 operator*(const M4& a, const M4& b) {
    M4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a.at(row, k) * b.at(k, c);
            r.at(row, c) = s;
        }
    return r;
}

inline std::array<float, 4> apply(const M4& a, V3 p) {
    std::array<float, 4> r{};
    for (int row = 0; row < 4; ++row) r[static_cast<std::size_t>(row)] = a.at(row, 0) * p.x + a.at(row, 1) * p.y + a.at(row, 2) * p.z + a.at(row, 3);
    return r;
}

inline M4 ortho(float l, float r, float b, float t, float n, float f) {
    M4 o = M4::identity();
    o.at(0, 0) = 2 / (r - l);
    o.at(1, 1) = 2 / (t - b);
    o.at(2, 2) = -2 / (f - n);
    o.at(0, 3) = -(r + l) / (r - l);
    o.at(1, 3) = -(t + b) / (t - b);
    o.at(2, 3) = -(f + n) / (f - n);
    return o;
}

inline M4 look_at_matrix(V3 eye, V3 target, V3 up) {
    const V3 f = normalize(target - eye), s = normalize(cross(f, up)), u = cross(s, f);
    M4 v = M4::identity();
    v.at(0, 0) = s.x, v.at(0, 1) = s.y, v.at(0, 2) = s.z;
    v.at(1, 0) = u.x, v.at(1, 1) = u.y, v.at(1, 2) = u.z;
    v.at(2, 0) = -f.x, v.at(2, 1) = -f.y, v.at(2, 2) = -f.z;
    v.at(0, 3) = -dot(s, eye);
    v.at(1, 3) = -dot(u, eye);
    v.at(2, 3) = dot(f, eye);
    return v;
}

// Translation, rotation about the vertical axis, then a (possibly non-uniform) scale.
inline M4 place(V3 at, float yaw, V3 scale) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    M4 r = M4::identity();
    r.at(0, 0) = c * scale.x, r.at(0, 2) = s * scale.z;
    r.at(1, 1) = scale.y;
    r.at(2, 0) = -s * scale.x, r.at(2, 2) = c * scale.z;
    r.at(0, 3) = at.x, r.at(1, 3) = at.y, r.at(2, 3) = at.z;
    return r;
}

inline M4 translate(V3 t) {
    M4 r = M4::identity();
    r.at(0, 3) = t.x, r.at(1, 3) = t.y, r.at(2, 3) = t.z;
    return r;
}

// Rotation about the x axis; a negative angle swings a hanging limb forward (+z).
inline M4 rot_x(float a) {
    const float c = std::cos(a), s = std::sin(a);
    M4 r = M4::identity();
    r.at(1, 1) = c, r.at(1, 2) = -s;
    r.at(2, 1) = s, r.at(2, 2) = c;
    return r;
}

inline M4 scaled(float k) {
    M4 r = M4::identity();
    r.at(0, 0) = r.at(1, 1) = r.at(2, 2) = k;
    return r;
}

inline float hash(int x, int y, int salt = 0) {
    const double n = std::sin(x * 127.1 + y * 311.7 + salt * 74.7) * 43758.5453;
    return static_cast<float>(n - std::floor(n));
}

// Smooth value noise in [-1, 1], enough for gentle height and meadow patches.
inline float noise(float x, float y, int salt) {
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
    const float u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    const float a = hash(ix, iy, salt), b = hash(ix + 1, iy, salt), c = hash(ix, iy + 1, salt), d = hash(ix + 1, iy + 1, salt);
    return (a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v) * 2 - 1;
}

struct Rgb {
    float r = 1, g = 1, b = 1;
};
inline Rgb rgb(std::uint32_t h) {
    return {static_cast<float>((h >> 16) & 0xFF) / 255.0f, static_cast<float>((h >> 8) & 0xFF) / 255.0f, static_cast<float>(h & 0xFF) / 255.0f};
}
inline Rgb mix(Rgb a, Rgb b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
inline float to_linear(float c) { return std::pow(c, 2.2f); }
inline Rgb linear(Rgb c) { return {to_linear(c.r), to_linear(c.g), to_linear(c.b)}; }


struct Vtx {
    float p[3];
    float n[3];
    std::uint8_t c[4];
};
static_assert(sizeof(Vtx) == 28);

struct Inst {
    std::array<float, 16> m;
    float tint[4];  // linear colour multiplier; alpha = how much ground contact darkening applies
};

inline void tri(std::vector<Vtx>& out, V3 a, V3 b, V3 c, Rgb col, bool up_facing = false) {
    V3 n = normalize(cross(b - a, c - a));
    if (up_facing && n.y < 0) n = n * -1.0f;
    const std::uint8_t r = static_cast<std::uint8_t>(std::clamp(col.r, 0.0f, 1.0f) * 255.0f + 0.5f);
    const std::uint8_t g = static_cast<std::uint8_t>(std::clamp(col.g, 0.0f, 1.0f) * 255.0f + 0.5f);
    const std::uint8_t bl = static_cast<std::uint8_t>(std::clamp(col.b, 0.0f, 1.0f) * 255.0f + 0.5f);
    for (const V3& p : {a, b, c}) out.push_back(Vtx{{p.x, p.y, p.z}, {n.x, n.y, n.z}, {r, g, bl, 255}});
}

inline std::array<std::uint8_t, 4> rgba8(Rgb c) {
    auto u8 = [](float v) { return static_cast<std::uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return {u8(c.r), u8(c.g), u8(c.b), 255};
}

inline void tri_shaded(std::vector<Vtx>& out, V3 a, V3 b, V3 c, Rgb ca, Rgb cb, Rgb cc) {
    V3 n = normalize(cross(b - a, c - a));
    if (n.y < 0) n = n * -1.0f;
    const V3 p[3] = {a, b, c};
    const Rgb col[3] = {ca, cb, cc};
    for (int i = 0; i < 3; ++i) {
        const auto k = rgba8(col[i]);
        out.push_back(Vtx{{p[i].x, p[i].y, p[i].z}, {n.x, n.y, n.z}, {k[0], k[1], k[2], k[3]}});
    }
}

inline void quad(std::vector<Vtx>& out, V3 a, V3 b, V3 c, V3 d, Rgb col) {
    tri(out, a, b, c, col);
    tri(out, a, c, d, col);
}

inline void box(std::vector<Vtx>& out, V3 lo, V3 hi, Rgb col) {
    const V3 p[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z},
                     {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    quad(out, p[4], p[7], p[6], p[5], col);
    quad(out, p[0], p[1], p[2], p[3], col);
    quad(out, p[0], p[4], p[5], p[1], col);
    quad(out, p[2], p[6], p[7], p[3], col);
    quad(out, p[1], p[5], p[6], p[2], col);
    quad(out, p[3], p[7], p[4], p[0], col);
}

// Gable roof along x: a triangular prism from x0 to x1, eaves at y0 and z = +-half_depth, ridge at y1.
inline void roof(std::vector<Vtx>& out, float x0, float x1, float y0, float y1, float half_depth, Rgb col) {
    const V3 a{x0, y0, -half_depth}, b{x0, y0, half_depth}, r0{x0, y1, 0}, c{x1, y0, -half_depth}, d{x1, y0, half_depth}, r1{x1, y1, 0};
    quad(out, a, r0, r1, c, col);
    quad(out, b, d, r1, r0, col);
    tri(out, a, b, r0, col);
    tri(out, c, r1, d, col);
}

inline void cylinder(std::vector<Vtx>& out, V3 base, float r0, float r1, float h, int segs, Rgb col, bool caps = true) {
    for (int i = 0; i < segs; ++i) {
        const float a0 = static_cast<float>(i) / static_cast<float>(segs) * 2 * std::numbers::pi_v<float>;
        const float a1 = static_cast<float>(i + 1) / static_cast<float>(segs) * 2 * std::numbers::pi_v<float>;
        const V3 b0 = base + V3{std::cos(a0) * r0, 0, std::sin(a0) * r0}, b1 = base + V3{std::cos(a1) * r0, 0, std::sin(a1) * r0};
        const V3 t0 = base + V3{std::cos(a0) * r1, h, std::sin(a0) * r1}, t1 = base + V3{std::cos(a1) * r1, h, std::sin(a1) * r1};
        quad(out, b0, t0, t1, b1, col);
        if (caps) {
            tri(out, base + V3{0, h, 0}, t1, t0, col);
            tri(out, base, b0, b1, col);
        }
    }
}

// `drawn` < `rings` leaves the bottom open: a dome.
inline void sphere(std::vector<Vtx>& out, V3 c, float r, int segs, int rings, Rgb col, int drawn = -1) {
    auto at = [&](int ring, int seg) {
        const float phi = std::numbers::pi_v<float> * static_cast<float>(ring) / static_cast<float>(rings);
        const float th = 2 * std::numbers::pi_v<float> * static_cast<float>(seg) / static_cast<float>(segs);
        return c + V3{std::sin(phi) * std::cos(th) * r, std::cos(phi) * r, std::sin(phi) * std::sin(th) * r};
    };
    for (int ring = 0; ring < (drawn < 0 ? rings : drawn); ++ring)
        for (int s = 0; s < segs; ++s) {
            const V3 a = at(ring, s), b = at(ring, s + 1), d = at(ring + 1, s), e = at(ring + 1, s + 1);
            if (ring > 0) tri(out, a, b, e, col);
            if (ring < rings - 1) tri(out, a, e, d, col);
        }
}

}  // namespace ase::viewer::geom
