#include "houses.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "scene3d_shaders.hpp"

namespace ase::viewer {

namespace {

using namespace geom;
namespace mat = shaders;

enum class Walls { Planks, HalfTimber, Masonry, Brick };
enum class Roof { Shingle, Slate, Tile, Flat };

struct Shape {
    float x0, x1, z0, z1;
    int floors;
    float storey, plinth, pitch;
    bool ridge_x;
    float door_w = 1.0f;
};

Shape shape_of(std::string_view kind, int flats) {
    if (kind == "house_small") return {-2.2f, 2.2f, -2.6f, 2.4f, 1, 2.6f, 0.3f, 30.0f, false};
    if (kind == "townhouse") return {-3.0f, 3.0f, -3.0f, 2.4f, 2, 2.8f, 0.3f, 32.0f, true};
    if (kind == "apartment") return {-4.4f, 4.4f, -3.6f, 3.0f, 1 + (std::max(flats, 1) + 1) / 2, 2.9f, 0.35f, 0.0f, true, 1.4f};
    if (kind == "storehouse") return {-3.6f, 3.6f, -2.6f, 2.6f, 1, 3.4f, 0.35f, 35.0f, true, 2.4f};
    return {-3.4f, 3.4f, -2.8f, 2.6f, 1, 2.7f, 0.45f, 38.0f, true};
}

struct Facade {
    V3 origin, u, n;
    float length;
};

class Kit {
public:
    std::vector<Vtx> v;

    void box(V3 lo, V3 hi, Rgb col, int code) {
        const std::size_t from = v.size();
        geom::box(v, lo, hi, col);
        mark(from, code);
    }
    void quad(V3 a, V3 b, V3 c, V3 d, Rgb col, int code, bool flip = false) {
        const std::size_t from = v.size();
        if (flip) geom::quad(v, a, d, c, b, col);
        else geom::quad(v, a, b, c, d, col);
        mark(from, code);
    }
    void tri(V3 a, V3 b, V3 c, Rgb col, int code, bool flip = false) {
        const std::size_t from = v.size();
        if (flip) geom::tri(v, a, c, b, col);
        else geom::tri(v, a, b, c, col);
        mark(from, code);
    }
    // A box on a facade: `s` along it, `y` up, `d` out from the wall plane.
    void on(const Facade& f, float s0, float s1, float y0, float y1, float d0, float d1, Rgb col, int code) {
        const V3 a = f.origin + f.u * s0 + f.n * d0, b = f.origin + f.u * s1 + f.n * d1;
        box({std::min(a.x, b.x), y0, std::min(a.z, b.z)}, {std::max(a.x, b.x), y1, std::max(a.z, b.z)}, col, code);
    }
    // A flat strip in front of a facade from (s0, y0) to (s1, y1), `width` along the facade: a timber brace.
    void brace(const Facade& f, float s0, float y0, float s1, float y1, float width, float d, Rgb col) {
        auto at = [&](float s, float y) { return f.origin + f.u * s + f.n * d + V3{0, y, 0}; };
        quad(at(s0, y0), at(s0 + width, y0), at(s1 + width, y1), at(s1, y1), col, mat::Timber);
    }

private:
    void mark(std::size_t from, int code) {
        for (std::size_t i = from; i < v.size(); ++i) v[i].c[3] = static_cast<std::uint8_t>(code);
    }
};

struct Palette {
    Rgb wall, trim, beam, plinth, roof, door, shutter;
    int wall_code, roof_code, plinth_code;
};

template <std::size_t N>
Rgb pick(const std::array<std::uint32_t, N>& c, std::uint32_t k) {
    return rgb(c[k % N]);
}

Palette palette_of(Walls walls, Roof roof, std::uint32_t k) {
    static constexpr std::array<std::uint32_t, 3> brick = {0x8E4E36, 0x9A5C40, 0x7E4733};
    static constexpr std::array<std::uint32_t, 6> plaster = {0xD8D1C2, 0xC8A76E, 0xA9B6B5, 0xC49A86, 0xA9AD8E, 0xE0D6BE};
    static constexpr std::array<std::uint32_t, 3> planks = {0x7A5C40, 0x6A5039, 0x7F766A};
    static constexpr std::array<std::uint32_t, 2> stone = {0x9A948A, 0x8C857A};
    static constexpr std::array<std::uint32_t, 4> shutter = {0x4F6B5A, 0x4E6274, 0x7A4A38, 0x5C5248};
    static constexpr std::array<std::uint32_t, 3> door = {0x4A3426, 0x3E5A55, 0x5B3A2E};
    Palette p{};
    p.beam = rgb(0x3F3026);
    p.plinth = pick(stone, k >> 3);
    p.plinth_code = mat::Masonry;
    p.door = pick(door, k >> 4);
    p.shutter = pick(shutter, k >> 5);
    p.trim = rgb(0xE2DCCF);
    switch (walls) {
        case Walls::Planks:
            p.wall = pick(planks, k);
            p.wall_code = mat::Timber;
            p.trim = rgb(0xCFC6B4);
            break;
        case Walls::HalfTimber:
            p.wall = pick(plaster, k >> 1);
            p.wall_code = mat::Plaster;
            break;
        case Walls::Masonry:
            p.wall = pick(stone, k);
            p.wall_code = mat::Masonry;
            break;
        case Walls::Brick:
            // Every other brick building is rendered and painted over the brick.
            p.wall = (k & 1) ? pick(plaster, k >> 1) : pick(brick, k >> 1);
            p.wall_code = (k & 1) ? mat::Plaster : mat::Brick;
            p.plinth = rgb(0x8F8B84);
            p.plinth_code = mat::Concrete;
            break;
    }
    switch (roof) {
        case Roof::Shingle: p.roof = (k & 4) ? rgb(0x5B4E44) : rgb(0x4F4740); p.roof_code = mat::Timber; break;
        case Roof::Slate: p.roof = rgb(0x4E5458); p.roof_code = mat::Slate; break;
        case Roof::Tile: p.roof = (k & 4) ? rgb(0x9C4F34) : rgb(0xA8603E); p.roof_code = mat::RoofTile; break;
        case Roof::Flat: p.roof = rgb(0xA19C93); p.roof_code = mat::Concrete; break;
    }
    return p;
}

// Places window positions evenly on a facade, keeping clear of a door at `door_s` (negative for none).
std::vector<float> openings(float length, float spacing, float door_s, float door_w) {
    std::vector<float> out;
    const int n = std::max(1, static_cast<int>((length - 0.6f) / spacing));
    for (int i = 0; i < n; ++i) {
        const float s = length * (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
        if (door_s >= 0 && std::abs(s - door_s) < door_w * 0.5f + 0.85f) continue;
        out.push_back(s);
    }
    return out;
}

}  // namespace

bool composed_kind(std::string_view kind) {
    return kind == "house" || kind == "house_small" || kind == "townhouse" || kind == "apartment" || kind == "storehouse";
}

ComposedBuilding compose_building(std::string_view kind, const BuildingRecipe& r, std::uint32_t variant) {
    const std::uint32_t k = variant * 2654435761u >> 7;
    const Walls walls = r.brick > 0 ? Walls::Brick : r.stone > r.wood ? Walls::Masonry : r.wood > 2 * r.stone ? Walls::Planks : Walls::HalfTimber;
    const Shape sh = shape_of(kind, r.flats);
    const Roof roof = sh.pitch <= 0 ? Roof::Flat : r.brick > 0 ? Roof::Tile : r.stone > r.wood ? Roof::Slate : Roof::Shingle;
    const Palette p = palette_of(walls, roof, k);
    const bool exposed_frame = walls == Walls::HalfTimber && (k & 2) == 0;
    const bool shutters = (walls == Walls::Planks || walls == Walls::HalfTimber) && (k & 8) == 0;
    const bool storage = kind == "storehouse";

    Kit kit;
    const float x0 = sh.x0, x1 = sh.x1, z0 = sh.z0, z1 = sh.z1;
    const float top = static_cast<float>(sh.floors) * sh.storey + sh.plinth;
    kit.box({x0, 0.0f, z0}, {x1, top, z1}, p.wall, p.wall_code);
    kit.box({x0 - 0.08f, -0.6f, z0 - 0.08f}, {x1 + 0.08f, sh.plinth, z1 + 0.08f}, p.plinth, p.plinth_code);

    const std::array<Facade, 4> faces = {Facade{{x0, 0, z1}, {1, 0, 0}, {0, 0, 1}, x1 - x0}, Facade{{x1, 0, z0}, {-1, 0, 0}, {0, 0, -1}, x1 - x0},
                                         Facade{{x0, 0, z0}, {0, 0, 1}, {-1, 0, 0}, z1 - z0}, Facade{{x1, 0, z1}, {0, 0, -1}, {1, 0, 0}, z1 - z0}};
    const float door_s = (faces[0].length) * (kind == "house" || kind == "townhouse" ? 0.32f + 0.36f * static_cast<float>((k >> 9) & 1) : 0.5f);
    const Rgb glass = rgb(0x1E2428), frame_col = walls == Walls::Planks ? rgb(0xD9D2C3) : p.trim;
    const float win_w = walls == Walls::Brick ? 1.25f : 0.9f, win_h = walls == Walls::Brick ? 1.45f : 1.25f;
    const float spacing = storage ? 2.6f : walls == Walls::Brick ? 2.2f : 1.9f;

    for (std::size_t fi = 0; fi < faces.size(); ++fi) {
        const Facade& f = faces[fi];
        const bool front = fi == 0;
        if (exposed_frame) {
            for (int fl = 0; fl <= sh.floors; ++fl) {
                const float y = sh.plinth + static_cast<float>(fl) * sh.storey;
                kit.on(f, 0, f.length, std::max(y - 0.16f, sh.plinth), y + (fl == 0 ? 0.16f : 0.0f), 0, 0.04f, p.beam, mat::Timber);
            }
            kit.on(f, 0, 0.18f, sh.plinth, top, 0, 0.045f, p.beam, mat::Timber);
            kit.on(f, f.length - 0.18f, f.length, sh.plinth, top, 0, 0.045f, p.beam, mat::Timber);
        }
        for (int fl = 0; fl < sh.floors; ++fl) {
            const float yb = sh.plinth + static_cast<float>(fl) * sh.storey;
            const bool door_here = front && fl == 0;
            if (walls == Walls::Brick && fl > 0) kit.on(f, -0.04f, f.length + 0.04f, yb - 0.1f, yb + 0.06f, 0, 0.06f, rgb(0x9B968D), mat::Concrete);
            const auto at = openings(f.length, spacing, door_here ? door_s : -1.0f, sh.door_w);
            const bool balcony_row = kind == "apartment" && front && fl > 0;
            for (std::size_t wi = 0; wi < at.size(); ++wi) {
                const float s = at[wi];
                const bool balcony = balcony_row && wi % 2 == 0;
                const float w = storage ? 0.7f : win_w;
                const float y0 = balcony ? yb + 0.12f : yb + (storage ? 2.0f : 0.85f), y1 = balcony ? yb + 2.25f : std::min(y0 + (storage ? 0.6f : win_h), yb + sh.storey - 0.3f);
                kit.on(f, s - w * 0.5f, s + w * 0.5f, y0, y1, -0.02f, 0.03f, glass, mat::Glass);
                kit.on(f, s - w * 0.5f - 0.07f, s - w * 0.5f, y0, y1, 0, 0.07f, frame_col, mat::Plain);
                kit.on(f, s + w * 0.5f, s + w * 0.5f + 0.07f, y0, y1, 0, 0.07f, frame_col, mat::Plain);
                kit.on(f, s - w * 0.5f - 0.07f, s + w * 0.5f + 0.07f, y1, y1 + 0.08f, 0, 0.07f, frame_col, mat::Plain);
                if (!balcony) kit.on(f, s - w * 0.5f - 0.12f, s + w * 0.5f + 0.12f, y0 - 0.07f, y0, 0, 0.14f, walls == Walls::Brick ? rgb(0x9B968D) : frame_col, mat::Plain);
                if (w > 1.0f) kit.on(f, s - 0.03f, s + 0.03f, y0, y1, 0, 0.05f, frame_col, mat::Plain);
                if (walls == Walls::Brick && p.wall_code == mat::Brick) kit.on(f, s - w * 0.5f - 0.15f, s + w * 0.5f + 0.15f, y1 + 0.08f, y1 + 0.26f, 0, 0.02f, mix(p.wall, rgb(0x5A3426), 0.3f), mat::Brick);
                if (shutters && !storage) {
                    kit.on(f, s - w * 0.5f - 0.07f - w * 0.5f, s - w * 0.5f - 0.07f, y0, y1, 0, 0.05f, p.shutter, mat::Timber);
                    kit.on(f, s + w * 0.5f + 0.07f, s + w * 0.5f + 0.07f + w * 0.5f, y0, y1, 0, 0.05f, p.shutter, mat::Timber);
                }
                if (exposed_frame) {
                    kit.on(f, s - w * 0.5f - 0.26f, s - w * 0.5f - 0.1f, yb, yb + sh.storey, 0, 0.04f, p.beam, mat::Timber);
                    kit.on(f, s + w * 0.5f + 0.1f, s + w * 0.5f + 0.26f, yb, yb + sh.storey, 0, 0.04f, p.beam, mat::Timber);
                }
                if (balcony) {
                    kit.on(f, s - 1.35f, s + 1.35f, yb - 0.06f, yb + 0.1f, 0, 1.05f, rgb(0xA39E95), mat::Concrete);
                    kit.on(f, s - 1.35f, s + 1.35f, yb + 0.1f, yb + 1.0f, 0.98f, 1.03f, rgb(0x3A3D40), mat::Metal);
                    kit.on(f, s - 1.35f, s - 1.3f, yb + 0.1f, yb + 1.0f, 0.05f, 1.03f, rgb(0x3A3D40), mat::Metal);
                    kit.on(f, s + 1.3f, s + 1.35f, yb + 0.1f, yb + 1.0f, 0.05f, 1.03f, rgb(0x3A3D40), mat::Metal);
                }
            }
            if (exposed_frame && f.length > 3.0f) {
                const float yt = yb + sh.storey - 0.16f, y0 = yb + 0.16f;
                kit.brace(f, 0.18f, y0, 0.9f, yt, 0.15f, 0.03f, p.beam);
                kit.brace(f, f.length - 0.33f, y0, f.length - 1.05f, yt, 0.15f, 0.03f, p.beam);
            }
            if (door_here) {
                const float dw = sh.door_w, dh = storage ? 2.7f : 2.15f;
                const float y0 = sh.plinth;
                kit.on(f, door_s - dw * 0.5f, door_s + dw * 0.5f, y0, y0 + dh, -0.02f, 0.04f, p.door, mat::Timber);
                kit.on(f, door_s - dw * 0.5f - 0.08f, door_s - dw * 0.5f, y0, y0 + dh + 0.08f, 0, 0.08f, frame_col, mat::Plain);
                kit.on(f, door_s + dw * 0.5f, door_s + dw * 0.5f + 0.08f, y0, y0 + dh + 0.08f, 0, 0.08f, frame_col, mat::Plain);
                kit.on(f, door_s - dw * 0.5f - 0.08f, door_s + dw * 0.5f + 0.08f, y0 + dh, y0 + dh + 0.1f, 0, 0.08f, frame_col, mat::Plain);
                if (storage) kit.on(f, door_s - 0.03f, door_s + 0.03f, y0, y0 + dh, 0, 0.06f, p.beam, mat::Timber);
                kit.on(f, door_s - dw * 0.5f - 0.35f, door_s + dw * 0.5f + 0.35f, -0.3f, sh.plinth * 0.5f, 0, 0.55f, p.plinth, p.plinth_code);
                if (kind == "apartment") kit.on(f, door_s - 1.3f, door_s + 1.3f, y0 + 2.6f, y0 + 2.78f, 0, 1.4f, rgb(0xA39E95), mat::Concrete);
            }
        }
    }

    const float ov = 0.42f;
    if (roof == Roof::Flat) {
        kit.box({x0 - 0.12f, top, z0 - 0.12f}, {x1 + 0.12f, top + 0.22f, z1 + 0.12f}, p.roof, p.roof_code);
        const float pt = top + 0.22f, ph = pt + 0.75f, t = 0.22f;
        kit.box({x0 - 0.12f, pt, z0 - 0.12f}, {x1 + 0.12f, ph, z0 - 0.12f + t}, p.roof, p.roof_code);
        kit.box({x0 - 0.12f, pt, z1 + 0.12f - t}, {x1 + 0.12f, ph, z1 + 0.12f}, p.roof, p.roof_code);
        kit.box({x0 - 0.12f, pt, z0 - 0.12f}, {x0 - 0.12f + t, ph, z1 + 0.12f}, p.roof, p.roof_code);
        kit.box({x1 + 0.12f - t, pt, z0 - 0.12f}, {x1 + 0.12f, ph, z1 + 0.12f}, p.roof, p.roof_code);
        const float tx = x0 + (x1 - x0) * (0.25f + 0.4f * static_cast<float>((k >> 11) & 1));
        kit.box({tx - 1.1f, pt, z0 + 0.5f}, {tx + 1.1f, pt + 2.3f, z0 + 3.0f}, rgb(0x9A958C), mat::Concrete);
        kit.box({tx + 1.4f, pt, z0 + 0.6f}, {tx + 2.7f, pt + 1.3f, z0 + 1.7f}, rgb(0x8A8D90), mat::Concrete);
    } else {
        // Gable roof in ridge space (a along the ridge, b across it), mapped to the building's axes.
        const bool along_x = sh.ridge_x;
        const float a0 = along_x ? x0 : z0, a1 = along_x ? x1 : z1, b0 = along_x ? z0 : x0, b1 = along_x ? z1 : x1;
        const float bc = (b0 + b1) * 0.5f, half = (b1 - b0) * 0.5f + ov;
        const float rise = std::tan(sh.pitch * std::numbers::pi_v<float> / 180.0f);
        const float ridge = top + ((b1 - b0) * 0.5f) * rise, eave = top - ov * rise;
        auto P = [&](float a, float y, float b) { return along_x ? V3{a, y, b} : V3{b, y, a}; };
        const bool flip = !along_x;
        const float t = 0.16f;
        const float ae0 = a0 - ov, ae1 = a1 + ov;
        for (int side = 0; side < 2; ++side) {
            const float be = side == 0 ? bc + half : bc - half;
            V3 q[4] = {P(ae0, eave, be), P(ae1, eave, be), P(ae1, ridge, bc), P(ae0, ridge, bc)};
            if (side == 1) std::swap(q[0], q[1]), std::swap(q[2], q[3]);
            const bool f = flip;
            kit.quad(q[0], q[1], q[2], q[3], p.roof, p.roof_code, f);
            V3 u[4];
            for (int i = 0; i < 4; ++i) u[i] = q[i] - V3{0, t, 0};
            kit.quad(u[3], u[2], u[1], u[0], mix(p.roof, rgb(0x2E2722), 0.5f), mat::Timber, f);
            kit.quad(u[0], u[1], q[1], q[0], mix(p.roof, rgb(0x2E2722), 0.4f), mat::Timber, f);
            kit.quad(u[1], u[2], q[2], q[1], mix(p.roof, rgb(0x2E2722), 0.4f), mat::Timber, f);
            kit.quad(u[3], u[0], q[0], q[3], mix(p.roof, rgb(0x2E2722), 0.4f), mat::Timber, f);
        }
        kit.box(P(ae0, ridge - 0.04f, bc - 0.09f), P(ae1, ridge + 0.1f, bc + 0.09f), mix(p.roof, rgb(0x2E2722), 0.25f), p.roof_code);
        const Rgb gable = walls == Walls::Planks ? mix(p.wall, rgb(0x3A2E26), 0.15f) : p.wall;
        kit.tri(P(a0, top, b0), P(a0, top, b1), P(a0, ridge, bc), gable, p.wall_code, flip);
        kit.tri(P(a1, top, b1), P(a1, top, b0), P(a1, ridge, bc), gable, p.wall_code, flip);
        if (!storage && ridge - top > 1.3f) {
            for (const float a : {a0, a1}) {
                const float out = a == a0 ? -1.0f : 1.0f;
                const V3 c = P(a + out * 0.03f, top + (ridge - top) * 0.38f, bc);
                const V3 du = along_x ? V3{0, 0, 0.32f} : V3{0.32f, 0, 0};
                const V3 lo = c - du - V3{0, 0.35f, 0} - (along_x ? V3{0.03f, 0, 0} : V3{0, 0, 0.03f});
                const V3 hi = c + du + V3{0, 0.35f, 0} + (along_x ? V3{0.03f, 0, 0} : V3{0, 0, 0.03f});
                kit.box(lo, hi, glass, mat::Glass);
            }
        }
        if (!storage && (k & 16) == 0) {
            const float ca = a0 + (a1 - a0) * (0.7f - 0.4f * static_cast<float>((k >> 12) & 1));
            const float cb = bc - (b1 - b0) * 0.18f;
            const float cy = top + ((b1 - b0) * 0.5f - std::abs(cb - bc)) * rise;
            const V3 lo = P(ca - 0.32f, cy - 0.6f, cb - 0.32f), hi = P(ca + 0.32f, ridge + 0.75f, cb + 0.32f);
            const Rgb stack = walls == Walls::Brick ? rgb(0x7E4733) : p.plinth;
            kit.box({std::min(lo.x, hi.x), lo.y, std::min(lo.z, hi.z)}, {std::max(lo.x, hi.x), hi.y, std::max(lo.z, hi.z)}, stack, walls == Walls::Brick ? mat::Brick : mat::Masonry);
        }
    }
    return {std::move(kit.v), V3{x0, 0, z0}, V3{x1, top, z1}};
}

}  // namespace ase::viewer
