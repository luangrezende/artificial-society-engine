#include "trees.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace ase::viewer {

namespace {

using namespace geom;

float rnd(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(s >> 8) / 16777216.0f;
}

// A lumpy ball: a low sphere whose vertices are pushed in and out, darker toward the canopy's core.
void cluster(std::vector<Vtx>& v, V3 c, V3 r, Rgb col, std::uint32_t& seed, V3 core, float core_r) {
    constexpr int segs = 7, rings = 5;
    std::array<std::array<V3, segs + 1>, rings + 1> p{};
    std::array<float, segs> bump{};
    for (auto& b : bump) b = 0.82f + 0.36f * rnd(seed);
    for (int i = 0; i <= rings; ++i)
        for (int j = 0; j <= segs; ++j) {
            const float phi = std::numbers::pi_v<float> * static_cast<float>(i) / rings;
            const float th = 2 * std::numbers::pi_v<float> * static_cast<float>(j) / segs;
            const float k = (i == 0 || i == rings) ? 1.0f : bump[static_cast<std::size_t>(j % segs)] * (0.9f + 0.2f * rnd(seed));
            p[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] = c + V3{std::sin(phi) * std::cos(th) * r.x * k, std::cos(phi) * r.y * k, std::sin(phi) * std::sin(th) * r.z * k};
        }
    for (int i = 0; i <= rings; ++i) p[static_cast<std::size_t>(i)][segs] = p[static_cast<std::size_t>(i)][0];
    auto shade = [&](V3 a) {
        const V3 d = a - core;
        const float out = std::clamp(std::sqrt(dot(d, d)) / core_r, 0.0f, 1.0f);
        const float k = 0.55f + 0.45f * out * std::clamp(0.6f + (a.y - core.y) / (core_r * 1.5f), 0.0f, 1.0f);
        return Rgb{col.r * k, col.g * k, col.b * k};
    };
    for (int i = 0; i < rings; ++i)
        for (int j = 0; j < segs; ++j) {
            const V3 a = p[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)], b = p[static_cast<std::size_t>(i)][static_cast<std::size_t>(j + 1)];
            const V3 d = p[static_cast<std::size_t>(i + 1)][static_cast<std::size_t>(j)], e = p[static_cast<std::size_t>(i + 1)][static_cast<std::size_t>(j + 1)];
            const V3 m = (a + b + d + e) * 0.25f;
            const Rgb s = shade(m);
            if (i > 0) tri(v, a, b, e, s);
            if (i < rings - 1) tri(v, a, e, d, s);
        }
}

void trunk(std::vector<Vtx>& v, float r0, float r1, float h, Rgb bark) {
    cylinder(v, {0, -0.05f, 0}, r0, r1, h + 0.05f, 6, bark, false);
}

}  // namespace

std::vector<Vtx> compose_tree(TreeShape shape, std::uint32_t variant) {
    std::vector<Vtx> v;
    std::uint32_t seed = variant * 2654435761u + static_cast<std::uint32_t>(shape) * 97u + 11u;
    static constexpr std::array<std::uint32_t, 5> greens = {0x4C5E2F, 0x55663A, 0x3F5230, 0x5E6B35, 0x4A5A36};
    const Rgb leaf = rgb(greens[(variant + static_cast<std::uint32_t>(shape)) % greens.size()]);
    const Rgb bark = rgb(0x4A3D31);
    auto jitter = [&](Rgb c) {
        const float k = 0.85f + 0.3f * rnd(seed);
        return Rgb{c.r * k, c.g * k * (0.97f + 0.06f * rnd(seed)), c.b * k};
    };
    switch (shape) {
        case TreeShape::Broadleaf: {
            trunk(v, 0.045f, 0.03f, 0.5f, bark);
            const V3 core{0, 0.62f, 0};
            const int n = 6 + static_cast<int>(rnd(seed) * 3);
            cluster(v, core, {0.3f, 0.25f, 0.3f}, jitter(leaf), seed, core, 0.42f);
            for (int i = 0; i < n; ++i) {
                const float a = 2 * std::numbers::pi_v<float> * (static_cast<float>(i) + rnd(seed) * 0.6f) / static_cast<float>(n);
                const float rr = 0.2f + 0.1f * rnd(seed), y = 0.55f + 0.28f * rnd(seed);
                const V3 c{std::cos(a) * rr, y, std::sin(a) * rr};
                const float s = 0.15f + 0.08f * rnd(seed);
                cluster(v, c, {s, s * 0.85f, s}, jitter(leaf), seed, core, 0.42f);
            }
            cluster(v, {0.02f, 0.86f, -0.02f}, {0.18f, 0.14f, 0.18f}, jitter(leaf), seed, core, 0.42f);
            break;
        }
        case TreeShape::Tall: {
            trunk(v, 0.035f, 0.022f, 0.55f, bark);
            const V3 core{0, 0.62f, 0};
            for (int i = 0; i < 7; ++i) {
                const float a = 2.4f * static_cast<float>(i) + rnd(seed);
                const float y = 0.35f + 0.08f * static_cast<float>(i);
                const float rr = 0.11f * (1.0f - static_cast<float>(i) / 9.0f);
                const float s = 0.17f - 0.012f * static_cast<float>(i);
                cluster(v, {std::cos(a) * rr, y, std::sin(a) * rr}, {s, s * 1.2f, s}, jitter(leaf), seed, core, 0.32f);
            }
            break;
        }
        case TreeShape::Conifer: {
            trunk(v, 0.03f, 0.02f, 0.25f, bark);
            const Rgb needle = mix(leaf, rgb(0x2E3F2C), 0.55f);
            for (int i = 0; i < 5; ++i) {
                const float y = 0.12f + 0.17f * static_cast<float>(i);
                const float r = 0.3f * (1.0f - static_cast<float>(i) / 5.5f);
                std::vector<Vtx> tier;
                const int segs = 9;
                const float top = y + 0.32f;
                for (int s = 0; s < segs; ++s) {
                    const float a0 = 2 * std::numbers::pi_v<float> * static_cast<float>(s) / segs, a1 = 2 * std::numbers::pi_v<float> * static_cast<float>(s + 1) / segs;
                    const float k0 = 0.85f + 0.3f * rnd(seed), k1 = 0.85f + 0.3f * rnd(seed);
                    const V3 b0{std::cos(a0) * r * k0, y - 0.04f * rnd(seed), std::sin(a0) * r * k0}, b1{std::cos(a1) * r * k1, y - 0.04f * rnd(seed), std::sin(a1) * r * k1};
                    const Rgb c = jitter(needle);
                    tri(v, b0, V3{0, top, 0}, b1, c);
                    tri(v, b0, b1, V3{0, y + 0.05f, 0}, Rgb{c.r * 0.55f, c.g * 0.55f, c.b * 0.55f});
                }
            }
            break;
        }
        case TreeShape::Bush: {
            const V3 core{0, 0.35f, 0};
            const int n = 4 + static_cast<int>(rnd(seed) * 3);
            for (int i = 0; i < n; ++i) {
                const float a = 2 * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n) + rnd(seed);
                const float rr = 0.22f * rnd(seed);
                const float s = 0.3f + 0.12f * rnd(seed);
                cluster(v, {std::cos(a) * rr, 0.3f + 0.15f * rnd(seed), std::sin(a) * rr}, {s, s * 0.8f, s}, jitter(leaf), seed, core, 0.45f);
            }
            break;
        }
    }
    return v;
}

}  // namespace ase::viewer
