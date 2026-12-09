#include "scene3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "geom.hpp"
#include "gl3.hpp"
#include "scene3d_shaders.hpp"
#include "trees.hpp"

namespace ase::viewer {

namespace {

using namespace gl;
using namespace geom;

constexpr float kTile = 10.0f;
constexpr int kChunk = 16;
constexpr float kWater = -0.55f;
constexpr float kBaseDepth = -16.0f;
constexpr float kPitch = 35.264f;
constexpr int kShadowSize = 4096;
constexpr float kMinView = 18.0f, kMaxView = 1600.0f;
constexpr float kFloorTop = 0.12f;  // a building's plank floor, above its lowest corner
// A plaza whose eight neighbours are all road is drawn as a roundabout: radii (m) from the plaza's centre.
constexpr float kRoundPlaza = 6.2f, kIslandKerb = 8.4f, kRingInner = 9.5f, kRingOuter = 14.5f, kRingKerb = 15.6f;
// View height (m) above which a person is a few pixels tall and drawn as one instance.
constexpr float kFarFigures = 320.0f;
enum Terrain : int { Grass, Water, Forest, Field, Rock, Berry };

const std::array<Rgb, 6> kTop = {rgb(0x67764A), rgb(0x56574A), rgb(0x4E5E38), rgb(0x765E44), rgb(0x8B877E), rgb(0x607044)};

Rgb activity_color(std::string_view a) {
    if (a == "idle") return rgb(0xB7BDB9);
    if (a == "move_to" || a == "explore") return rgb(0xF4F1E8);
    if (a == "gather" || a == "deposit" || a == "take") return rgb(0xF2B93B);
    if (a == "eat" || a == "drink") return rgb(0xF08A3C);
    if (a == "rest" || a == "sleep") return rgb(0x6E8FEA);
    if (a == "build" || a == "build_road") return rgb(0xC9633D);
    if (a == "plant") return rgb(0x6FA34A);
    if (a == "form_group" || a == "join_group" || a == "leave_group" || a == "vote" || a == "vote_law" || a == "run_for_office" ||
        a == "propose_law")
        return rgb(0x9C7BEA);
    if (a == "work" || a == "buy" || a == "sell" || a == "study") return rgb(0x2BA3A3);
    return rgb(0xE56FAE);
}

template <std::size_t N>
const char* pick(const std::array<const char*, N>& names, float r) {
    return names[std::min(static_cast<std::size_t>(r * static_cast<float>(N)), N - 1)];
}

// ---- people -----------------------------------------------------------------------------------------------
// A person is built from parts in its own space: feet at the origin, facing +z, about 1.8 m tall. Vertex alpha is
// the tint mask: white parts take the instance colour (shirt, trousers, skin), the rest keep their own.

enum HairStyle : int { ShortHair, LongHair, Bun, StrawHat, HairStyleCount };
constexpr std::size_t kHairColours = 6;
const std::array<Rgb, kHairColours> kHair = {rgb(0x2B1D14), rgb(0x4A2F1E), rgb(0x7A4E2A), rgb(0xC9A15A), rgb(0x9C4A22), rgb(0xBDB8B0)};
constexpr std::size_t kGrey = 5;
constexpr V3 kHip{0.09f, 0.86f, 0}, kShoulder{0.255f, 1.32f, 0}, kNeck{0, 1.40f, 0};

void keep_colour(std::vector<Vtx>& v, std::size_t from) {
    for (std::size_t i = from; i < v.size(); ++i) v[i].c[3] = 0;
}

// Flattens front to back so a body reads as a chest, not a barrel, and re-derives the flat normals.
void squash_z(std::vector<Vtx>& v, float k) {
    for (auto& x : v) x.p[2] *= k;
    for (std::size_t i = 0; i + 2 < v.size(); i += 3) {
        const V3 a{v[i].p[0], v[i].p[1], v[i].p[2]}, b{v[i + 1].p[0], v[i + 1].p[1], v[i + 1].p[2]}, c{v[i + 2].p[0], v[i + 2].p[1], v[i + 2].p[2]};
        const V3 n = normalize(cross(b - a, c - a));
        for (std::size_t j = i; j < i + 3; ++j) v[j].n[0] = n.x, v[j].n[1] = n.y, v[j].n[2] = n.z;
    }
}

// Copies a part placed by `m`; with `paint`, its tinted vertices take that fixed colour instead.
void append(std::vector<Vtx>& out, const std::vector<Vtx>& part, const M4& m, const Rgb* paint = nullptr) {
    const auto k = paint ? rgba8(*paint) : std::array<std::uint8_t, 4>{};
    for (Vtx x : part) {
        const auto p = apply(m, {x.p[0], x.p[1], x.p[2]});
        const V3 n = normalize(V3{m.at(0, 0) * x.n[0] + m.at(0, 1) * x.n[1] + m.at(0, 2) * x.n[2], m.at(1, 0) * x.n[0] + m.at(1, 1) * x.n[1] + m.at(1, 2) * x.n[2],
                                  m.at(2, 0) * x.n[0] + m.at(2, 1) * x.n[1] + m.at(2, 2) * x.n[2]});
        x.p[0] = p[0], x.p[1] = p[1], x.p[2] = p[2];
        x.n[0] = n.x, x.n[1] = n.y, x.n[2] = n.z;
        if (paint && x.c[3] != 0) x.c[0] = k[0], x.c[1] = k[1], x.c[2] = k[2], x.c[3] = 0;
        out.push_back(x);
    }
}

std::vector<Vtx> torso_part() {
    std::vector<Vtx> v;
    const Rgb white{1, 1, 1};
    cylinder(v, {0, 0.84f, 0}, 0.175f, 0.215f, 0.52f, 8, white, false);
    cylinder(v, {0, 1.36f, 0}, 0.215f, 0.08f, 0.1f, 8, white);
    sphere(v, {-0.215f, 1.33f, 0}, 0.08f, 6, 4, white);
    sphere(v, {0.215f, 1.33f, 0}, 0.08f, 6, 4, white);
    const std::size_t belt = v.size();
    cylinder(v, {0, 0.8f, 0}, 0.182f, 0.182f, 0.07f, 8, rgb(0x5A3B26), false);
    keep_colour(v, belt);
    squash_z(v, 0.7f);
    return v;
}

// Pivot at the hip.
std::vector<Vtx> leg_part() {
    std::vector<Vtx> v;
    cylinder(v, {0, -0.78f, 0}, 0.07f, 0.095f, 0.8f, 6, {1, 1, 1});
    const std::size_t shoe = v.size();
    box(v, {-0.065f, -0.86f, -0.07f}, {0.065f, -0.76f, 0.13f}, rgb(0x4A3426));
    keep_colour(v, shoe);
    return v;
}

// Pivot at the shoulder; bare arm and hand, tinted with the skin.
std::vector<Vtx> arm_part() {
    std::vector<Vtx> v;
    cylinder(v, {0, -0.56f, 0}, 0.04f, 0.05f, 0.58f, 6, {1, 1, 1});
    sphere(v, {0, -0.6f, 0}, 0.055f, 6, 4, {1, 1, 1});
    return v;
}

// Pivot at the base of the neck.
std::vector<Vtx> head_part(HairStyle style, Rgb hair) {
    std::vector<Vtx> v;
    const Rgb white{1, 1, 1};
    cylinder(v, {0, -0.02f, 0}, 0.055f, 0.055f, 0.1f, 6, white, false);
    sphere(v, {0, 0.21f, 0}, 0.14f, 10, 6, white);
    box(v, {-0.016f, 0.165f, 0.125f}, {0.016f, 0.195f, 0.158f}, white);
    const std::size_t fixed = v.size();
    box(v, {-0.062f, 0.2f, 0.122f}, {-0.038f, 0.228f, 0.145f}, rgb(0x2A1E18));
    box(v, {0.038f, 0.2f, 0.122f}, {0.062f, 0.228f, 0.145f}, rgb(0x2A1E18));
    sphere(v, {0, 0.245f, -0.02f}, 0.152f, 10, 6, hair, 3);
    box(v, {-0.125f, 0.1f, -0.165f}, {0.125f, 0.25f, -0.04f}, hair);
    if (style == LongHair) {
        box(v, {-0.15f, -0.04f, -0.175f}, {0.15f, 0.25f, -0.03f}, hair);
        box(v, {-0.16f, 0.06f, -0.08f}, {-0.12f, 0.25f, 0.07f}, hair);
        box(v, {0.12f, 0.06f, -0.08f}, {0.16f, 0.25f, 0.07f}, hair);
    } else if (style == Bun) {
        sphere(v, {0, 0.33f, -0.1f}, 0.065f, 8, 4, hair);
    } else if (style == StrawHat) {
        const Rgb straw = rgb(0xD9B56A);
        cylinder(v, {0, 0.31f, 0}, 0.27f, 0.27f, 0.025f, 12, straw);
        cylinder(v, {0, 0.31f, 0}, 0.15f, 0.13f, 0.12f, 10, straw);
        cylinder(v, {0, 0.325f, 0}, 0.153f, 0.151f, 0.035f, 10, rgb(0x8A5A36), false);
    }
    keep_colour(v, fixed);
    return v;
}

// ---- GL helpers ---------------------------------------------------------------------------------------------

GLuint compile(GLenum kind, const char* src) {
    const GLuint s = CreateShader(kind);
    ShaderSource(s, 1, &src, nullptr);
    CompileShader(s);
    GLint ok = 0;
    GetShaderiv(s, COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        GetShaderInfoLog(s, sizeof log, nullptr, log);
        throw std::runtime_error(std::string("shader: ") + log);
    }
    return s;
}

GLuint program(const char* vs, const char* fs) {
    const GLuint p = CreateProgram(), v = compile(VERTEX_SHADER, vs), f = compile(FRAGMENT_SHADER, fs);
    AttachShader(p, v);
    AttachShader(p, f);
    LinkProgram(p);
    DeleteShader(v);
    DeleteShader(f);
    GLint ok = 0;
    GetProgramiv(p, LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        GetProgramInfoLog(p, sizeof log, nullptr, log);
        throw std::runtime_error(std::string("program: ") + log);
    }
    return p;
}

// ---- meshes -------------------------------------------------------------------------------------------------

enum Layer : int { Ground, Scenery, Crops, Buildings, Fixtures, Figures, LayerCount };

struct Mesh {
    GLuint vao = 0, vbo = 0, inst = 0;
    GLsizei count = 0;
    V3 lo{}, hi{};
    bool shadows = true;
    bool cutaway = false;  // opens like a doll's house when the camera is at street level
    bool interior = false;  // seen only while buildings are open
    int kind = shaders::Solid;
    float natural = 0.35f;  // how far its colours are pulled toward grey
    std::array<std::vector<Inst>, LayerCount> layers;
    bool dirty = true;
    GLsizei instances = 0;

    float height() const { return std::max(hi.y - lo.y, 0.001f); }
    float footprint() const { return std::max({hi.x - lo.x, hi.z - lo.z, 0.001f}); }
};

// The walls of each service building; its floor and the indoor spots follow them, not the awning or the tower.
struct Civic {
    std::string_view kind;
    const char* mesh;
    V3 lo, hi;
    float front = 0;  // yaw that brings the entrance to +z; the church's door is at +x
};
constexpr float kHouseFront = 0.0f;  // the same for the house models
constexpr std::array<Civic, 14> kCivic = {{{"market", "@market", {-4.0f, 0, -2.8f}, {4.0f, 3.4f, 2.4f}},
                                          {"town_hall", "@town_hall", {-4.0f, 0, -3.0f}, {4.0f, 5.0f, 2.2f}},
                                          {"church", "@church", {-4.0f, 0, -2.4f}, {2.4f, 4.2f, 2.4f}, -std::numbers::pi_v<float> * 0.5f},
                                          {"clinic", "@clinic", {-3.8f, 0, -2.8f}, {3.8f, 3.6f, 2.4f}},
                                          {"school", "@school", {-4.3f, 0, -2.6f}, {4.3f, 3.6f, 2.4f}},
                                          {"sawmill", "@sawmill", {-4.2f, 0, -2.8f}, {3.0f, 3.4f, 2.4f}},
                                          {"quarry", "@quarry", {-4.0f, 0, -2.8f}, {1.2f, 3.0f, 2.4f}},
                                          {"brickworks", "@brickworks", {-4.0f, 0, -2.6f}, {2.0f, 3.2f, 2.4f}},
                                          {"house_small", "@house_small", {-2.2f, 0, -2.6f}, {2.2f, 2.7f, 2.4f}},
                                          {"townhouse", "@townhouse", {-3.0f, 0, -3.0f}, {3.0f, 5.8f, 2.4f}},
                                          {"apartment", "@apartment", {-4.4f, 0, -3.6f}, {4.4f, 11.4f, 3.0f}},
                                          {"bakery", "@bakery", {-3.6f, 0, -2.6f}, {3.6f, 3.0f, 2.4f}},
                                          {"restaurant", "@restaurant", {-4.2f, 0, -2.8f}, {3.0f, 3.2f, 2.4f}},
                                          {"shop", "@shop", {-3.4f, 0, -2.6f}, {3.4f, 3.4f, 2.4f}}}};

const Civic* civic_of(std::string_view kind) {
    for (const Civic& c : kCivic)
        if (c.kind == kind) return &c;
    return nullptr;
}

}  // namespace

struct Scene3D::Impl {
    std::vector<Mesh> meshes;
    std::unordered_map<std::string, int> by_name;
    GLuint prog = 0, depth_prog = 0, ao_prog = 0, comp_prog = 0, empty_vao = 0;
    GLuint shadow_fbo = 0, shadow_tex = 0;
    GLuint msaa_fbo = 0, msaa_color = 0, msaa_depth = 0, out_fbo = 0, out_tex = 0;
    GLuint resolve_fbo = 0, hdr_tex = 0, depth_tex = 0, ao_fbo = 0, ao_tex = 0;
    GLuint heights_tex = 0, occupancy_tex = 0, terrain_tex = 0;
    int fb_w = 0, fb_h = 0, samples = 4;

    // look
    Weather weather = Weather::Clear;
    float wet = 0, snow = 0;  // how soaked and how snowed-over the ground is; they follow the weather slowly
    std::vector<V3> lamps;    // street lamps along paved roads
    struct Door {
        std::uint32_t building;
        int tile;
        V3 at;
    };
    std::vector<Door> doors;
    std::vector<std::uint8_t> occupancy;  // per tile: how lit a building is by the people awake inside
    std::unordered_map<std::string, BuildingRecipe> recipes;
    struct Composed {
        int mesh;
        V3 lo, hi;
    };
    std::unordered_map<std::string, std::vector<Composed>> composed;

    // world
    int w = 0, h = 0;
    std::vector<std::uint8_t> terrain;
    std::vector<float> corners;
    std::vector<std::uint8_t> road;
    std::vector<std::uint8_t> roundabout;  // 1 on the road ring around a plaza, 2 on the plaza it circles
    std::vector<int> chunk_mesh;
    std::vector<bool> chunk_dirty;
    std::vector<int> crop_sig;
    std::vector<std::uint32_t> building_ids;
    std::vector<bool> building_tile;
    std::vector<bool> roofed_tile;  // a finished house or storehouse: people there are indoors
    std::int64_t open_building = -1;  // building cut open by a click, -1 when all are closed
    float opening = 0;                // added to the contact of building instances while placing the open one
    double resources_due = 0, chunks_due = 0, occupancy_due = 0;
    bool resources_changed = false;

    // agents
    std::vector<std::uint32_t> ids;
    std::vector<V3> from, to;
    std::vector<float> yaw;
    std::vector<std::int16_t> tile_x, tile_y;
    std::uint64_t motion_tick = UINT64_MAX;
    double motion_start = 0, motion_seconds = 0.2;
    std::vector<V3> shown;
    std::array<int, HairStyleCount * kHairColours> heads{};

    // camera
    V3 target{}, target_goal{};
    float view = 140, view_goal = 140, yaw_deg = 45, yaw_goal = 45;
    bool framed = false, fit_pending = false;
    // Wheel zoom keeps this pixel (offset from the viewport centre) still while `view` eases to `view_goal`.
    bool zoom_anchored = false;
    ImVec2 zoom_anchor{};
    M4 vp{}, light{};
    ImVec2 origin{}, size{};
    V3 cam_right{}, cam_up{}, cam_fwd{}, cam_pos{};

    // input results
    std::int32_t hovered = -1;
    bool is_hovered = false, was_clicked = false, dragged = false;
    ImVec2 mouse{};

    int mesh(const std::string& name) const {
        const auto it = by_name.find(name);
        return it == by_name.end() ? -1 : it->second;
    }

    int add_mesh(const std::string& name, const std::vector<Vtx>& v, bool shadows = true) {
        Mesh m;
        m.shadows = shadows;
        m.count = static_cast<GLsizei>(v.size());
        m.lo = {1e9f, 1e9f, 1e9f};
        m.hi = {-1e9f, -1e9f, -1e9f};
        for (const auto& x : v) {
            m.lo = {std::min(m.lo.x, x.p[0]), std::min(m.lo.y, x.p[1]), std::min(m.lo.z, x.p[2])};
            m.hi = {std::max(m.hi.x, x.p[0]), std::max(m.hi.y, x.p[1]), std::max(m.hi.z, x.p[2])};
        }
        GenVertexArrays(1, &m.vao);
        GenBuffers(1, &m.vbo);
        GenBuffers(1, &m.inst);
        BindVertexArray(m.vao);
        BindBuffer(ARRAY_BUFFER, m.vbo);
        BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(Vtx)), v.data(), STATIC_DRAW);
        VertexAttribPointer(0, 3, FLOAT, 0, sizeof(Vtx), reinterpret_cast<const void*>(offsetof(Vtx, p)));
        VertexAttribPointer(1, 3, FLOAT, 0, sizeof(Vtx), reinterpret_cast<const void*>(offsetof(Vtx, n)));
        VertexAttribPointer(2, 4, UNSIGNED_BYTE, 1, sizeof(Vtx), reinterpret_cast<const void*>(offsetof(Vtx, c)));
        for (GLuint a = 0; a < 3; ++a) EnableVertexAttribArray(a);
        BindBuffer(ARRAY_BUFFER, m.inst);
        for (GLuint k = 0; k < 4; ++k) {
            VertexAttribPointer(3 + k, 4, FLOAT, 0, sizeof(Inst), reinterpret_cast<const void*>(static_cast<std::uintptr_t>(k) * 16));
            EnableVertexAttribArray(3 + k);
            VertexAttribDivisor(3 + k, 1);
        }
        VertexAttribPointer(7, 4, FLOAT, 0, sizeof(Inst), reinterpret_cast<const void*>(offsetof(Inst, tint)));
        EnableVertexAttribArray(7);
        VertexAttribDivisor(7, 1);
        BindVertexArray(0);
        const auto it = by_name.find(name);
        if (it != by_name.end()) {
            const GLuint old[] = {meshes[static_cast<std::size_t>(it->second)].vao};
            DeleteVertexArrays(1, old);
            const GLuint bufs[] = {meshes[static_cast<std::size_t>(it->second)].vbo, meshes[static_cast<std::size_t>(it->second)].inst};
            DeleteBuffers(2, bufs);
            meshes[static_cast<std::size_t>(it->second)] = std::move(m);
            return it->second;
        }
        meshes.push_back(std::move(m));
        const int id = static_cast<int>(meshes.size()) - 1;
        by_name[name] = id;
        return id;
    }

    void load_pack(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        if (!in) throw std::runtime_error("model pack not found: " + file.string());
        char magic[4] = {};
        std::uint32_t version = 0, count = 0;
        in.read(magic, 4);
        in.read(reinterpret_cast<char*>(&version), 4);
        in.read(reinterpret_cast<char*>(&count), 4);
        if (std::memcmp(magic, "ASEM", 4) != 0 || version != 1) throw std::runtime_error("unknown model pack format: " + file.string());
        std::vector<Vtx> v;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint8_t len = 0;
            in.read(reinterpret_cast<char*>(&len), 1);
            std::string name(len, '\0');
            in.read(name.data(), len);
            std::uint32_t n = 0;
            in.read(reinterpret_cast<char*>(&n), 4);
            v.resize(n);
            in.read(reinterpret_cast<char*>(v.data()), static_cast<std::streamsize>(n) * static_cast<std::streamsize>(sizeof(Vtx)));
            if (!in) throw std::runtime_error("model pack is truncated: " + file.string());
            const bool small = name.starts_with("grass") || name.starts_with("flower");
            const int id = add_mesh(name, v, !small);
            Mesh& m = meshes[static_cast<std::size_t>(id)];
            m.cutaway = name.starts_with("building-type-");
            m.natural = 0.12f;
            if (small || name.starts_with("tree") || name.starts_with("plant_") || name.starts_with("crops_")) m.kind = shaders::Foliage;
        }
    }

    void build_procedural() {
        std::vector<Vtx> v;
        const Rgb white{1, 1, 1};
        const auto torso = torso_part(), leg = leg_part(), arm = arm_part();
        auto figure_part = [&](const std::string& name, const std::vector<Vtx>& part) {
            const int id = add_mesh(name, part);
            meshes[static_cast<std::size_t>(id)].kind = shaders::Figure;
            meshes[static_cast<std::size_t>(id)].natural = 0.22f;
            return id;
        };
        figure_part("@torso", torso);
        figure_part("@leg", leg);
        figure_part("@arm", arm);
        for (int s = 0; s < HairStyleCount; ++s)
            for (std::size_t c = 0; c < kHair.size(); ++c)
                heads[static_cast<std::size_t>(s) * kHair.size() + c] = figure_part("@head" + std::to_string(s) + "-" + std::to_string(c), head_part(static_cast<HairStyle>(s), kHair[c]));
        // Far away a person is a few pixels: one instance, only the shirt tinted.
        const Rgb trousers = rgb(0x3B4A6B), skin = rgb(0xE0AC69);
        append(v, torso, M4::identity());
        append(v, leg, translate({-kHip.x, kHip.y, 0}), &trousers);
        append(v, leg, translate(kHip), &trousers);
        append(v, arm, translate({-kShoulder.x, kShoulder.y, 0}), &skin);
        append(v, arm, translate(kShoulder), &skin);
        append(v, head_part(ShortHair, kHair[1]), translate(kNeck), &skin);
        figure_part("@figure", v);
        v.clear();  // bed along z, pillow at -z where a sleeper's head lies
        box(v, {-0.5f, 0, -1.0f}, {0.5f, 0.3f, 1.0f}, rgb(0x8A5A36));
        box(v, {-0.45f, 0.3f, -0.95f}, {0.45f, 0.42f, 0.95f}, rgb(0xEDE6D6));
        box(v, {-0.47f, 0.3f, -0.2f}, {0.47f, 0.47f, 0.97f}, rgb(0x5B7DB8));
        box(v, {-0.3f, 0.42f, -0.93f}, {0.3f, 0.53f, -0.62f}, rgb(0xF7F3EA));
        add_mesh("@bed", v);
        v.clear();
        box(v, {-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f}, rgb(0xC09060));
        meshes[static_cast<std::size_t>(add_mesh("@floor", v, false))].interior = true;
        v.clear();
        tri(v, {0, 0, 0}, {0.18f, 0.25f, 0}, {0, 0.25f, 0.18f}, white);
        tri(v, {0, 0, 0}, {0, 0.25f, 0.18f}, {-0.18f, 0.25f, 0}, white);
        tri(v, {0, 0, 0}, {-0.18f, 0.25f, 0}, {0, 0.25f, -0.18f}, white);
        tri(v, {0, 0, 0}, {0, 0.25f, -0.18f}, {0.18f, 0.25f, 0}, white);
        tri(v, {0, 0.5f, 0}, {0, 0.25f, 0.18f}, {0.18f, 0.25f, 0}, white);
        tri(v, {0, 0.5f, 0}, {-0.18f, 0.25f, 0}, {0, 0.25f, 0.18f}, white);
        tri(v, {0, 0.5f, 0}, {0, 0.25f, -0.18f}, {-0.18f, 0.25f, 0}, white);
        tri(v, {0, 0.5f, 0}, {0.18f, 0.25f, 0}, {0, 0.25f, -0.18f}, white);
        meshes[static_cast<std::size_t>(add_mesh("@marker", v, false))].kind = shaders::Unlit;
        v.clear();
        for (int i = 0; i < 24; ++i) {
            const float a0 = static_cast<float>(i) / 24 * 2 * std::numbers::pi_v<float>, a1 = static_cast<float>(i + 1) / 24 * 2 * std::numbers::pi_v<float>;
            const V3 i0{std::cos(a0) * 0.75f, 0, std::sin(a0) * 0.75f}, i1{std::cos(a1) * 0.75f, 0, std::sin(a1) * 0.75f};
            const V3 o0{std::cos(a0) * 1.0f, 0, std::sin(a0) * 1.0f}, o1{std::cos(a1) * 1.0f, 0, std::sin(a1) * 1.0f};
            tri(v, i0, o0, o1, white, true);
            tri(v, i0, o1, i1, white, true);
        }
        meshes[static_cast<std::size_t>(add_mesh("@ring", v, false))].kind = shaders::Unlit;
        v.clear();  // street lamp: post, arm and a lantern that glows at night
        {
            const Rgb iron = rgb(0x2F3133);
            cylinder(v, {0, 0, 0}, 0.11f, 0.08f, 4.6f, 8, iron);
            box(v, {-0.05f, 4.45f, -0.05f}, {0.05f, 4.55f, 0.75f}, iron);
            const std::size_t lens = v.size();
            box(v, {-0.16f, 4.18f, 0.55f}, {0.16f, 4.46f, 0.87f}, rgb(0xE8DCC0));
            for (std::size_t i = lens; i < v.size(); ++i) v[i].c[3] = shaders::Lamp;
            for (std::size_t i = 0; i < lens; ++i) v[i].c[3] = shaders::Metal;
        }
        add_mesh("@lamp", v);
        static constexpr std::pair<TreeShape, const char*> kTrees[] = {
            {TreeShape::Broadleaf, "@tree-b"}, {TreeShape::Tall, "@tree-t"}, {TreeShape::Conifer, "@tree-c"}, {TreeShape::Bush, "@bush"}};
        for (const auto& [shape, name] : kTrees)
            for (std::uint32_t k = 0; k < 4; ++k) {
                Mesh& m = meshes[static_cast<std::size_t>(add_mesh(std::string(name) + "#" + std::to_string(k), compose_tree(shape, k)))];
                m.kind = shaders::Foliage;
                m.natural = 0;
            }
        v.clear();
        sphere(v, {0, 0, 0}, 0.16f, 6, 3, rgb(0xEE3E68));
        add_mesh("@berry", v, false);

        v.clear();  // storehouse: plank walls, clay roof, dark door
        box(v, {-3.6f, 0, -2.6f}, {3.6f, 3.4f, 2.6f}, rgb(0xB0703F));
        roof(v, -3.9f, 3.9f, 3.2f, 5.6f, 3.0f, rgb(0xC9633D));
        box(v, {-1.1f, 0, 2.55f}, {1.1f, 2.4f, 2.75f}, rgb(0x6B4A35));
        meshes[static_cast<std::size_t>(add_mesh("@storehouse", v))].cutaway = true;
        v.clear();  // well: paved disc, stone ring, water, posts and a small roof
        cylinder(v, {0, -0.15f, 0}, 3.6f, 3.4f, 0.3f, 12, rgb(0xDCD3C3));
        cylinder(v, {0, 0, 0}, 1.45f, 1.3f, 1.0f, 10, rgb(0xB8B2A8));
        cylinder(v, {0, 0.95f, 0}, 1.05f, 1.05f, 0.06f, 10, rgb(0x34B4F2));
        box(v, {-1.35f, 0, -0.1f}, {-1.15f, 2.4f, 0.1f}, rgb(0x7A5236));
        box(v, {1.15f, 0, -0.1f}, {1.35f, 2.4f, 0.1f}, rgb(0x7A5236));
        roof(v, -1.6f, 1.6f, 2.35f, 3.35f, 0.9f, rgb(0xC9633D));
        add_mesh("@well", v);
        v.clear();  // plaza: two-tone paving
        box(v, {-4.7f, -0.1f, -4.7f}, {4.7f, 0.3f, 4.7f}, rgb(0xE2D8C6));
        box(v, {-2.5f, -0.1f, -2.5f}, {2.5f, 0.32f, 2.5f}, rgb(0xCFC3AE));
        add_mesh("@plaza", v);
        v.clear();  // round plaza in the middle of a roundabout
        cylinder(v, {0, -0.1f, 0}, kRoundPlaza, kRoundPlaza, 0.4f, 40, rgb(0xE2D8C6));
        cylinder(v, {0, -0.1f, 0}, 3.2f, 3.2f, 0.42f, 32, rgb(0xCFC3AE));
        add_mesh("@plaza_round", v);
        v.clear();  // house lot, front at +z: low picket fence with a gate, stone path out to the sidewalk
        {
            const Rgb paint = rgb(0x8C8274), stone = rgb(0xA39C8F);
            constexpr float e = 4.7f;
            auto fence = [&](V3 a, V3 b) {
                const V3 lo{std::min(a.x, b.x) - 0.05f, 0, std::min(a.z, b.z) - 0.05f}, hi{std::max(a.x, b.x) + 0.05f, 0, std::max(a.z, b.z) + 0.05f};
                box(v, {lo.x, 0.32f, lo.z}, {hi.x, 0.42f, hi.z}, paint);
                box(v, {lo.x, 0.68f, lo.z}, {hi.x, 0.78f, hi.z}, paint);
                const float len = std::max(b.x - a.x, b.z - a.z);
                const int posts = std::max(1, static_cast<int>(std::lround(len / 1.2f)));
                for (int i = 0; i <= posts; ++i) {
                    const float t = static_cast<float>(i) / static_cast<float>(posts);
                    const V3 q{a.x + (b.x - a.x) * t, 0, a.z + (b.z - a.z) * t};
                    box(v, {q.x - 0.08f, 0, q.z - 0.08f}, {q.x + 0.08f, 0.95f, q.z + 0.08f}, paint);
                }
            };
            fence({-e, 0, -e}, {e, 0, -e});
            fence({-e, 0, -e}, {-e, 0, e});
            fence({e, 0, -e}, {e, 0, e});
            fence({-e, 0, e}, {-1.0f, 0, e});
            fence({1.0f, 0, e}, {e, 0, e});
            box(v, {-0.7f, 0.0f, 3.6f}, {0.7f, 0.06f, 6.7f}, stone);
        }
        add_mesh("@lot", v);
        build_civic();
    }

    // Service buildings of the modern village, front at +z (the church's at +x), each told apart by its silhouette.
    void build_civic() {
        std::vector<Vtx> v;
        const Rgb glass = rgb(0x9CC7E8), door = rgb(0x6B4A35);
        auto window = [&](float x0, float x1, float y0, float y1, float z) { box(v, {x0, y0, z - 0.02f}, {x1, y1, z + 0.06f}, glass); };
        auto civic = [&](const char* name) {
            meshes[static_cast<std::size_t>(add_mesh(name, v))].cutaway = true;
            v.clear();
        };

        // market: shopfront under a striped awning, produce crates, green sign
        box(v, kCivic[0].lo, kCivic[0].hi, rgb(0xEFE3C8));
        box(v, {-4.2f, 3.4f, -3.0f}, {4.2f, 3.65f, 2.6f}, rgb(0xB9B2A6));
        box(v, {-1.3f, 0, 2.38f}, {1.3f, 2.4f, 2.48f}, rgb(0x5A4636));
        window(-3.4f, -1.9f, 0.9f, 2.3f, 2.4f);
        window(1.9f, 3.4f, 0.9f, 2.3f, 2.4f);
        for (int i = 0; i < 8; ++i) {
            const float x0 = -4.0f + static_cast<float>(i);
            box(v, {x0, 2.75f, 2.4f}, {x0 + 1.0f, 2.9f, 3.9f}, i % 2 ? rgb(0xF7F3EA) : rgb(0xD9534F));
        }
        const std::array<Rgb, 3> produce = {rgb(0xF08A3C), rgb(0x6FA34A), rgb(0xF2C94C)};
        for (int i = 0; i < 3; ++i) {
            const float x0 = i == 0 ? -3.6f : i == 1 ? 1.8f : 2.9f;
            box(v, {x0, 0, 2.9f}, {x0 + 0.95f, 0.6f, 3.6f}, rgb(0x8A5A36));
            box(v, {x0 + 0.08f, 0.6f, 2.98f}, {x0 + 0.87f, 0.78f, 3.52f}, produce[static_cast<std::size_t>(i)]);
        }
        box(v, {-2.0f, 3.65f, 2.2f}, {2.0f, 4.5f, 2.35f}, rgb(0x2E7D5B));
        civic(kCivic[0].mesh);

        // town hall: front steps, columned portico with a pediment, slate roof, flagpole
        const Rgb stone = rgb(0xF2EEE6);
        box(v, {-4.4f, 0, 2.2f}, {4.4f, 0.3f, 3.7f}, rgb(0xCFC8BA));
        box(v, kCivic[1].lo, kCivic[1].hi, stone);
        roof(v, -4.2f, 4.2f, 5.0f, 6.6f, 3.2f, rgb(0x5F6B7A));
        for (const float x : {-2.4f, -0.8f, 0.8f, 2.4f}) cylinder(v, {x, 0.3f, 3.1f}, 0.26f, 0.24f, 4.0f, 10, rgb(0xFFFFFF));
        box(v, {-3.0f, 4.3f, 2.2f}, {3.0f, 4.7f, 3.5f}, stone);
        {
            const float y0 = 4.7f, y1 = 5.7f, zf = 3.5f, zb = 2.2f;
            tri(v, {-3, y0, zf}, {3, y0, zf}, {0, y1, zf}, stone);
            tri(v, {3, y0, zb}, {-3, y0, zb}, {0, y1, zb}, stone);
            quad(v, {-3, y0, zf}, {0, y1, zf}, {0, y1, zb}, {-3, y0, zb}, rgb(0x5F6B7A));
            quad(v, {3, y0, zb}, {0, y1, zb}, {0, y1, zf}, {3, y0, zf}, rgb(0x5F6B7A));
        }
        box(v, {-0.7f, 0.3f, 2.18f}, {0.7f, 2.9f, 2.26f}, door);
        for (const float x : {-3.6f, 2.9f}) {
            window(x, x + 0.7f, 1.3f, 2.6f, 2.2f);
            window(x, x + 0.7f, 3.3f, 4.4f, 2.2f);
        }
        cylinder(v, {3.4f, 0.3f, 3.45f}, 0.05f, 0.05f, 6.2f, 6, rgb(0x9AA0A6));
        box(v, {3.45f, 5.6f, 3.43f}, {4.6f, 6.3f, 3.47f}, rgb(0x2E9B5B));
        civic(kCivic[1].mesh);

        // church: white nave, bell tower with a spire and a cross over the door
        const Rgb wall = rgb(0xF7F4EE), tiles = rgb(0x9C4A2E);
        box(v, kCivic[2].lo, kCivic[2].hi, wall);
        roof(v, -4.2f, 2.6f, 4.2f, 6.4f, 2.7f, tiles);
        box(v, {2.4f, 0, -1.1f}, {4.4f, 8.2f, 1.1f}, wall);
        cylinder(v, {3.4f, 8.2f, 0}, 1.45f, 0, 2.6f, 4, tiles);
        box(v, {3.33f, 10.6f, -0.07f}, {3.47f, 12.0f, 0.07f}, rgb(0xE8D9A8));
        box(v, {3.33f, 11.25f, -0.42f}, {3.47f, 11.4f, 0.42f}, rgb(0xE8D9A8));
        box(v, {4.38f, 0, -0.6f}, {4.48f, 2.6f, 0.6f}, door);
        box(v, {4.38f, 5.2f, -0.4f}, {4.46f, 6.0f, 0.4f}, glass);
        for (const float x : {-3.3f, -1.7f, -0.1f, 1.3f}) {
            box(v, {x, 1.2f, 2.38f}, {x + 0.6f, 3.2f, 2.46f}, glass);
            box(v, {x, 1.2f, -2.46f}, {x + 0.6f, 3.2f, -2.38f}, glass);
        }
        civic(kCivic[2].mesh);

        // clinic: white block with a blue band, glass door and a red cross on the roof
        box(v, kCivic[3].lo, kCivic[3].hi, rgb(0xFAFAF7));
        box(v, {-4.0f, 3.6f, -3.0f}, {4.0f, 3.85f, 2.6f}, rgb(0xC9CDD2));
        box(v, {-3.86f, 2.6f, -2.86f}, {3.86f, 2.95f, 2.5f}, rgb(0x3A7BD5));
        box(v, {-1.0f, 0, 2.38f}, {1.0f, 2.3f, 2.46f}, glass);
        window(-3.3f, -1.8f, 1.0f, 2.2f, 2.4f);
        window(1.8f, 3.3f, 1.0f, 2.2f, 2.4f);
        box(v, {-1.0f, 3.85f, 2.05f}, {1.0f, 5.75f, 2.25f}, rgb(0xFFFFFF));
        for (const float z : {2.25f, 1.99f}) {
            box(v, {-0.22f, 4.1f, z}, {0.22f, 5.5f, z + 0.06f}, rgb(0xD93A3A));
            box(v, {-0.7f, 4.58f, z}, {0.7f, 5.02f, z + 0.06f}, rgb(0xD93A3A));
        }
        civic(kCivic[3].mesh);

        // school: long yellow block, row of windows, blue door, clock gable on the ridge
        box(v, kCivic[4].lo, kCivic[4].hi, rgb(0xEBC86A));
        roof(v, -4.5f, 4.5f, 3.6f, 5.4f, 2.9f, rgb(0xC9633D));
        box(v, {-0.7f, 0, 2.38f}, {0.7f, 2.4f, 2.46f}, rgb(0x2F6FB0));
        for (const float x : {-3.8f, -2.5f, 1.7f, 3.0f}) window(x, x + 0.85f, 1.1f, 2.5f, 2.4f);
        box(v, {-0.6f, 4.6f, -0.45f}, {0.6f, 6.3f, 0.45f}, rgb(0xFFFFFF));
        cylinder(v, {0, 5.55f, 0.45f}, 0.36f, 0.36f, 0.06f, 12, rgb(0x2B2B2B));
        roof(v, -0.8f, 0.8f, 6.3f, 7.0f, 0.65f, rgb(0xC9633D));
        civic(kCivic[4].mesh);

        // sawmill: open-fronted shed on posts with a plank back wall, saw table and a stack of planks; logs outside
        {
            const Rgb timber = rgb(0xC49A66), plank = rgb(0xD9B98A), dark = rgb(0x6E4B2E), steel = rgb(0x9AA0A6);
            const auto& c = kCivic[5];
            box(v, {c.lo.x, 0, c.lo.z}, {c.hi.x, c.hi.y, c.lo.z + 0.25f}, timber);
            box(v, {c.lo.x, 0, c.lo.z}, {c.lo.x + 0.25f, c.hi.y, c.hi.z}, timber);
            box(v, {c.hi.x - 0.25f, 0, c.lo.z}, {c.hi.x, 1.1f, c.hi.z}, timber);
            for (const float x : {c.lo.x, -1.0f, c.hi.x - 0.3f}) box(v, {x, 0, c.hi.z - 0.3f}, {x + 0.3f, c.hi.y, c.hi.z}, dark);
            roof(v, c.lo.x - 0.4f, c.hi.x + 0.4f, c.hi.y, c.hi.y + 1.2f, 3.4f, rgb(0x7A4E34));
            box(v, {-2.6f, 0, -0.9f}, {-2.3f, 0.95f, -0.6f}, dark);
            box(v, {-0.6f, 0, -0.9f}, {-0.3f, 0.95f, -0.6f}, dark);
            box(v, {-2.6f, 0, 0.5f}, {-2.3f, 0.95f, 0.8f}, dark);
            box(v, {-0.6f, 0, 0.5f}, {-0.3f, 0.95f, 0.8f}, dark);
            box(v, {-2.8f, 0.95f, -1.0f}, {-0.1f, 1.1f, 0.9f}, plank);
            box(v, {-1.6f, 1.1f, -0.1f}, {-1.45f, 1.95f, 0.1f}, steel);
            box(v, {-1.9f, 1.55f, -0.08f}, {-1.15f, 1.7f, 0.08f}, steel);
            for (int i = 0; i < 4; ++i) box(v, {0.9f, 0.18f * static_cast<float>(i), -1.0f}, {2.6f, 0.18f * static_cast<float>(i) + 0.16f, 0.3f}, i % 2 ? plank : rgb(0xCBA777));
            auto log = [&](float x0, float x1, float y, float z, Rgb bark, Rgb end) {
                const int n = 8;
                const float r = 0.42f;
                auto ring = [&](float x, int i) {
                    const float a = static_cast<float>(i) / n * 2 * std::numbers::pi_v<float>;
                    return V3{x, y + std::cos(a) * r, z + std::sin(a) * r};
                };
                for (int i = 0; i < n; ++i) {
                    quad(v, ring(x0, i), ring(x0, i + 1), ring(x1, i + 1), ring(x1, i), bark);
                    tri(v, V3{x1, y, z}, ring(x1, i), ring(x1, i + 1), end);
                    tri(v, V3{x0, y, z}, ring(x0, i + 1), ring(x0, i), end);
                }
            };
            for (const auto& [y, zs] : {std::pair{0.42f, std::array{2.9f, 3.75f, 4.6f}}, std::pair{1.1f, std::array{3.3f, 4.15f, 0.0f}}, std::pair{1.78f, std::array{3.7f, 0.0f, 0.0f}}})
                for (const float z : zs)
                    if (z > 0) log(-3.9f, -0.7f, y, z, rgb(0x8E6238), rgb(0xE2C28F));
        }
        civic(kCivic[5].mesh);

        // quarry: low flat-roofed office with a stone wall, cut blocks outside and a crane arm on the corner
        {
            const Rgb plaster = rgb(0xCFC7B8), slab = rgb(0xA9A39A), dark = rgb(0x6F6A62), frame = rgb(0xE0A93B);
            const auto& c = kCivic[6];
            box(v, c.lo, c.hi, plaster);
            box(v, {c.lo.x - 0.2f, c.hi.y, c.lo.z - 0.2f}, {c.hi.x + 0.2f, c.hi.y + 0.25f, c.hi.z + 0.3f}, dark);
            box(v, {-1.4f, 0, 2.38f}, {-0.2f, 2.2f, 2.46f}, rgb(0x5A4636));
            window(-3.6f, -2.1f, 1.0f, 2.1f, 2.4f);
            window(0.2f, 0.95f, 1.0f, 2.1f, 2.4f);
            const std::array<V3, 4> blocks = {V3{2.0f, 0, 2.5f}, V3{3.5f, 0, 2.7f}, V3{2.6f, 1.0f, 2.6f}, V3{3.0f, 0, 0.6f}};
            for (std::size_t i = 0; i < blocks.size(); ++i)
                box(v, blocks[i], blocks[i] + V3{1.3f, 1.0f, 1.1f}, i % 2 ? slab : rgb(0xBDB6AA));
            box(v, {2.4f, 0, -2.6f}, {3.2f, 5.6f, -1.8f}, frame);
            const V3 a{2.8f, 5.3f, -2.2f}, b{-0.6f, 4.6f, -2.2f};
            const V3 n{0, 0.18f, 0}, m{0, 0, 0.18f};
            quad(v, a + n + m, a - n + m, b - n + m, b + n + m, frame);
            quad(v, a + n - m, b + n - m, b - n - m, a - n - m, frame);
            quad(v, a + n - m, a + n + m, b + n + m, b + n - m, frame);
            quad(v, a - n - m, b - n - m, b - n + m, a - n + m, frame);
            box(v, {-0.65f, 3.2f, -2.28f}, {-0.55f, 4.5f, -2.18f}, dark);
            box(v, {-0.95f, 2.5f, -2.5f}, {-0.25f, 3.2f, -1.9f}, slab);
        }
        civic(kCivic[6].mesh);

        // brickworks: kiln with an arched firing door and a tall chimney, brick stacks on pallets outside
        {
            const Rgb kiln = rgb(0xB8623F), brick = rgb(0xD27A4F), dark = rgb(0x3B2B26), soot = rgb(0x4A4440);
            const auto& c = kCivic[7];
            box(v, c.lo, c.hi, kiln);
            box(v, {c.lo.x - 0.15f, c.hi.y, c.lo.z - 0.15f}, {c.hi.x + 0.15f, c.hi.y + 0.3f, c.hi.z + 0.15f}, rgb(0x8E4A31));
            cylinder(v, {-1.6f, c.hi.y + 0.3f, -0.4f}, 1.7f, 1.0f, 1.3f, 14, kiln);
            cylinder(v, {1.0f, c.hi.y + 0.3f, -1.2f}, 0.75f, 0.55f, 6.6f, 12, kiln);
            cylinder(v, {1.0f, c.hi.y + 6.9f, -1.2f}, 0.8f, 0.8f, 0.3f, 12, soot);
            box(v, {-2.6f, 0, 2.38f}, {-0.6f, 1.9f, 2.46f}, dark);
            box(v, {-2.6f, 1.9f, 2.38f}, {-0.6f, 2.15f, 2.5f}, soot);
            window(0.4f, 1.5f, 1.0f, 2.2f, 2.4f);
            for (int p = 0; p < 2; ++p) {
                const float x0 = 2.3f + static_cast<float>(p) * 0.0f, z0 = 0.4f + static_cast<float>(p) * 2.1f;
                box(v, {x0, 0, z0}, {x0 + 2.2f, 0.18f, z0 + 1.6f}, rgb(0x8A6B45));
                for (int r = 0; r < 4; ++r) box(v, {x0 + 0.1f, 0.18f + 0.3f * static_cast<float>(r), z0 + 0.1f}, {x0 + 2.1f, 0.18f + 0.3f * static_cast<float>(r) + 0.27f, z0 + 1.5f}, r % 2 ? brick : rgb(0xC46C45));
            }
        }
        civic(kCivic[7].mesh);

        const Rgb frame = rgb(0xF7F4EE);
        auto pane = [&](float x0, float x1, float y0, float y1, float z) {
            box(v, {x0 - 0.1f, y0 - 0.1f, z - 0.02f}, {x1 + 0.1f, y1 + 0.1f, z + 0.05f}, frame);
            box(v, {x0, y0, z}, {x1, y1, z + 0.08f}, glass);
        };

        // house_small: one narrow storey under a steep tiled roof, door and one window on the street
        {
            const auto& c = kCivic[8];
            box(v, c.lo, c.hi, rgb(0xF0E2C4));
            roof(v, c.lo.x - 0.3f, c.hi.x + 0.3f, c.hi.y, c.hi.y + 1.9f, 2.85f, rgb(0xC9633D));
            box(v, {-1.5f, 0, c.hi.z - 0.02f}, {-0.5f, 2.1f, c.hi.z + 0.06f}, door);
            pane(0.4f, 1.6f, 1.0f, 2.0f, c.hi.z);
            box(v, {-0.6f, 1.0f, c.lo.z - 0.08f}, {0.6f, 2.0f, c.lo.z}, glass);
            box(v, {1.0f, c.hi.y + 0.6f, -1.2f}, {1.5f, c.hi.y + 2.2f, -0.7f}, rgb(0x9C4A2E));
        }
        civic(kCivic[8].mesh);

        // townhouse: two storeys with a floor band, a balcony over the door and a low slate roof
        {
            const auto& c = kCivic[9];
            const float storey = c.hi.y * 0.5f;
            box(v, c.lo, c.hi, rgb(0xDCE3E8));
            box(v, {c.lo.x - 0.05f, storey - 0.1f, c.lo.z - 0.05f}, {c.hi.x + 0.05f, storey + 0.08f, c.hi.z + 0.05f}, frame);
            roof(v, c.lo.x - 0.3f, c.hi.x + 0.3f, c.hi.y, c.hi.y + 1.3f, 3.0f, rgb(0x5F6B7A));
            box(v, {-0.6f, 0, c.hi.z - 0.02f}, {0.6f, 2.3f, c.hi.z + 0.06f}, door);
            for (const float x : {-2.4f, 1.3f}) pane(x, x + 1.1f, 0.9f, 2.1f, c.hi.z);
            box(v, {-0.7f, storey + 0.08f, c.hi.z - 0.02f}, {0.7f, storey + 2.3f, c.hi.z + 0.06f}, glass);
            for (const float x : {-2.4f, 1.3f}) pane(x, x + 1.1f, storey + 0.8f, storey + 2.0f, c.hi.z);
            for (const float y : {0.9f, storey + 0.8f})
                for (const float x : {-2.2f, 1.1f}) box(v, {x, y, c.lo.z - 0.08f}, {x + 1.1f, y + 1.2f, c.lo.z}, glass);
            const Rgb rail = rgb(0x3B3F45);
            const float bz = c.hi.z + 1.0f;
            box(v, {-1.6f, storey - 0.1f, c.hi.z}, {1.6f, storey + 0.08f, bz}, frame);
            box(v, {-1.6f, storey + 0.95f, bz - 0.08f}, {1.6f, storey + 1.05f, bz}, rail);
            for (const float x : {-1.6f, 1.52f}) box(v, {x, storey + 0.95f, c.hi.z}, {x + 0.08f, storey + 1.05f, bz}, rail);
            for (int i = 0; i <= 8; ++i) {
                const float x = -1.6f + 3.12f * static_cast<float>(i) / 8.0f;
                box(v, {x, storey + 0.08f, bz - 0.07f}, {x + 0.06f, storey + 0.95f, bz - 0.01f}, rail);
            }
        }
        civic(kCivic[9].mesh);

        // apartment: four brick storeys, the street door under a canopy, two flats per upper storey with two windows each
        {
            const auto& c = kCivic[10];
            constexpr float storey = 2.8f;
            const Rgb brick = rgb(0xB5603F), concrete = rgb(0xD8D2C8);
            box(v, c.lo, {c.hi.x, 4 * storey, c.hi.z}, brick);
            box(v, {c.lo.x - 0.12f, 4 * storey, c.lo.z - 0.12f}, {c.hi.x + 0.12f, c.hi.y, c.hi.z + 0.12f}, concrete);
            for (int s = 1; s < 4; ++s)
                box(v, {c.lo.x - 0.04f, storey * static_cast<float>(s) - 0.12f, c.lo.z - 0.04f}, {c.hi.x + 0.04f, storey * static_cast<float>(s) + 0.04f, c.hi.z + 0.04f},
                    concrete);
            box(v, {-1.3f, 0, c.hi.z}, {1.3f, 0.16f, c.hi.z + 0.9f}, concrete);
            box(v, {-0.8f, 0.16f, c.hi.z - 0.02f}, {0.8f, 2.4f, c.hi.z + 0.06f}, glass);
            box(v, {-0.9f, 2.4f, c.hi.z - 0.02f}, {0.9f, 2.55f, c.hi.z + 0.06f}, frame);
            box(v, {-1.5f, 2.6f, c.hi.z}, {1.5f, 2.75f, c.hi.z + 1.2f}, rgb(0x4A4E55));
            for (const float x : {-3.6f, 2.5f}) pane(x, x + 1.1f, 0.9f, 2.1f, c.hi.z);
            for (int s = 1; s < 4; ++s) {
                const float y0 = storey * static_cast<float>(s) + 0.75f;
                for (const float x : {-3.7f, -2.2f, 1.1f, 2.6f}) {
                    pane(x, x + 1.0f, y0, y0 + 1.35f, c.hi.z);
                    box(v, {x - 0.1f, y0 - 0.1f, c.lo.z - 0.05f}, {x + 1.1f, y0 + 1.45f, c.lo.z + 0.02f}, frame);
                    box(v, {x, y0, c.lo.z - 0.08f}, {x + 1.0f, y0 + 1.35f, c.lo.z}, glass);
                }
                box(v, {-0.12f, storey * static_cast<float>(s), c.hi.z}, {0.12f, storey * static_cast<float>(s + 1) - 0.12f, c.hi.z + 0.1f}, rgb(0x9C4E33));
            }
        }
        civic(kCivic[10].mesh);

        // bakery: warm plaster under a tiled roof with a chimney, orange striped awning, loaf sign and flour sacks
        {
            const Rgb plaster = rgb(0xF0CF9C), crust = rgb(0xC98A3D), sack = rgb(0xF4EFE4), brick = rgb(0x9C4A2E);
            const auto& c = kCivic[11];
            box(v, c.lo, c.hi, plaster);
            roof(v, c.lo.x - 0.3f, c.hi.x + 0.3f, c.hi.y, c.hi.y + 1.5f, 2.9f, rgb(0xB0482F));
            box(v, {1.8f, c.hi.y + 0.5f, -1.6f}, {2.5f, c.hi.y + 2.6f, -0.9f}, brick);
            box(v, {1.7f, c.hi.y + 2.6f, -1.7f}, {2.6f, c.hi.y + 2.8f, -0.8f}, rgb(0x4A4440));
            box(v, {-2.8f, 0, 2.38f}, {-1.6f, 2.2f, 2.46f}, door);
            pane(0.0f, 2.8f, 0.9f, 2.2f, c.hi.z);
            for (int i = 0; i < 7; ++i) {
                const float x0 = c.lo.x - 0.1f + static_cast<float>(i) * 1.05f;
                box(v, {x0, 2.55f, 2.4f}, {x0 + 1.05f, 2.7f, 3.7f}, i % 2 ? rgb(0xFBF4E6) : rgb(0xE9822E));
            }
            box(v, {-1.0f, 3.1f, 2.5f}, {1.0f, 3.6f, 2.62f}, rgb(0x5A4636));
            cylinder(v, {0, 3.18f, 2.62f}, 0.3f, 0.3f, 0.06f, 12, crust);
            for (const float x : {0.2f, 2.0f}) {
                box(v, {x, 0, 2.9f}, {x + 0.8f, 0.7f, 3.5f}, sack);
                box(v, {x + 0.1f, 0.7f, 3.0f}, {x + 0.7f, 0.85f, 3.4f}, crust);
            }
        }
        civic(kCivic[11].mesh);

        // restaurant: dark teal frontage with a long window and a green canopy; tables with umbrellas on the pavement
        {
            const Rgb teal = rgb(0x3F6F6C), cream = rgb(0xF2EBDD), timber = rgb(0x8A5A36);
            const auto& c = kCivic[12];
            box(v, c.lo, c.hi, teal);
            box(v, {c.lo.x - 0.15f, c.hi.y, c.lo.z - 0.15f}, {c.hi.x + 0.15f, c.hi.y + 0.3f, c.hi.z + 0.15f}, rgb(0x2C4D4B));
            box(v, {1.4f, 0, 2.38f}, {2.6f, 2.3f, 2.46f}, door);
            pane(-3.7f, 0.9f, 0.8f, 2.3f, c.hi.z);
            box(v, {c.lo.x, 2.55f, 2.4f}, {c.hi.x, 2.7f, 3.4f}, rgb(0x3E8E5A));
            box(v, {-2.8f, 3.55f, 2.3f}, {-0.6f, 4.1f, 2.45f}, cream);
            for (const float x : {-3.4f, -1.2f, 1.0f}) {
                const float z = 4.3f;
                cylinder(v, {x, 0, z}, 0.07f, 0.07f, 1.7f, 6, rgb(0x6F6A62));
                cylinder(v, {x, 1.7f, z}, 1.05f, 0.06f, 0.4f, 12, x > 0 ? rgb(0xD9534F) : cream, false);
                cylinder(v, {x, 0.62f, z}, 0.5f, 0.5f, 0.07f, 12, timber);
                for (const float dx : {-0.9f, 0.9f}) box(v, {x + dx - 0.18f, 0, z - 0.18f}, {x + dx + 0.18f, 0.45f, z + 0.18f}, timber);
            }
        }
        civic(kCivic[12].mesh);

        // shop: pale blue front dominated by a display window with mannequins, flat roof with a sign board and a blue canopy
        {
            const Rgb paint = rgb(0xC6D3EA), navy = rgb(0x2F4F8F);
            const auto& c = kCivic[13];
            box(v, c.lo, c.hi, paint);
            box(v, {c.lo.x - 0.2f, c.hi.y, c.lo.z - 0.2f}, {c.hi.x + 0.2f, c.hi.y + 0.25f, c.hi.z + 0.25f}, rgb(0x8F9AB0));
            const Rgb cream = rgb(0xF2EBDD);
            // A navy band on every wall and a cube sign on the roof keep the shop recognizable from any side.
            box(v, {c.lo.x - 0.06f, 2.75f, c.hi.z}, {c.hi.x + 0.06f, 3.15f, c.hi.z + 0.06f}, navy);
            box(v, {c.lo.x - 0.06f, 2.75f, c.lo.z - 0.06f}, {c.hi.x + 0.06f, 3.15f, c.lo.z}, navy);
            box(v, {c.lo.x - 0.06f, 2.75f, c.lo.z}, {c.lo.x, 3.15f, c.hi.z}, navy);
            box(v, {c.hi.x, 2.75f, c.lo.z}, {c.hi.x + 0.06f, 3.15f, c.hi.z}, navy);
            const float top = c.hi.y + 0.25f;
            box(v, {-0.9f, top, -0.9f}, {0.9f, top + 1.3f, 0.9f}, navy);
            box(v, {-0.7f, top + 0.35f, 0.9f}, {0.7f, top + 0.95f, 0.96f}, cream);
            box(v, {-0.7f, top + 0.35f, -0.96f}, {0.7f, top + 0.95f, -0.9f}, cream);
            box(v, {0.9f, top + 0.35f, -0.7f}, {0.96f, top + 0.95f, 0.7f}, cream);
            box(v, {-0.96f, top + 0.35f, -0.7f}, {-0.9f, top + 0.95f, 0.7f}, cream);
            for (const float x : {c.lo.x, c.hi.x - 0.1f}) box(v, {x - 0.02f, 0.5f, -1.2f}, {x + 0.12f, 2.3f, 1.2f}, glass);
            pane(-3.0f, 0.6f, 0.4f, 2.5f, c.hi.z);
            box(v, {1.3f, 0, 2.38f}, {2.5f, 2.4f, 2.46f}, navy);
            box(v, {c.lo.x, 2.65f, 2.4f}, {c.hi.x, 2.8f, 3.5f}, navy);
            const std::array<Rgb, 3> cloth = {rgb(0xD9534F), rgb(0xF2C94C), rgb(0x6FA34A)};
            for (int i = 0; i < 3; ++i) {
                const float x = -2.5f + static_cast<float>(i) * 1.1f;
                box(v, {x - 0.04f, 0.0f, 2.62f}, {x + 0.04f, 1.0f, 2.7f}, rgb(0x6F6A62));
                box(v, {x - 0.28f, 1.0f, 2.54f}, {x + 0.28f, 1.9f, 2.78f}, cloth[static_cast<std::size_t>(i)]);
                box(v, {x - 0.12f, 1.9f, 2.6f}, {x + 0.12f, 2.15f, 2.72f}, rgb(0xE6D5C0));
            }
            for (const float x : {-3.2f, 3.0f}) box(v, {x, 0, 2.9f}, {x + 0.5f, 0.8f, 3.4f}, rgb(0x8A5A36));
        }
        civic(kCivic[13].mesh);
    }

    const Composed* composed_of(const std::string& kind, std::uint32_t id) const {
        const auto it = composed.find(kind);
        if (it == composed.end() || it->second.empty()) return nullptr;
        return &it->second[(id * 7u + id / 5u) % it->second.size()];
    }

    void set_recipes(const std::vector<view::BuildingMaterials>& list) {
        recipes.clear();
        composed.clear();
        constexpr std::uint32_t kVariants = 6;
        for (const auto& m : list) {
            const BuildingRecipe r{m.wood, m.stone, m.brick, m.flats};
            recipes[m.kind] = r;
            if (!composed_kind(m.kind)) continue;
            auto& out = composed[m.kind];
            for (std::uint32_t k = 0; k < kVariants; ++k) {
                ComposedBuilding b = compose_building(m.kind, r, k);
                const int id = add_mesh("@" + m.kind + "#" + std::to_string(k), b.mesh);
                meshes[static_cast<std::size_t>(id)].cutaway = true;
                meshes[static_cast<std::size_t>(id)].natural = 0.06f;
                out.push_back({id, b.lo, b.hi});
            }
        }
    }

    void upload_heights() {
        if (!heights_tex) GenTextures(1, &heights_tex);
        BindTexture(TEXTURE_2D, heights_tex);
        PixelStorei(UNPACK_ALIGNMENT, 4);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(R32F), w + 1, h + 1, 0, RED, FLOAT, corners.data());
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_EDGE));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_EDGE));
    }

    void upload_occupancy() {
        if (!occupancy_tex) GenTextures(1, &occupancy_tex);
        BindTexture(TEXTURE_2D, occupancy_tex);
        PixelStorei(UNPACK_ALIGNMENT, 1);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(R8), w, h, 0, RED, UNSIGNED_BYTE, occupancy.data());
        PixelStorei(UNPACK_ALIGNMENT, 4);
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(NEAREST));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(NEAREST));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_EDGE));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_EDGE));
    }

    // A building's windows are lit by the people awake inside it: one person lights a third of them, three all.
    void update_occupancy(const view::Frame& f) {
        if (roofed_tile.size() != terrain.size()) return;
        std::vector<std::uint8_t> now(terrain.size(), 0);
        for (const auto& a : f.agents) {
            if (!a.alive || a.action == "sleep" || a.x < 0 || a.y < 0 || a.x >= w || a.y >= h) continue;
            const std::size_t i = static_cast<std::size_t>(a.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(a.x);
            if (roofed_tile[i]) now[i] = static_cast<std::uint8_t>(std::min(255, now[i] + 85));
        }
        if (now == occupancy) return;
        occupancy = std::move(now);
        upload_occupancy();
    }

    // Street lamps stand on the verge of paved roads, every third tile.
    void place_lamps() {
        clear_layer(Fixtures);
        lamps.clear();
        const int lamp = mesh("@lamp");
        if (lamp < 0 || road.empty()) return;
        for (int ty = 0; ty < h; ++ty)
            for (int tx = 0; tx < w; ++tx) {
                const std::size_t i = static_cast<std::size_t>(ty) * static_cast<std::size_t>(w) + static_cast<std::size_t>(tx);
                if (road[i] != 2 || terrain[i] == Water || (!roundabout.empty() && roundabout[i] != 0) || (tx + 2 * ty) % 3 != 0) continue;
                const float x = (static_cast<float>(tx) + 0.5f) * kTile + 3.9f, z = (static_cast<float>(ty) + 0.5f) * kTile + 3.9f;
                const V3 at{x, height_at(x, z), z};
                const float facing = -2.356f;
                add(lamp, Fixtures, place(at, facing, {1, 1, 1}), {1, 1, 1}, 0.0f);
                lamps.push_back(at + V3{std::sin(facing) * 0.7f, 4.15f, std::cos(facing) * 0.7f});
            }
    }

    void init(const std::filesystem::path& pack) {
        const char* missing = nullptr;
        if (!gl::load(&missing)) throw std::runtime_error(std::string("OpenGL 3.3 entry point missing: ") + missing);
        GLint major = 0, minor = 0;
        GetIntegerv(MAJOR_VERSION, &major);
        GetIntegerv(MINOR_VERSION, &minor);
        if (major * 10 + minor < 33) throw std::runtime_error("OpenGL 3.3 is required for the 3D map");
        GLint max_samples = 0;
        GetIntegerv(MAX_SAMPLES, &max_samples);
        samples = std::clamp(max_samples, 1, 4);
        prog = program(shaders::kVertex, shaders::kFragment);
        depth_prog = program(shaders::kDepthVertex, shaders::kDepthFragment);
        ao_prog = program(shaders::kFullscreen, shaders::kOcclusion);
        comp_prog = program(shaders::kFullscreen, shaders::kComposite);
        GenVertexArrays(1, &empty_vao);
        GenTextures(1, &shadow_tex);
        BindTexture(TEXTURE_2D, shadow_tex);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(DEPTH_COMPONENT24), kShadowSize, kShadowSize, 0, DEPTH_COMPONENT, FLOAT, nullptr);
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_BORDER));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_BORDER));
        const float border[4] = {1, 1, 1, 1};
        TexParameterfv(TEXTURE_2D, TEXTURE_BORDER_COLOR, border);
        TexParameteri(TEXTURE_2D, TEXTURE_COMPARE_MODE, static_cast<GLint>(COMPARE_REF_TO_TEXTURE));
        TexParameteri(TEXTURE_2D, TEXTURE_COMPARE_FUNC, static_cast<GLint>(LEQUAL));
        GenFramebuffers(1, &shadow_fbo);
        BindFramebuffer(FRAMEBUFFER, shadow_fbo);
        FramebufferTexture2D(FRAMEBUFFER, DEPTH_ATTACHMENT, TEXTURE_2D, shadow_tex, 0);
        DrawBuffer(NONE);
        ReadBuffer(NONE);
        if (CheckFramebufferStatus(FRAMEBUFFER) != FRAMEBUFFER_COMPLETE) throw std::runtime_error("shadow framebuffer is incomplete");
        BindFramebuffer(FRAMEBUFFER, 0);
        load_pack(pack);
        build_procedural();
    }

    void resize(int fw, int fh) {
        if (fw == fb_w && fh == fb_h) return;
        fb_w = fw;
        fb_h = fh;
        if (!msaa_fbo) {
            GenFramebuffers(1, &msaa_fbo);
            GenRenderbuffers(1, &msaa_color);
            GenRenderbuffers(1, &msaa_depth);
            GenFramebuffers(1, &out_fbo);
            GenTextures(1, &out_tex);
            GenFramebuffers(1, &resolve_fbo);
            GenTextures(1, &hdr_tex);
            GenTextures(1, &depth_tex);
            GenFramebuffers(1, &ao_fbo);
            GenTextures(1, &ao_tex);
        }
        auto texture = [](GLuint t, GLenum internal, int tw, int th, GLenum format, GLenum type, GLenum filter) {
            BindTexture(TEXTURE_2D, t);
            TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(internal), tw, th, 0, format, type, nullptr);
            TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(filter));
            TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(filter));
            TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_EDGE));
            TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_EDGE));
        };
        texture(hdr_tex, RGBA16F, fw, fh, RGBA, HALF_FLOAT, LINEAR);
        texture(depth_tex, DEPTH24_STENCIL8, fw, fh, DEPTH_STENCIL, UNSIGNED_INT_24_8, NEAREST);
        BindFramebuffer(FRAMEBUFFER, resolve_fbo);
        FramebufferTexture2D(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, hdr_tex, 0);
        FramebufferTexture2D(FRAMEBUFFER, DEPTH_STENCIL_ATTACHMENT, TEXTURE_2D, depth_tex, 0);
        texture(ao_tex, R8, std::max(1, fw / 2), std::max(1, fh / 2), RED, UNSIGNED_BYTE, LINEAR);
        BindFramebuffer(FRAMEBUFFER, ao_fbo);
        FramebufferTexture2D(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, ao_tex, 0);
        BindRenderbuffer(RENDERBUFFER, msaa_color);
        RenderbufferStorageMultisample(RENDERBUFFER, samples, RGBA16F, fw, fh);
        BindRenderbuffer(RENDERBUFFER, msaa_depth);
        RenderbufferStorageMultisample(RENDERBUFFER, samples, DEPTH24_STENCIL8, fw, fh);
        BindFramebuffer(FRAMEBUFFER, msaa_fbo);
        FramebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT0, RENDERBUFFER, msaa_color);
        FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_STENCIL_ATTACHMENT, RENDERBUFFER, msaa_depth);
        BindTexture(TEXTURE_2D, out_tex);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), fw, fh, 0, RGBA, UNSIGNED_BYTE, nullptr);
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
        BindFramebuffer(FRAMEBUFFER, out_fbo);
        FramebufferTexture2D(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, out_tex, 0);
        BindFramebuffer(FRAMEBUFFER, 0);
    }

    // ---- terrain ------------------------------------------------------------------------------------------

    static float base_height(int t) {
        switch (t) {
            case Water: return -2.6f;
            case Forest: return 0.6f;
            case Rock: return 3.4f;
            case Berry: return 0.25f;
            case Field: return 0.05f;
            default: return 0.0f;
        }
    }

    float corner_h(int cx, int cy) const {
        cx = std::clamp(cx, 0, w);
        cy = std::clamp(cy, 0, h);
        return corners[static_cast<std::size_t>(cy) * static_cast<std::size_t>(w + 1) + static_cast<std::size_t>(cx)];
    }

    V3 corner(int cx, int cy) const { return {static_cast<float>(cx) * kTile, corner_h(cx, cy), static_cast<float>(cy) * kTile}; }

    int terrain_at(int tx, int ty) const { return terrain[static_cast<std::size_t>(ty) * static_cast<std::size_t>(w) + static_cast<std::size_t>(tx)]; }

    // Ground height under a point, on the same triangles the terrain mesh draws.
    float height_at(float x, float z) const {
        if (w == 0) return 0;
        const float fx = std::clamp(x / kTile, 0.0f, static_cast<float>(w) - 0.001f);
        const float fz = std::clamp(z / kTile, 0.0f, static_cast<float>(h) - 0.001f);
        const int tx = static_cast<int>(fx), tz = static_cast<int>(fz);
        const float u = fx - static_cast<float>(tx), v = fz - static_cast<float>(tz);
        const float a = corner_h(tx, tz), b = corner_h(tx + 1, tz), c = corner_h(tx + 1, tz + 1), d = corner_h(tx, tz + 1);
        if (u >= v) return a + (b - a) * u + (c - b) * v;
        return a + (c - d) * u + (d - a) * v;
    }

    Rgb tile_color(int tx, int ty) const {
        const int t = terrain_at(tx, ty);
        Rgb c = kTop[static_cast<std::size_t>(t)];
        if (t == Grass || t == Berry) {
            const float patch = (noise(static_cast<float>(tx) * 0.12f + 20, static_cast<float>(ty) * 0.12f, 5) + 1) * 0.5f;
            c = mix(c, rgb(0x8E9058), std::clamp(patch - 0.35f, 0.0f, 1.0f) * 0.5f);
        }
        const float j = (hash(tx, ty, 7) - 0.5f) * 0.03f;
        return {std::clamp(c.r + j, 0.0f, 1.0f), std::clamp(c.g + j, 0.0f, 1.0f), std::clamp(c.b + j, 0.0f, 1.0f)};
    }

    // Meadow, forest floor and berry patches blend into each other; water, rock and fields keep a crisp edge.
    static int blend_family(int t) { return t == Grass || t == Forest || t == Berry ? 0 : t + 1; }

    Rgb corner_color(int cx, int cy, int family) const {
        float r = 0, g = 0, b = 0;
        int n = 0;
        for (int dy = -1; dy <= 0; ++dy)
            for (int dx = -1; dx <= 0; ++dx) {
                const int tx = cx + dx, ty = cy + dy;
                if (tx < 0 || ty < 0 || tx >= w || ty >= h || blend_family(terrain_at(tx, ty)) != family) continue;
                const Rgb c = tile_color(tx, ty);
                r += c.r, g += c.g, b += c.b;
                ++n;
            }
        const float k = 1.0f / static_cast<float>(std::max(n, 1));
        return {r * k, g * k, b * k};
    }

    void compute_corners() {
        corners.assign(static_cast<std::size_t>(w + 1) * static_cast<std::size_t>(h + 1), 0.0f);
        for (int cy = 0; cy <= h; ++cy)
            for (int cx = 0; cx <= w; ++cx) {
                float sum = 0;
                int n = 0, water = 0, rock = 0;
                for (int dy = -1; dy <= 0; ++dy)
                    for (int dx = -1; dx <= 0; ++dx) {
                        const int tx = cx + dx, ty = cy + dy;
                        if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
                        const int t = terrain_at(tx, ty);
                        sum += base_height(t);
                        ++n;
                        water += t == Water;
                        rock += t == Rock;
                    }
                float hgt = sum / static_cast<float>(std::max(n, 1)) + noise(static_cast<float>(cx) * 0.14f, static_cast<float>(cy) * 0.14f, 1) * 0.25f;
                if (water > 0) hgt = std::min(hgt, -0.95f - 0.35f * static_cast<float>(water));
                if (rock == n && n > 0) hgt += (noise(static_cast<float>(cx) * 0.4f + 50, static_cast<float>(cy) * 0.4f, 2) + 0.6f) * 2.4f;
                corners[static_cast<std::size_t>(cy) * static_cast<std::size_t>(w + 1) + static_cast<std::size_t>(cx)] = hgt;
            }
    }

    void wall(std::vector<Vtx>& v, V3 a, V3 b, V3 out_normal) {
        a.y = std::max(a.y, kWater);
        b.y = std::max(b.y, kWater);
        const V3 a2{a.x, kBaseDepth, a.z}, b2{b.x, kBaseDepth, b.z};
        const Rgb top = rgb(0x6E5B48), bottom = rgb(0x3E352D);
        const std::uint8_t tc[3] = {static_cast<std::uint8_t>(top.r * 255), static_cast<std::uint8_t>(top.g * 255), static_cast<std::uint8_t>(top.b * 255)};
        const std::uint8_t bc[3] = {static_cast<std::uint8_t>(bottom.r * 255), static_cast<std::uint8_t>(bottom.g * 255), static_cast<std::uint8_t>(bottom.b * 255)};
        auto put = [&](V3 p, const std::uint8_t* c) { v.push_back(Vtx{{p.x, p.y, p.z}, {out_normal.x, out_normal.y, out_normal.z}, {c[0], c[1], c[2], 255}}); };
        put(a, tc), put(b, tc), put(b2, bc);
        put(a, tc), put(b2, bc), put(a2, bc);
    }

    bool joins_road(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        return road[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] != 0;
    }

    // Each road tile draws a pad and half a strip toward every road neighbour; the neighbour draws the other half.
    // A diagonal step is drawn only where no square corner links the two tiles, so a crossing stays square instead of
    // growing a diamond; the ring of road around a plaza is drawn as one circle.
    void add_roads(std::vector<Vtx>& v, int x0, int y0) const {
        if (road.empty()) return;
        auto strip = [&](V3 p, V3 q, float half, Rgb col, float lift) {
            auto lifted = [&](float x, float z) { return V3{x, height_at(x, z) + lift, z}; };
            const V3 d = normalize(V3{q.x - p.x, 0, q.z - p.z});
            const V3 s{-d.z * half, 0, d.x * half};
            const V3 a = lifted(p.x + s.x, p.z + s.z), b = lifted(q.x + s.x, q.z + s.z);
            const V3 c = lifted(q.x - s.x, q.z - s.z), e = lifted(p.x - s.x, p.z - s.z);
            tri(v, a, b, c, col, true);
            tri(v, a, c, e, col, true);
        };
        auto annulus = [&](V3 c, float r0, float r1, Rgb col, float lift) {
            constexpr int kSegs = 64;
            auto at = [&](float a, float r) {
                const float x = c.x + std::cos(a) * r, z = c.z + std::sin(a) * r;
                return V3{x, height_at(x, z) + lift, z};
            };
            for (int k = 0; k < kSegs; ++k) {
                const float a0 = static_cast<float>(k) / kSegs * 2 * std::numbers::pi_v<float>, a1 = static_cast<float>(k + 1) / kSegs * 2 * std::numbers::pi_v<float>;
                tri(v, at(a0, r0), at(a1, r0), at(a1, r1), col, true);
                tri(v, at(a0, r0), at(a1, r1), at(a0, r1), col, true);
            }
        };
        auto ring_at = [&](int x, int y) {
            return x >= 0 && y >= 0 && x < w && y < h ? roundabout[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] : std::uint8_t{0};
        };
        const Rgb kerb = rgb(0xA8A399), asphalt = rgb(0x5B5A57);
        for (int ty = y0; ty < std::min(y0 + kChunk, h); ++ty)
            for (int tx = x0; tx < std::min(x0 + kChunk, w); ++tx) {
                const V3 mid{(static_cast<float>(tx) + 0.5f) * kTile, 0, (static_cast<float>(ty) + 0.5f) * kTile};
                if (ring_at(tx, ty) == 2) {
                    annulus(mid, kIslandKerb, kRingInner, kerb, 0.08f);
                    annulus(mid, kRingInner - 0.01f, kRingOuter, asphalt, 0.12f);
                    annulus(mid, kRingOuter - 0.01f, kRingKerb, kerb, 0.08f);
                }
                const std::uint8_t level = road[static_cast<std::size_t>(ty) * static_cast<std::size_t>(w) + static_cast<std::size_t>(tx)];
                if (level == 0 || terrain_at(tx, ty) == Water) continue;
                const bool paved = level == 2;
                const Rgb col = paved ? asphalt : rgb(0x8E7A5E);
                const float half = paved ? 2.3f : 1.1f;
                auto both = [&](V3 p, V3 q) {
                    if (paved) strip(p, q, half + 1.1f, kerb, 0.08f);
                    strip(p, q, half, col, 0.12f);
                };
                if (ring_at(tx, ty) == 1) {
                    // The circle is the ring; a ring tile only carries the streets that leave it.
                    for (const auto [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                        if (joins_road(tx + dx, ty + dy) && ring_at(tx + dx, ty + dy) == 0)
                            both(mid, mid + V3{static_cast<float>(dx) * kTile * 0.5f, 0, static_cast<float>(dy) * kTile * 0.5f});
                    continue;
                }
                both(mid - V3{half, 0, 0}, mid + V3{half, 0, 0});
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if ((dx == 0 && dy == 0) || !joins_road(tx + dx, ty + dy)) continue;
                        if (dx != 0 && dy != 0 && (joins_road(tx + dx, ty) || joins_road(tx, ty + dy))) continue;
                        both(mid, mid + V3{static_cast<float>(dx) * kTile * 0.5f, 0, static_cast<float>(dy) * kTile * 0.5f});
                    }
            }
    }

    void build_chunk(int i) {
        const int cols = (w + kChunk - 1) / kChunk;
        const int x0 = (i % cols) * kChunk, y0 = (i / cols) * kChunk;
        std::vector<Vtx> v;
        for (int ty = y0; ty < std::min(y0 + kChunk, h); ++ty)
            for (int tx = x0; tx < std::min(x0 + kChunk, w); ++tx) {
                const int fam = blend_family(terrain_at(tx, ty));
                const V3 a = corner(tx, ty), b = corner(tx + 1, ty), c = corner(tx + 1, ty + 1), d = corner(tx, ty + 1);
                const Rgb ca = corner_color(tx, ty, fam), cb = corner_color(tx + 1, ty, fam);
                const Rgb cc = corner_color(tx + 1, ty + 1, fam), cd = corner_color(tx, ty + 1, fam);
                tri_shaded(v, a, b, c, ca, cb, cc);
                tri_shaded(v, a, c, d, ca, cc, cd);
                if (ty == 0) wall(v, a, b, {0, 0, -1});
                if (ty == h - 1) wall(v, d, c, {0, 0, 1});
                if (tx == 0) wall(v, a, d, {-1, 0, 0});
                if (tx == w - 1) wall(v, b, c, {1, 0, 0});
            }
        add_roads(v, x0, y0);
        const int id = add_mesh("@chunk" + std::to_string(i), v);
        Mesh& m = meshes[static_cast<std::size_t>(id)];
        m.kind = shaders::Ground;
        m.natural = 0;
        m.layers[Ground] = {Inst{M4::identity().m, {1, 1, 1, 0}}};
        m.dirty = true;
        chunk_mesh[static_cast<std::size_t>(i)] = id;
    }

    void clear_layer(Layer layer) {
        for (auto& m : meshes) {
            if (!m.layers[layer].empty()) m.dirty = true;
            m.layers[layer].clear();
        }
    }

    void add(int mesh_id, Layer layer, const M4& m, Rgb tint = {1, 1, 1}, float contact = 1.0f) {
        if (mesh_id < 0) return;
        Mesh& me = meshes[static_cast<std::size_t>(mesh_id)];
        me.layers[layer].push_back(Inst{m.m, {tint.r, tint.g, tint.b, contact + (layer == Buildings ? opening : 0.0f)}});
        me.dirty = true;
    }

    // Random spot inside a tile, seeded by the tile so the same world always looks the same.
    V3 spot(int tx, int ty, int k, float spread) const {
        const float x = (static_cast<float>(tx) + 0.5f) * kTile + (hash(tx, ty, k * 3 + 1) - 0.5f) * spread;
        const float z = (static_cast<float>(ty) + 0.5f) * kTile + (hash(tx, ty, k * 3 + 2) - 0.5f) * spread;
        return {x, height_at(x, z) - 0.05f, z};
    }

    void put_model(const std::string& name, Layer layer, V3 at, float yaw_rad, float meters, bool by_height) {
        const int id = mesh(name);
        if (id < 0) return;
        const Mesh& m = meshes[static_cast<std::size_t>(id)];
        const float s = meters / (by_height ? m.height() : m.footprint());
        add(id, layer, place(at, yaw_rad, {s, s, s}));
    }

    // A plank floor over the building's footprint, inset from the walls; `meters` 0 keeps the model's own size.
    void put_floor(const std::string& name, V3 at, float yaw_rad, float meters) {
        const int id = mesh(name);
        if (id < 0) return;
        const Mesh& m = meshes[static_cast<std::size_t>(id)];
        put_floor(at, yaw_rad, meters > 0 ? meters / m.footprint() : 1.0f, m.lo, m.hi);
    }

    void put_floor(V3 at, float yaw_rad, float s, V3 lo, V3 hi) {
        const float inset = 0.3f / s;
        const V3 extent{hi.x - lo.x - 2 * inset, kFloorTop / s, hi.z - lo.z - 2 * inset};
        const V3 centre{(lo.x + hi.x) * 0.5f, lo.y, (lo.z + hi.z) * 0.5f};
        add(mesh("@floor"), Buildings, place(at, yaw_rad, {s, s, s}) * translate(centre) * place({}, 0, extent), {1, 1, 1}, 0.0f);
    }

    void build_world(const view::Frame& f) {
        w = f.width;
        h = f.height;
        terrain = f.terrain;
        road = f.road;
        roundabout.assign(road.size(), 0);
        for (const auto& b : f.buildings) {
            if (b.kind != "plaza") continue;
            bool ringed = true;
            for (int dy = -1; dy <= 1 && ringed; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if ((dx != 0 || dy != 0) && !joins_road(b.x + dx, b.y + dy)) ringed = false;
            if (!ringed) continue;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    roundabout[static_cast<std::size_t>(b.y + dy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x + dx)] = dx == 0 && dy == 0 ? 2 : 1;
        }
        compute_corners();
        for (auto& m : meshes)
            for (auto& l : m.layers) l.clear();
        const int chunks = ((w + kChunk - 1) / kChunk) * ((h + kChunk - 1) / kChunk);
        chunk_mesh.assign(static_cast<std::size_t>(chunks), -1);
        chunk_dirty.assign(static_cast<std::size_t>(chunks), false);
        for (int i = 0; i < chunks; ++i) build_chunk(i);
        std::vector<Vtx> water;
        const float W = static_cast<float>(w) * kTile, H = static_cast<float>(h) * kTile;
        tri(water, {0, kWater, 0}, {W, kWater, 0}, {W, kWater, H}, rgb(0x2E8FC8), true);
        tri(water, {0, kWater, 0}, {W, kWater, H}, {0, kWater, H}, rgb(0x2E8FC8), true);
        const int water_id = add_mesh("@water", water, false);
        meshes[static_cast<std::size_t>(water_id)].kind = shaders::Water;
        add(water_id, Ground, M4::identity(), {1, 1, 1}, 0.0f);
        upload_heights();
        if (!terrain_tex) GenTextures(1, &terrain_tex);
        BindTexture(TEXTURE_2D, terrain_tex);
        PixelStorei(UNPACK_ALIGNMENT, 1);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(R8), w, h, 0, RED, UNSIGNED_BYTE, terrain.data());
        PixelStorei(UNPACK_ALIGNMENT, 4);
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(NEAREST));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(NEAREST));
        occupancy.assign(terrain.size(), 0);
        upload_occupancy();
        place_lamps();
        building_ids.clear();
        building_tile.assign(terrain.size(), false);
        crop_sig.clear();
        sync_buildings(f, true);
        scatter_static();
        scatter_crops(f);
    }

    void scatter_static() {
        static constexpr std::array<const char*, 7> rocks = {"rock_largeA", "rock_largeB", "rock_largeC", "rock_largeD", "rock_tallA", "rock_tallB", "rock_tallC"};
        static constexpr std::array<const char*, 3> tufts = {"grass_large", "grass", "grass_leafsLarge"};
        static constexpr std::array<const char*, 5> flowers = {"flower_redA", "flower_yellowA", "flower_purpleA", "flower_yellowB", "flower_redB"};
        static constexpr std::array<const char*, 6> lone = {"@tree-b#0", "@tree-b#1", "@tree-b#2", "@tree-t#0", "@tree-b#3", "@tree-t#1"};
        clear_layer(Scenery);
        for (int ty = 0; ty < h; ++ty)
            for (int tx = 0; tx < w; ++tx) {
                const auto i = static_cast<std::size_t>(ty) * static_cast<std::size_t>(w) + static_cast<std::size_t>(tx);
                if (building_tile[i]) continue;
                const int t = terrain[i];
                if (t == Rock) {
                    const int n = 2 + static_cast<int>(hash(tx, ty, 11) * 2);
                    for (int k = 0; k < n; ++k)
                        put_model(pick(rocks, hash(tx, ty, 20 + k)), Scenery, spot(tx, ty, k, 7),
                                  hash(tx, ty, 90 + k) * 6.283f, 3.0f + hash(tx, ty, 30 + k) * 3.5f, false);
                } else if (t == Grass) {
                    const int n = static_cast<int>(hash(tx, ty, 12) * 3);
                    for (int k = 0; k < n; ++k) {
                        const int id = mesh(pick(tufts, hash(tx, ty, 40 + k)));
                        const float s = 2.2f + hash(tx, ty, 50 + k) * 1.2f;
                        add(id, Scenery, place(spot(tx, ty, 10 + k, 9), hash(tx, ty, 91 + k) * 6.283f, {s, s, s}), {1, 1, 1}, 0.0f);
                    }
                    if (hash(tx, ty, 13) < 0.22f) {
                        const int id = mesh(pick(flowers, hash(tx, ty, 60)));
                        for (int k = 0; k < 3; ++k) add(id, Scenery, place(spot(tx, ty, 20 + k, 6), hash(tx, ty, 95 + k) * 6.283f, {2.2f, 2.2f, 2.2f}));
                    }
                    if (hash(tx, ty, 14) < 0.035f)
                        put_model(pick(lone, hash(tx, ty, 61)), Scenery, spot(tx, ty, 30, 5),
                                  hash(tx, ty, 97) * 6.283f, 6.0f + hash(tx, ty, 62) * 3.0f, true);
                }
            }
    }

    float ratio(const view::Frame& f, std::size_t i) const {
        if (i >= f.capacity.size() || f.capacity[i] == 0) return 1.0f;
        return std::clamp(static_cast<float>(f.amount[i]) / static_cast<float>(f.capacity[i]), 0.0f, 1.0f);
    }

    // Trees, berries and crops follow what is left to harvest.
    void scatter_crops(const view::Frame& f) {
        static constexpr std::array<const char*, 8> trees = {"@tree-b#0", "@tree-b#1", "@tree-b#2", "@tree-b#3", "@tree-c#0", "@tree-c#1", "@tree-t#0", "@tree-t#2"};
        static constexpr std::array<const char*, 3> bushes = {"@bush#0", "@bush#1", "@bush#2"};
        std::vector<int> sig(terrain.size(), 0);
        for (std::size_t i = 0; i < terrain.size(); ++i)
            if (terrain[i] == Forest || terrain[i] == Berry || terrain[i] == Field) sig[i] = static_cast<int>(ratio(f, i) * 4.0f + 0.999f);
        if (sig == crop_sig) return;
        crop_sig = std::move(sig);
        clear_layer(Crops);
        const int berry = mesh("@berry");
        for (int ty = 0; ty < h; ++ty)
            for (int tx = 0; tx < w; ++tx) {
                const auto i = static_cast<std::size_t>(ty) * static_cast<std::size_t>(w) + static_cast<std::size_t>(tx);
                if (building_tile[i]) continue;
                const int t = terrain[i];
                const float r = ratio(f, i);
                if (t == Forest) {
                    const int full = 4 + static_cast<int>(hash(tx, ty, 1) * 2);
                    const int alive = static_cast<int>(std::ceil(static_cast<float>(full) * r));
                    for (int k = 0; k < full; ++k) {
                        if (k < alive)
                            put_model(pick(trees, hash(tx, ty, 100 + k)), Crops, spot(tx, ty, 40 + k, 8),
                                      hash(tx, ty, 140 + k) * 6.283f, 7.0f + hash(tx, ty, 120 + k) * 5.0f, true);
                        else put_model("stump_round", Crops, spot(tx, ty, 40 + k, 8), hash(tx, ty, 140 + k) * 6.283f, 0.9f, false);
                    }
                    put_model(pick(bushes, hash(tx, ty, 2)), Crops, spot(tx, ty, 60, 8), 0, 1.3f, true);
                } else if (t == Berry) {
                    for (int k = 0; k < 5; ++k) {
                        const float hgt = 1.3f + hash(tx, ty, 210 + k) * 0.7f;
                        const V3 at = spot(tx, ty, 70 + k, 7.5f);
                        put_model(bushes[static_cast<std::size_t>(hash(tx, ty, 200 + k) * 2)], Crops, at, hash(tx, ty, 220 + k) * 6.283f, hgt, true);
                        const int n = static_cast<int>(r * 4.0f + 0.5f);
                        for (int b = 0; b < n; ++b) {
                            const V3 off{(hash(tx, ty, 300 + k * 7 + b) - 0.5f) * 1.6f, hgt * (0.45f + 0.4f * hash(tx, ty, 320 + k * 7 + b)),
                                         (hash(tx, ty, 340 + k * 7 + b) - 0.5f) * 1.6f};
                            add(berry, Crops, place(at + off, 0, {1, 1, 1}), {1, 1, 1}, 0.0f);
                        }
                    }
                } else if (t == Field) {
                    const bool corn = hash(tx, ty, 3) < 0.5f;
                    const char* stage = r < 0.25f ? "crops_dirtRow" : r < 0.6f ? (corn ? "crops_cornStageB" : "crops_wheatStageA") : (corn ? "crops_cornStageD" : "crops_wheatStageB");
                    const int id = mesh(stage);
                    if (id < 0) continue;
                    const Mesh& m = meshes[static_cast<std::size_t>(id)];
                    const float fs = 2.3f / m.footprint();
                    const float ys = std::string_view(stage) == "crops_dirtRow" ? fs : 1.4f / m.height();
                    for (int gy = 0; gy < 4; ++gy)
                        for (int gx = 0; gx < 4; ++gx) {
                            const float x = static_cast<float>(tx) * kTile + 1.25f + static_cast<float>(gx) * 2.5f;
                            const float z = static_cast<float>(ty) * kTile + 1.25f + static_cast<float>(gy) * 2.5f;
                            add(id, Crops, place({x, height_at(x, z) - 0.05f, z}, 0, {fs, ys, fs}));
                        }
                }
            }
    }

    // Yaw that turns a +z front toward the best road beside the tile (one tile away, else two), or `fallback` with
    // none; `reach` gets that distance, 0 without a road.
    float facing_road(int x, int y, float fallback, int* reach = nullptr) const {
        static constexpr int kSides[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
        for (int dist = 1; dist <= 2; ++dist) {
            int best = 0;
            float best_yaw = fallback;
            for (const auto& s : kSides) {
                const int nx = x + s[0] * dist, ny = y + s[1] * dist;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                const int r = road[static_cast<std::size_t>(ny) * static_cast<std::size_t>(w) + static_cast<std::size_t>(nx)];
                if (r > best) {
                    best = r;
                    best_yaw = std::atan2(static_cast<float>(s[0]), static_cast<float>(s[1]));
                }
            }
            if (best > 0) {
                if (reach) *reach = dist;
                return best_yaw;
            }
        }
        if (reach) *reach = 0;
        return fallback;
    }

    void sync_buildings(const view::Frame& f, bool force) {
        std::vector<std::uint32_t> now;
        now.reserve(f.buildings.size());
        // Completion is part of the key so a site is redrawn as it grows.
        for (const auto& b : f.buildings)
            now.push_back(b.id * 8u + (b.complete ? 7u : static_cast<std::uint32_t>(std::clamp(b.progress * 6.0f, 0.0f, 6.0f))));
        if (!force && now == building_ids) return;
        const bool rescatter = !force;
        building_ids = std::move(now);
        clear_layer(Buildings);
        doors.clear();
        std::fill(building_tile.begin(), building_tile.end(), false);
        roofed_tile.assign(building_tile.size(), false);
        static constexpr std::string_view letters = "abcdefghijklmnopqrstu";
        for (const auto& b : f.buildings) {
            if (b.x < 0 || b.y < 0 || b.x >= w || b.y >= h) continue;
            building_tile[static_cast<std::size_t>(b.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x)] = true;
            const float lo = std::min({corner_h(b.x, b.y), corner_h(b.x + 1, b.y), corner_h(b.x, b.y + 1), corner_h(b.x + 1, b.y + 1)});
            const V3 at{(static_cast<float>(b.x) + 0.5f) * kTile, lo, (static_cast<float>(b.y) + 0.5f) * kTile};
            const float turn = static_cast<float>(b.id % 4) * std::numbers::pi_v<float> * 0.5f;
            if (!b.complete) {
                // A site: the walls rise with the work done, timber waits beside it.
                const float rise = 0.15f + 0.85f * std::clamp(b.progress, 0.0f, 1.0f);
                const Civic* c = civic_of(b.kind);
                const Composed* made = composed_of(b.kind, b.id);
                const int id = made ? made->mesh : c ? mesh(c->mesh) : b.kind == "storehouse" ? mesh("@storehouse") : b.kind == "well" ? mesh("@well") : mesh("building-type-a#0");
                if (id >= 0) {
                    const Mesh& m = meshes[static_cast<std::size_t>(id)];
                    const float s = b.kind == "house" && !made ? 7.6f / m.footprint() : 1.0f;
                    add(id, Buildings, place(at, turn, {s, s * rise, s}), {0.82f, 0.72f, 0.58f});
                }
                const V3 side{4.6f * std::cos(turn) + 1.0f * std::sin(turn), 0, -4.6f * std::sin(turn) + 1.0f * std::cos(turn)};
                put_model("log_stackLarge", Buildings, at + side, turn, 2.4f, false);
                continue;
            }
            opening = static_cast<std::int64_t>(b.id) == open_building ? 2.0f : 0.0f;
            const std::size_t tile = static_cast<std::size_t>(b.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x);
            if (const Composed* made = composed_of(b.kind, b.id)) {
                int reach = 0;
                const float front = facing_road(b.x, b.y, turn, &reach);
                add(made->mesh, Buildings, place(at, front, {1, 1, 1}));
                put_floor(at, front, 1.0f, made->lo, made->hi);
                const bool lot = b.kind == "house" || b.kind == "house_small" || b.kind == "townhouse";
                if (reach == 1 && lot) add(mesh("@lot"), Buildings, place(at, front, {1, 1, 1}));
                roofed_tile[tile] = true;
                const float out = made->hi.z + 1.0f;
                doors.push_back({b.id, static_cast<int>(tile), at + V3{std::sin(front) * out, 2.2f, std::cos(front) * out}});
                if (b.kind == "storehouse") {
                    const V3 l{-4.3f * std::cos(turn) + 1.2f * std::sin(turn), 0, 4.3f * std::sin(turn) + 1.2f * std::cos(turn)};
                    put_model("log_stackLarge", Buildings, at + l, turn, 2.6f, false);
                } else if (b.kind == "house" && b.id % 3 == 0 && reach != 1) {
                    const V3 side{std::cos(turn) * 4.4f + std::sin(turn) * 4.0f, 0, -std::sin(turn) * 4.4f + std::cos(turn) * 4.0f};
                    put_model("@tree-b#1", Buildings, at + side, 0, 5.5f, true);
                }
                continue;
            }
            if (b.kind == "house") {
                const std::string name = std::string("building-type-") + letters[(b.id * 7) % letters.size()] + "#" + std::to_string((b.id / 3) % 4);
                int reach = 0;
                const float front = facing_road(b.x, b.y, turn, &reach) + kHouseFront;
                put_model(name, Buildings, at, front, 7.6f, false);
                put_floor(name, at, front, 7.6f);
                if (reach == 1) add(mesh("@lot"), Buildings, place(at, front - kHouseFront, {1, 1, 1}));
                roofed_tile[static_cast<std::size_t>(b.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x)] = true;
                if (b.id % 3 == 0) {
                    const V3 side{std::cos(turn) * 3.8f + std::sin(turn) * 3.8f, 0, -std::sin(turn) * 3.8f + std::cos(turn) * 3.8f};
                    put_model("tree-small", Buildings, at + side, 0, 4.5f, true);
                }
            } else if (b.kind == "storehouse") {
                add(mesh("@storehouse"), Buildings, place(at, turn, {1, 1, 1}));
                put_floor("@storehouse", at, turn, 0.0f);
                roofed_tile[static_cast<std::size_t>(b.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x)] = true;
                const V3 l{-4.3f * std::cos(turn) + 1.2f * std::sin(turn), 0, 4.3f * std::sin(turn) + 1.2f * std::cos(turn)};
                put_model("log_stackLarge", Buildings, at + l, turn, 2.6f, false);
            } else if (const Civic* civ = civic_of(b.kind)) {
                int reach = 0;
                const float front = facing_road(b.x, b.y, turn, &reach) + civ->front;
                add(mesh(civ->mesh), Buildings, place(at, front, {1, 1, 1}));
                put_floor(at, front, 1.0f, civ->lo, civ->hi);
                if (reach == 1 && (b.kind == "house_small" || b.kind == "townhouse")) add(mesh("@lot"), Buildings, place(at, front - civ->front, {1, 1, 1}));
                roofed_tile[static_cast<std::size_t>(b.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x)] = true;
            } else if (b.kind == "well") {
                add(mesh("@well"), Buildings, place(at, turn, {1, 1, 1}));
            } else if (b.kind == "plaza") {
                const bool round = !roundabout.empty() && roundabout[static_cast<std::size_t>(b.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(b.x)] == 2;
                add(mesh(round ? "@plaza_round" : "@plaza"), Buildings, place(at, 0, {1, 1, 1}), {1, 1, 1}, 0.0f);
                put_model("statue_obelisk", Buildings, at + V3{0, 0.3f, 0}, 0, 4.6f, true);
                static constexpr std::array<const char*, 4> fl = {"flower_redA", "flower_yellowA", "flower_purpleA", "flower_yellowB"};
                for (int k = 0; k < 4; ++k) {
                    const float a = static_cast<float>(k) * std::numbers::pi_v<float> * 0.5f + std::numbers::pi_v<float> * 0.25f;
                    const V3 c{std::cos(a) * 5.0f, 0.3f, std::sin(a) * 5.0f};
                    put_model(fl[static_cast<std::size_t>(k)], Buildings, at + c, 0, 1.4f, false);
                    put_model("@bush#3", Buildings, at + c * 0.82f, 0, 1.2f, true);
                }
            }
        }
        opening = 0;
        if (rescatter) {
            scatter_static();
            crop_sig.clear();
            scatter_crops(f);
        }
    }

    // Tracks and paved roads come from the world; only chunks whose roads changed are rebuilt.
    void sync_roads(const view::Frame& f) {
        if (f.road.size() != road.size()) return;
        const int cols = (w + kChunk - 1) / kChunk;
        bool changed = false;
        for (std::size_t i = 0; i < road.size(); ++i) {
            if (road[i] == f.road[i]) continue;
            changed = true;
            road[i] = f.road[i];
            const int x = static_cast<int>(i % static_cast<std::size_t>(w)), y = static_cast<int>(i / static_cast<std::size_t>(w));
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && ny >= 0 && nx < w && ny < h) chunk_dirty[static_cast<std::size_t>((ny / kChunk) * cols + nx / kChunk)] = true;
                }
        }
        if (changed) place_lamps();
    }

    // ---- agents -------------------------------------------------------------------------------------------

    static V3 offset(std::uint32_t id) {
        const double a = std::sin(id * 12.9898) * 43758.5453, b = std::sin(id * 78.233) * 12543.1234;
        return {static_cast<float>(a - std::floor(a) - 0.5) * 6.5f, 0, static_cast<float>(b - std::floor(b) - 0.5) * 6.5f};
    }

    V3 spot_of(const view::Agent& a) const {
        const bool indoors = a.x >= 0 && a.y >= 0 && a.x < w && a.y < h && !roofed_tile.empty() &&
                             roofed_tile[static_cast<std::size_t>(a.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(a.x)];
        return V3{(static_cast<float>(a.x) + 0.5f) * kTile, 0, (static_cast<float>(a.y) + 0.5f) * kTile} + offset(a.id) * (indoors ? 0.4f : 1.0f);
    }

    void update_motion(const view::Frame& f, double now, double move_seconds) {
        const std::size_t n = f.agents.size();
        bool same = ids.size() <= n && !ids.empty();
        for (std::size_t i = 0; same && i < ids.size(); ++i) same = ids[i] == f.agents[i].id;
        // Births append agents: the ones already walking keep their motion.
        if (same)
            for (std::size_t i = ids.size(); i < n; ++i) {
                ids.push_back(f.agents[i].id);
                from.push_back(spot_of(f.agents[i]));
                to.push_back(from.back());
                yaw.push_back(0.0f);
                tile_x.push_back(f.agents[i].x);
                tile_y.push_back(f.agents[i].y);
            }
        const float k = motion_seconds > 0 ? static_cast<float>(std::clamp((now - motion_start) / motion_seconds, 0.0, 1.0)) : 1.0f;
        const float eased = k * k * (3 - 2 * k);
        if (!same) {
            ids.resize(n);
            from.resize(n);
            to.resize(n);
            yaw.assign(n, 0.0f);
            tile_x.resize(n);
            tile_y.resize(n);
            for (std::size_t i = 0; i < n; ++i) {
                ids[i] = f.agents[i].id;
                from[i] = to[i] = spot_of(f.agents[i]);
                tile_x[i] = f.agents[i].x;
                tile_y[i] = f.agents[i].y;
            }
            motion_tick = f.tick;
        } else if (f.tick != motion_tick) {
            for (std::size_t i = 0; i < n; ++i) {
                const auto& a = f.agents[i];
                const V3 cur = lerp(from[i], to[i], eased), next = spot_of(a);
                if (a.x != tile_x[i] || a.y != tile_y[i]) {
                    const V3 d = next - cur;
                    if (d.x * d.x + d.z * d.z > 0.01f) yaw[i] = std::atan2(d.x, d.z);
                }
                const bool jump = std::abs(next.x - cur.x) + std::abs(next.z - cur.z) > 60.0f || f.tick < motion_tick;
                from[i] = jump ? next : cur;
                to[i] = next;
                tile_x[i] = a.x;
                tile_y[i] = a.y;
            }
            motion_tick = f.tick;
            motion_start = now;
            motion_seconds = std::clamp(move_seconds, 0.0, 0.6);
        }
        const float t = motion_seconds > 0 ? static_cast<float>(std::clamp((now - motion_start) / motion_seconds, 0.0, 1.0)) : 1.0f;
        const float e = t * t * (3 - 2 * t);
        shown.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            shown[i] = lerp(from[i], to[i], e);
            shown[i].y = height_at(shown[i].x, shown[i].z);
        }
    }

    void place_people(const view::Frame& f, const DioramaStyle& style, double now) {
        clear_layer(Figures);
        static const std::array<Rgb, 6> skin = {rgb(0xF1C9A5), rgb(0xE0AC69), rgb(0xC68642), rgb(0x8D5524), rgb(0xFFDBAC), rgb(0x5C3A21)};
        static const std::array<Rgb, 5> trousers = {rgb(0x3B4A6B), rgb(0x5A4632), rgb(0x4B5A3A), rgb(0x34343B), rgb(0x8A7A60)};
        const int torso = mesh("@torso"), leg = mesh("@leg"), arm = mesh("@arm"), figure = mesh("@figure"), marker = mesh("@marker");
        const bool far = view > kFarFigures;
        const float bob = static_cast<float>(std::sin(now * 3.0)) * 0.12f;
        const bool moving = motion_seconds > 0 && now - motion_start < motion_seconds;
        for (std::size_t i = 0; i < f.agents.size() && i < shown.size(); ++i) {
            const auto& a = f.agents[i];
            if (!a.alive) continue;
            Rgb c;
            switch (style.agents) {
                case AgentColor::Activity: c = activity_color(a.action); break;
                case AgentColor::Needs:
                    c = mix(rgb(0x5FBF7A), rgb(0xE8743B), std::max({a.hunger, a.thirst, a.fatigue, a.loneliness, a.safety}) / 70.0f);
                    break;
                case AgentColor::Mood: c = mix(rgb(0xE8743B), rgb(0x4FA3E0), (a.happiness - 0.5f) * 2.0f); break;
                case AgentColor::Layer: {
                    const std::uint32_t v = a.id < style.layer.size() ? style.layer[a.id] : 0xB7BDB9;
                    c = (v & kFaded) ? rgb(0x9AA39F) : rgb(v & 0xFFFFFF);
                    break;
                }
            }
            V3 p = shown[i];
            if (!on_screen(p)) continue;
            // Children grow to full height by 16; heads stay relatively large.
            const float grown = 0.42f + 0.58f * std::clamp(a.age / 16.0f, 0.0f, 1.0f);
            const float head_k = 1.0f + (1.0f - grown) * 0.75f;
            const bool asleep = a.action == "sleep";
            const bool indoors = a.x >= 0 && a.y >= 0 && a.x < w && a.y < h && !roofed_tile.empty() &&
                                 roofed_tile[static_cast<std::size_t>(a.y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(a.x)];
            if (indoors)
                p.y = std::max(p.y, std::min({corner_h(a.x, a.y), corner_h(a.x + 1, a.y), corner_h(a.x, a.y + 1), corner_h(a.x + 1, a.y + 1)}) + kFloorTop);
            const bool in_bed = asleep && indoors;
            const bool walking = !asleep && moving && (from[i].x != to[i].x || from[i].z != to[i].z);
            const float t = static_cast<float>(now) + static_cast<float>(a.id % 97) * 0.37f;
            const float stride = walking ? std::sin(t * 9.0f) : 0.0f;
            const float step = walking ? std::abs(std::cos(t * 9.0f)) * 0.035f : 0.0f;
            const float bed_k = std::max(grown, 0.6f);
            float facing = yaw[i];
            if (in_bed) {
                // Beds side by side in the middle of the room, so none crosses a wall.
                facing = hash(a.x, a.y, 9) < 0.5f ? 0.0f : std::numbers::pi_v<float> * 0.5f;
                const V3 fwd{std::sin(facing), 0, std::cos(facing)}, side{fwd.z, 0, -fwd.x};
                const V3 bed = V3{(static_cast<float>(a.x) + 0.5f) * kTile, p.y, (static_cast<float>(a.y) + 0.5f) * kTile} +
                               side * (static_cast<float>(static_cast<int>(a.id % 3) - 1) * 1.15f);
                add(mesh("@bed"), Figures, place(bed, facing, {bed_k, bed_k, bed_k}), {1, 1, 1}, 0.0f);
                p = bed + fwd * (0.85f * grown);
            }
            const M4 base = asleep ? translate(p + V3{0, 0.16f * grown + (in_bed ? 0.42f * bed_k : 0.0f), 0}) * place({}, facing, {1, 1, 1}) * rot_x(-std::numbers::pi_v<float> / 2) * scaled(grown)
                                   : place(p + V3{0, step, 0}, yaw[i], {grown, grown, grown});
            if (far) {
                add(figure, Figures, base, linear(c), 0.0f);
            } else {
                float arm_l = -0.45f * stride, arm_r = 0.45f * stride;
                const std::string_view act = a.action;
                if (act == "gather" || act == "take" || act == "deposit" || act == "plant" || act == "build" || act == "build_road") {
                    const float swing = std::sin(t * 5.0f);
                    arm_r = -1.1f - 0.5f * swing;
                    arm_l = -0.7f - 0.3f * swing;
                } else if (act == "eat" || act == "drink") {
                    arm_r = -1.75f + 0.15f * std::sin(t * 4.0f);
                    arm_l = -0.15f;
                } else if (act == "talk" || act == "share_info" || act == "ask_help" || act == "give" || act == "pair_up" || act.ends_with("_trade") || act.ends_with("_group")) {
                    arm_r = -0.5f + 0.35f * std::sin(t * 3.0f);
                } else if (!walking && !asleep) {
                    arm_l = arm_r = 0.04f * std::sin(t * 1.5f);
                }
                const float h1 = hash(static_cast<int>(a.id), 7, 3), h2 = hash(static_cast<int>(a.id), 11, 5);
                HairStyle hair = a.female ? (h1 < 0.45f ? LongHair : h1 < 0.8f ? Bun : StrawHat) : (h1 < 0.78f ? ShortHair : StrawHat);
                if (hair == StrawHat && a.age < 12) hair = ShortHair;
                const std::size_t tone = a.age >= 60 ? kGrey : std::min(static_cast<std::size_t>(h2 * kGrey), kGrey - 1);
                const Rgb sk = linear(skin[a.id % skin.size()]), pants = linear(trousers[(a.id / 7) % trousers.size()]);
                add(torso, Figures, base, linear(c), 0.0f);
                add(leg, Figures, base * translate({-kHip.x, kHip.y, 0}) * rot_x(-0.55f * stride), pants, 0.0f);
                add(leg, Figures, base * translate(kHip) * rot_x(0.55f * stride), pants, 0.0f);
                add(arm, Figures, base * translate({-kShoulder.x, kShoulder.y, 0}) * rot_x(arm_l), sk, 0.0f);
                add(arm, Figures, base * translate(kShoulder) * rot_x(arm_r), sk, 0.0f);
                add(heads[static_cast<std::size_t>(hair) * kHairColours + tone], Figures, base * translate(kNeck) * scaled(head_k), sk, 0.0f);
            }
            const float top = asleep ? 0.6f : (kNeck.y + 0.38f * head_k) * grown + 0.35f;
            if (a.thinking) add(marker, Figures, place(p + V3{0, top + bob, 0}, static_cast<float>(now) * 2.0f, {1, 1, 1}), linear(rgb(0xFFC83D)), 0.0f);
            if (static_cast<std::int32_t>(a.id) == style.selected) {
                const float k = std::clamp(view / 90.0f, 1.0f, 8.0f);
                const Rgb accent = linear(rgb(0x1F6FEB));
                add(mesh("@ring"), Figures, place(p + V3{0, 0.08f, 0}, 0, {k, 1, k}), accent, 0.0f);
            } else if (std::ranges::find(style.marked, static_cast<std::int32_t>(a.id)) != style.marked.end()) {
                const float k = std::clamp(view / 120.0f, 0.8f, 6.0f);
                add(mesh("@ring"), Figures, place(p + V3{0, 0.08f, 0}, 0, {k, 1, k}), linear(rgb(0x5B8DEF)), 0.0f);
            }
        }
    }

    // ---- camera -------------------------------------------------------------------------------------------

    float distance() const { return view * 1.2f + 80.0f; }

    void settle_camera(float dt) {
        const float k = 1.0f - std::exp(-dt * 9.0f);
        target = lerp(target, target_goal, k);
        const float was = view;
        view += (view_goal - view) * (1.0f - std::exp(-dt * 12.0f));
        yaw_deg += (yaw_goal - yaw_deg) * (1.0f - std::exp(-dt * 10.0f));
        // Orthographic: sliding the target over the ground shifts every pixel alike, so the anchor stays exact.
        if (zoom_anchored && was > 0) pan_pixels(ImVec2(zoom_anchor.x * (view / was - 1), zoom_anchor.y * (view / was - 1)), was);
        const float yr = yaw_deg * std::numbers::pi_v<float> / 180.0f, pr = kPitch * std::numbers::pi_v<float> / 180.0f;
        const V3 back{std::sin(yr) * std::cos(pr), std::sin(pr), std::cos(yr) * std::cos(pr)};
        cam_pos = target + back * distance();
        cam_fwd = back * -1.0f;
        cam_right = normalize(cross(cam_fwd, {0, 1, 0}));
        cam_up = cross(cam_right, cam_fwd);
        const float aspect = size.x / std::max(size.y, 1.0f);
        const float hh = view * 0.5f, hw = hh * aspect;
        vp = ortho(-hw, hw, -hh, hh, 1.0f, distance() * 2.0f + view * 2.0f) * look_at_matrix(cam_pos, target, {0, 1, 0});
    }

    void fit_map() {
        const float W = static_cast<float>(w) * kTile, H = static_cast<float>(h) * kTile;
        const float aspect = size.x / std::max(size.y, 1.0f);
        zoom_anchored = false;
        target_goal = {W * 0.5f, 0, H * 0.5f};
        view_goal = std::clamp(std::max(std::max(W, H) * 1.45f / aspect, std::max(W, H) * 0.92f), kMinView, kMaxView);
    }

    bool on_screen(V3 p) const {
        const auto c = apply(vp, p);
        return std::abs(c[0]) < 1.1f && std::abs(c[1]) < 1.15f;
    }

    ImVec2 to_screen(V3 p) const {
        const auto c = apply(vp, p);
        const float x = c[0] / c[3], y = c[1] / c[3];
        return {origin.x + (x + 1) * 0.5f * size.x, origin.y + (1 - y) * 0.5f * size.y};
    }

    // Ground point under a screen position.
    V3 ground_at(ImVec2 s) const {
        const float aspect = size.x / std::max(size.y, 1.0f);
        const float nx = ((s.x - origin.x) / size.x) * 2 - 1, ny = 1 - ((s.y - origin.y) / size.y) * 2;
        const V3 o = cam_pos + cam_right * (nx * view * 0.5f * aspect) + cam_up * (ny * view * 0.5f);
        float y = 0;
        V3 p{};
        for (int i = 0; i < 3; ++i) {
            const float t = (y - o.y) / cam_fwd.y;
            p = o + cam_fwd * t;
            y = height_at(p.x, p.z);
        }
        return p;
    }

    void pan_pixels(ImVec2 d, float at_view) {
        const float m = at_view / std::max(size.y, 1.0f);
        const float yr = yaw_deg * std::numbers::pi_v<float> / 180.0f;
        const V3 right{std::cos(yr), 0, -std::sin(yr)}, fwd{-std::sin(yr), 0, -std::cos(yr)};
        const V3 move = right * (-d.x * m) + fwd * (d.y * m / std::sin(kPitch * std::numbers::pi_v<float> / 180.0f));
        target_goal = target_goal + move;
        target = target + move;
    }

    // ---- lighting and drawing -----------------------------------------------------------------------------

    struct Light {
        V3 dir, sun, sky, ground, fog, bg_top, bg_bottom, shadow_tint, light_tint;
        float night = 0, exposure = 1, sat = 1, fog_far = 0.001f, fog_low = 0.05f, wind = 0.35f, rain = 0, snowfall = 0;
    };

    static V3 lin(std::uint32_t hex, float k) {
        const Rgb c = linear(rgb(hex));
        return V3{c.r, c.g, c.b} * k;
    }
    static float smooth(float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3 - 2 * t);
    }

    // Sun, sky and haze for the minute of the simulated day, then the weather on top. Values are linear radiance.
    Light light_at(int minute) const {
        constexpr float pi = std::numbers::pi_v<float>;
        const float t = static_cast<float>(minute) / 1440.0f;
        const float height = std::sin((t - 0.25f) * 2 * pi);
        const float day = smooth(-0.14f, 0.1f, height);
        const float low = 1.0f - smooth(0.06f, 0.55f, height);
        const float elev = (12.0f + 50.0f * std::clamp(height, 0.0f, 1.0f)) * pi / 180.0f;
        const float az = (150.0f - t * 200.0f) * pi / 180.0f;
        const V3 sun_dir = normalize({-std::sin(az) * std::cos(elev), -std::sin(elev), -std::cos(az) * std::cos(elev)});
        const float maz = 200.0f * pi / 180.0f, mel = 52.0f * pi / 180.0f;
        const V3 moon_dir = normalize({-std::sin(maz) * std::cos(mel), -std::sin(mel), -std::cos(maz) * std::cos(mel)});
        Light l;
        l.dir = normalize(lerp(moon_dir, sun_dir, day));
        l.sun = lerp(lin(0x8EA2C8, 0.38f), lerp(lin(0xFFF0DC, 2.9f), lin(0xFFA867, 2.5f), low), day);
        l.sky = lerp(lin(0x1E2A42, 0.55f), lerp(lin(0x9DB3CF, 0.62f), lin(0xA79CA6, 0.5f), low), day);
        l.ground = lerp(lin(0x1A1C22, 0.4f), lerp(lin(0x8C8264, 0.55f), lin(0x8A6A4E, 0.45f), low), day);
        l.fog = lerp(lin(0x2A3447, 0.5f), lerp(lin(0xC4CCD2, 0.9f), lin(0xD9B79A, 0.8f), low), day);
        l.bg_top = lerp(lin(0x1C2536, 0.45f), lerp(lin(0xB9C3C9, 0.9f), lin(0xC9AF9A, 0.8f), low), day);
        l.bg_bottom = lerp(lin(0x2A3342, 0.5f), lerp(lin(0xD6D3C8, 0.95f), lin(0xDCC0A2, 0.85f), low), day);
        l.night = 1.0f - smooth(-0.02f, 0.26f, height);
        l.exposure = 0.85f + 1.45f * (1.0f - day);
        l.sat = 0.88f - 0.26f * (1.0f - day);
        l.shadow_tint = lerp(V3{0.9f, 0.97f, 1.12f}, V3{0.97f, 0.99f, 1.04f}, day);
        l.light_tint = lerp(V3{1.0f, 0.98f, 1.0f}, V3{1.04f, 1.0f, 0.95f}, day);
        l.fog_far = 0.0007f;
        // Morning mist lies in the low ground for a while after sunrise.
        l.fog_low = t < 0.5f ? 0.22f * std::exp(-std::pow((height - 0.12f) / 0.16f, 2.0f)) : 0.0f;
        auto grey = [](V3 c, V3 tint, float k) { return lerp(c, tint * dot(c, V3{0.2126f, 0.7152f, 0.0722f}), k); };
        switch (weather) {
            case Weather::Rain:
                // Overcast nights glow with the light of the town below.
                l.sun = l.sun * (0.16f + 0.44f * (1.0f - day));
                l.sky = grey(l.sky, {0.95f, 1.0f, 1.08f}, 0.8f) * (1.05f + 0.6f * (1.0f - day));
                l.fog = grey(l.fog, {0.95f, 1.0f, 1.06f}, 0.8f) * 0.8f;
                l.bg_top = grey(l.bg_top, {0.95f, 1.0f, 1.06f}, 0.85f) * 0.85f;
                l.bg_bottom = grey(l.bg_bottom, {0.95f, 1.0f, 1.06f}, 0.85f) * 0.85f;
                l.fog_far = 0.0022f;
                l.fog_low += 0.02f;
                l.sat *= 0.8f;
                l.exposure *= 1.2f;
                l.rain = 1;
                l.wind = 1.0f;
                break;
            case Weather::Snow:
                l.sun = l.sun * (0.32f + 0.38f * (1.0f - day));
                l.sky = grey(l.sky, {0.96f, 1.0f, 1.08f}, 0.85f) * (1.0f + 0.5f * (1.0f - day));
                l.fog = grey(l.fog, {0.96f, 1.0f, 1.06f}, 0.85f) * 1.05f;
                l.bg_top = grey(l.bg_top, {0.96f, 1.0f, 1.06f}, 0.85f) * 1.05f;
                l.bg_bottom = grey(l.bg_bottom, {0.96f, 1.0f, 1.06f}, 0.85f) * 1.05f;
                l.fog_far = 0.0028f;
                l.sat *= 0.72f;
                l.snowfall = 1;
                l.wind = 0.55f;
                break;
            case Weather::Cloudy:
                l.sun = l.sun * (0.38f + 0.4f * (1.0f - day));
                l.sky = grey(l.sky, {0.97f, 1.0f, 1.05f}, 0.6f) * 1.1f;
                l.fog = grey(l.fog, {0.97f, 1.0f, 1.04f}, 0.6f);
                l.bg_top = grey(l.bg_top, {0.97f, 1.0f, 1.04f}, 0.6f);
                l.bg_bottom = grey(l.bg_bottom, {0.97f, 1.0f, 1.04f}, 0.6f);
                l.fog_far = 0.0012f;
                l.sat *= 0.9f;
                l.exposure *= 1.08f;
                l.wind = 0.6f;
                break;
            case Weather::Fog:
                l.sun = l.sun * 0.45f;
                l.sky = grey(l.sky, {1.0f, 1.0f, 1.03f}, 0.6f);
                l.fog = grey(l.fog, {1.0f, 1.0f, 1.02f}, 0.7f);
                l.bg_top = grey(l.bg_top, {1.0f, 1.0f, 1.02f}, 0.7f);
                l.bg_bottom = grey(l.bg_bottom, {1.0f, 1.0f, 1.02f}, 0.7f);
                l.fog_far = 0.0075f;
                l.fog_low = 0.9f;
                l.sat *= 0.82f;
                l.exposure *= 1.1f;
                l.wind = 0.15f;
                break;
            case Weather::Clear: break;
        }
        return l;
    }

    void upload() {
        for (auto& m : meshes) {
            if (!m.dirty) continue;
            m.dirty = false;
            std::size_t total = 0;
            for (const auto& l : m.layers) total += l.size();
            std::vector<Inst> all;
            all.reserve(total);
            for (const auto& l : m.layers) all.insert(all.end(), l.begin(), l.end());
            BindBuffer(ARRAY_BUFFER, m.inst);
            BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(all.size() * sizeof(Inst)), all.data(), DYNAMIC_DRAW);
            m.instances = static_cast<GLsizei>(all.size());
        }
        BindBuffer(ARRAY_BUFFER, 0);
    }

    void draw_meshes(bool shadow_pass, GLuint program) {
        constexpr float kCut = 2.3f;  // height above the floor where an opened building's walls end
        const GLint cut_uniform = GetUniformLocation(program, "u_cut"), interior_uniform = GetUniformLocation(program, "u_interior");
        const GLint kind_uniform = GetUniformLocation(program, "u_kind"), natural_uniform = GetUniformLocation(program, "u_natural");
        for (const auto& m : meshes) {
            if (m.instances == 0 || (shadow_pass && !m.shadows)) continue;
            Uniform1f(cut_uniform, m.cutaway ? kCut : 1e6f);
            Uniform1i(interior_uniform, m.interior ? 1 : 0);
            Uniform1i(kind_uniform, m.kind);
            Uniform1f(natural_uniform, m.natural);
            BindVertexArray(m.vao);
            DrawArraysInstanced(TRIANGLES, 0, m.count, m.instances);
        }
        BindVertexArray(0);
    }

    // Lights near the middle of the view: lamps first, then the doors of lit buildings.
    std::vector<float> night_lights(const Light& l) const {
        std::vector<float> out;
        if (l.night < 0.01f) return out;
        auto dist = [&](V3 p) { return (p.x - target.x) * (p.x - target.x) + (p.z - target.z) * (p.z - target.z); };
        std::vector<std::pair<float, std::array<float, 4>>> lit, spill;
        for (const V3& p : lamps)
            if (on_screen(p)) lit.push_back({dist(p), {p.x, p.y, p.z, 3.2f * l.night}});
        for (const Door& d : doors) {
            const float level = static_cast<float>(occupancy.empty() ? 0 : occupancy[static_cast<std::size_t>(d.tile)]) / 255.0f;
            if (level > 0 && on_screen(d.at)) spill.push_back({dist(d.at), {d.at.x, d.at.y, d.at.z, 1.3f * level * l.night}});
        }
        auto take = [&](auto& v, std::size_t n) {
            std::ranges::sort(v, {}, &std::pair<float, std::array<float, 4>>::first);
            for (std::size_t i = 0; i < std::min(n, v.size()); ++i) out.insert(out.end(), v[i].second.begin(), v[i].second.end());
        };
        take(lit, 16);
        take(spill, 8);
        return out;
    }

    void render(int minute, float time) {
        const Light l = light_at(minute);
        // Light-space box around the view, snapped to shadow texels so edges do not crawl while panning.
        const float aspect = size.x / std::max(size.y, 1.0f);
        const float radius = view * 0.5f * std::max(aspect, 1.0f) * 1.5f + 40.0f;
        const V3 centre{static_cast<float>(w) * kTile * 0.5f, 0, static_cast<float>(h) * kTile * 0.5f};
        const M4 lv = look_at_matrix(centre - l.dir * 1500.0f, centre, std::abs(l.dir.y) > 0.99f ? V3{0, 0, 1} : V3{0, 1, 0});
        const auto c = apply(lv, target);
        const float texel = 2 * radius / kShadowSize;
        const float cx = std::floor(c[0] / texel) * texel, cy = std::floor(c[1] / texel) * texel;
        light = ortho(cx - radius, cx + radius, cy - radius, cy + radius, -c[2] - 700.0f, -c[2] + 700.0f) * lv;

        upload();
        GLint prev_fbo = 0, prev_vp[4] = {};
        GetIntegerv(FRAMEBUFFER_BINDING, &prev_fbo);
        GetIntegerv(VIEWPORT, prev_vp);
        const bool scissor = IsEnabled(SCISSOR_TEST), blend = IsEnabled(BLEND), cull = IsEnabled(CULL_FACE);
        Disable(SCISSOR_TEST);
        Disable(BLEND);
        Disable(CULL_FACE);
        Enable(DEPTH_TEST);
        DepthFunc(LEQUAL);
        DepthMask(1);

        BindFramebuffer(FRAMEBUFFER, shadow_fbo);
        Viewport(0, 0, kShadowSize, kShadowSize);
        Clear(DEPTH_BUFFER_BIT);
        Enable(POLYGON_OFFSET_FILL);
        PolygonOffset(1.6f, 3.0f);
        UseProgram(depth_prog);
        UniformMatrix4fv(GetUniformLocation(depth_prog, "u_light"), 1, 0, light.m.data());
        Uniform1f(GetUniformLocation(depth_prog, "u_time"), time);
        Uniform1f(GetUniformLocation(depth_prog, "u_wind"), l.wind);
        draw_meshes(true, depth_prog);
        Disable(POLYGON_OFFSET_FILL);

        BindFramebuffer(FRAMEBUFFER, msaa_fbo);
        Viewport(0, 0, fb_w, fb_h);
        ClearColor(0, 0, 0, 1);
        Clear(COLOR_BUFFER_BIT | DEPTH_BUFFER_BIT);
        UseProgram(prog);
        auto u3 = [&](GLuint p, const char* name, V3 v) {
            const float a[3] = {v.x, v.y, v.z};
            Uniform3fv(GetUniformLocation(p, name), 1, a);
        };
        UniformMatrix4fv(GetUniformLocation(prog, "u_vp"), 1, 0, vp.m.data());
        UniformMatrix4fv(GetUniformLocation(prog, "u_light"), 1, 0, light.m.data());
        u3(prog, "u_sun_dir", l.dir);
        u3(prog, "u_sun", l.sun);
        u3(prog, "u_sky", l.sky);
        u3(prog, "u_ground", l.ground);
        u3(prog, "u_view_dir", cam_fwd);
        Uniform1f(GetUniformLocation(prog, "u_texel"), 1.0f / kShadowSize);
        Uniform1f(GetUniformLocation(prog, "u_time"), time);
        Uniform1f(GetUniformLocation(prog, "u_wind"), l.wind);
        Uniform1f(GetUniformLocation(prog, "u_wet"), wet);
        Uniform1f(GetUniformLocation(prog, "u_snow"), snow);
        Uniform1f(GetUniformLocation(prog, "u_rain"), l.rain);
        Uniform1f(GetUniformLocation(prog, "u_night"), l.night);
        Uniform1f(GetUniformLocation(prog, "u_water_level"), kWater);
        Uniform2f(GetUniformLocation(prog, "u_hsize"), static_cast<float>(w + 1), static_cast<float>(h + 1));
        Uniform2f(GetUniformLocation(prog, "u_tiles"), static_cast<float>(w), static_cast<float>(h));
        const auto lights = night_lights(l);
        Uniform1i(GetUniformLocation(prog, "u_nlamps"), static_cast<GLint>(lights.size() / 4));
        if (!lights.empty()) Uniform4fv(GetUniformLocation(prog, "u_lamps"), static_cast<GLsizei>(lights.size() / 4), lights.data());
        ActiveTexture(TEXTURE0);
        BindTexture(TEXTURE_2D, shadow_tex);
        Uniform1i(GetUniformLocation(prog, "u_shadow"), 0);
        ActiveTexture(TEXTURE0 + 1);
        BindTexture(TEXTURE_2D, heights_tex);
        Uniform1i(GetUniformLocation(prog, "u_heights"), 1);
        ActiveTexture(TEXTURE0 + 2);
        BindTexture(TEXTURE_2D, occupancy_tex);
        Uniform1i(GetUniformLocation(prog, "u_occupancy"), 2);
        ActiveTexture(TEXTURE0 + 3);
        BindTexture(TEXTURE_2D, terrain_tex);
        Uniform1i(GetUniformLocation(prog, "u_terrain"), 3);
        draw_meshes(false, prog);

        BindFramebuffer(READ_FRAMEBUFFER, msaa_fbo);
        BindFramebuffer(DRAW_FRAMEBUFFER, resolve_fbo);
        BlitFramebuffer(0, 0, fb_w, fb_h, 0, 0, fb_w, fb_h, COLOR_BUFFER_BIT, NEAREST);
        BlitFramebuffer(0, 0, fb_w, fb_h, 0, 0, fb_w, fb_h, DEPTH_BUFFER_BIT, NEAREST);
        Disable(DEPTH_TEST);

        const float hh = view * 0.5f, hw = hh * aspect;
        const float z_near = 1.0f, z_far = distance() * 2.0f + view * 2.0f;
        const bool occlusion = view < 700.0f;
        BindVertexArray(empty_vao);
        if (occlusion) {
            BindFramebuffer(FRAMEBUFFER, ao_fbo);
            Viewport(0, 0, std::max(1, fb_w / 2), std::max(1, fb_h / 2));
            UseProgram(ao_prog);
            ActiveTexture(TEXTURE0);
            BindTexture(TEXTURE_2D, depth_tex);
            Uniform1i(GetUniformLocation(ao_prog, "u_depth"), 0);
            Uniform2f(GetUniformLocation(ao_prog, "u_half"), hw, hh);
            Uniform2f(GetUniformLocation(ao_prog, "u_range"), z_near, z_far);
            Uniform2f(GetUniformLocation(ao_prog, "u_texel"), 1.0f / static_cast<float>(fb_w), 1.0f / static_cast<float>(fb_h));
            Uniform1f(GetUniformLocation(ao_prog, "u_radius"), 1.4f);
            DrawArrays(TRIANGLES, 0, 3);
        }

        BindFramebuffer(FRAMEBUFFER, out_fbo);
        Viewport(0, 0, fb_w, fb_h);
        UseProgram(comp_prog);
        ActiveTexture(TEXTURE0);
        BindTexture(TEXTURE_2D, hdr_tex);
        Uniform1i(GetUniformLocation(comp_prog, "u_color"), 0);
        ActiveTexture(TEXTURE0 + 1);
        BindTexture(TEXTURE_2D, depth_tex);
        Uniform1i(GetUniformLocation(comp_prog, "u_depth"), 1);
        ActiveTexture(TEXTURE0 + 2);
        BindTexture(TEXTURE_2D, ao_tex);
        Uniform1i(GetUniformLocation(comp_prog, "u_ao"), 2);
        u3(comp_prog, "u_cam_pos", cam_pos);
        u3(comp_prog, "u_cam_right", cam_right * hw);
        u3(comp_prog, "u_cam_up", cam_up * hh);
        u3(comp_prog, "u_cam_fwd", cam_fwd);
        Uniform2f(GetUniformLocation(comp_prog, "u_res"), static_cast<float>(fb_w), static_cast<float>(fb_h));
        Uniform2f(GetUniformLocation(comp_prog, "u_range"), z_near, z_far);
        Uniform1f(GetUniformLocation(comp_prog, "u_focus"), distance());
        u3(comp_prog, "u_fog", l.fog);
        Uniform1f(GetUniformLocation(comp_prog, "u_fog_far"), l.fog_far);
        Uniform1f(GetUniformLocation(comp_prog, "u_fog_low"), l.fog_low);
        Uniform1f(GetUniformLocation(comp_prog, "u_water_level"), kWater);
        Uniform1f(GetUniformLocation(comp_prog, "u_exposure"), l.exposure);
        Uniform1f(GetUniformLocation(comp_prog, "u_time"), time);
        Uniform1f(GetUniformLocation(comp_prog, "u_rain"), l.rain);
        Uniform1f(GetUniformLocation(comp_prog, "u_snowfall"), l.snowfall);
        Uniform1f(GetUniformLocation(comp_prog, "u_ao_on"), occlusion ? 1.0f : 0.0f);
        u3(comp_prog, "u_bg_top", l.bg_top);
        u3(comp_prog, "u_bg_bottom", l.bg_bottom);
        Uniform1f(GetUniformLocation(comp_prog, "u_sat"), l.sat);
        u3(comp_prog, "u_shadow_tint", l.shadow_tint);
        u3(comp_prog, "u_light_tint", l.light_tint);
        DrawArrays(TRIANGLES, 0, 3);
        BindVertexArray(0);
        ActiveTexture(TEXTURE0);

        UseProgram(0);
        BindFramebuffer(FRAMEBUFFER, static_cast<GLuint>(prev_fbo));
        Viewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
        if (scissor) Enable(SCISSOR_TEST);
        if (blend) Enable(BLEND);
        if (cull) Enable(CULL_FACE);
    }

    // Rain soaks the ground in a few seconds; snow settles more slowly and both fade when the sky clears.
    void settle_weather(float dt) {
        const float wet_goal = weather == Weather::Rain ? 1.0f : weather == Weather::Snow ? 0.3f : 0.0f;
        const float snow_goal = weather == Weather::Snow ? 1.0f : 0.0f;
        wet += (wet_goal - wet) * (1.0f - std::exp(-dt / 2.5f));
        snow += (snow_goal - snow) * (1.0f - std::exp(-dt / (snow_goal > snow ? 5.0f : 8.0f)));
    }

    ~Impl() {
        for (auto& m : meshes) {
            const GLuint bufs[] = {m.vbo, m.inst};
            DeleteBuffers(2, bufs);
            DeleteVertexArrays(1, &m.vao);
        }
        for (const GLuint p : {prog, depth_prog, ao_prog, comp_prog})
            if (p) DeleteProgram(p);
        if (empty_vao) DeleteVertexArrays(1, &empty_vao);
        const GLuint fbos[] = {shadow_fbo, msaa_fbo, out_fbo, resolve_fbo, ao_fbo};
        DeleteFramebuffers(5, fbos);
        const GLuint rbs[] = {msaa_color, msaa_depth};
        DeleteRenderbuffers(2, rbs);
        const GLuint texs[] = {shadow_tex, out_tex, hdr_tex, depth_tex, ao_tex, heights_tex, occupancy_tex, terrain_tex};
        DeleteTextures(8, texs);
    }
};

Scene3D::Scene3D(std::filesystem::path model_pack) : pack_(std::move(model_pack)) {}
Scene3D::~Scene3D() = default;

void Scene3D::draw(const view::Frame& f, const DioramaStyle& style, ImVec2 size, double move_seconds) {
    if (!started_) {
        started_ = true;
        try {
            auto impl = std::make_unique<Impl>();
            impl->init(pack_);
            impl_ = std::move(impl);
        } catch (const std::exception& e) {
            reason_ = e.what();
        }
    }
    if (!impl_) {
        flat_.draw(f, style, size, move_seconds);
        return;
    }
    Impl& s = *impl_;
    if (materials_dirty_) {
        materials_dirty_ = false;
        s.set_recipes(materials_);
        if (s.w > 0) s.sync_buildings(f, true);
    }
    s.weather = weather_;
    const bool was_framed = s.framed;
    s.origin = ImGui::GetCursorScreenPos();
    s.size = size;
    s.was_clicked = false;
    s.hovered = -1;
    if (size.x < 8 || size.y < 8 || f.width <= 0 || f.height <= 0) return;

    const double now = ImGui::GetTime();
    if (f.width != s.w || f.height != s.h || f.terrain.get() != s.terrain) {
        s.build_world(f);
        if (!s.framed || s.fit_pending) s.fit_map();
    } else {
        s.sync_buildings(f, false);
        s.sync_roads(f);
        if (now >= s.resources_due) {
            s.resources_due = now + 1.0;
            s.scatter_crops(f);
        }
    }
    if (!s.framed) {
        // Open on the settlement at street scale rather than on the whole map.
        s.framed = true;
        V3 sum{};
        for (const auto& b : f.buildings) sum = sum + V3{(static_cast<float>(b.x) + 0.5f) * kTile, 0, (static_cast<float>(b.y) + 0.5f) * kTile};
        s.target_goal = f.buildings.empty() ? V3{static_cast<float>(f.width) * kTile * 0.5f, 0, static_cast<float>(f.height) * kTile * 0.5f}
                                            : sum * (1.0f / static_cast<float>(f.buildings.size()));
        s.view_goal = 220.0f;
        s.target = s.target_goal;
        s.view = s.view_goal;
    }
    if (s.fit_pending) {
        s.fit_pending = false;
        s.fit_map();
    }
    // A look or zoom asked for before the map was framed would be lost to the first framing.
    if (!was_framed && s.framed) {
        if (look_x_ >= 0) look_at(look_x_, look_y_, look_closer_);
        if (zoom_goal_ > 0) zoom_to(zoom_goal_);
        look_x_ = look_y_ = -1;
        zoom_goal_ = 0;
    }

    ImGui::InvisibleButton("##scene3d", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    s.is_hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();
    s.mouse = io.MousePos;
    if (ImGui::IsItemActivated()) s.dragged = false;
    if (ImGui::IsItemActive()) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 2.0f) ||
            ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 2.0f)) {
            s.dragged = true;
            if (!(style.region_tool && ImGui::IsMouseDown(ImGuiMouseButton_Left))) s.pan_pixels(io.MouseDelta, s.view);
        }
    }
    if (ImGui::IsItemDeactivated() && !s.dragged && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) s.was_clicked = true;
    if (s.is_hovered && io.MouseWheel != 0) {
        s.view_goal = std::clamp(s.view_goal / std::pow(1.15f, io.MouseWheel), kMinView, kMaxView);
        s.zoom_anchor = ImVec2(io.MousePos.x - s.origin.x - size.x * 0.5f, io.MousePos.y - s.origin.y - size.y * 0.5f);
        s.zoom_anchored = true;
    }
    s.settle_camera(io.DeltaTime);
    s.settle_weather(io.DeltaTime);
    if (now >= s.occupancy_due) {
        s.occupancy_due = now + 0.25;
        s.update_occupancy(f);
    }

    s.update_motion(f, now, move_seconds);
    s.place_people(f, style, now);
    if (now >= s.chunks_due) {
        s.chunks_due = now + 1.5;
        for (std::size_t i = 0; i < s.chunk_dirty.size(); ++i)
            if (s.chunk_dirty[i]) {
                s.chunk_dirty[i] = false;
                s.build_chunk(static_cast<int>(i));
            }
    }

    const ImVec2 scale = io.DisplayFramebufferScale;
    s.resize(std::max(1, static_cast<int>(size.x * scale.x)), std::max(1, static_cast<int>(size.y * scale.y)));
    s.render(f.minute_of_day, static_cast<float>(std::fmod(now, 3600.0)));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddImage(static_cast<ImTextureID>(s.out_tex), s.origin, ImVec2(s.origin.x + size.x, s.origin.y + size.y), ImVec2(0, 1), ImVec2(1, 0));

    // Hover, names and the selection label, projected from the figures' chests.
    float best = std::max(12.0f, 1.7f / s.view * size.y);
    dl->PushClipRect(s.origin, ImVec2(s.origin.x + size.x, s.origin.y + size.y), true);
    for (std::size_t i = 0; i < f.agents.size() && i < s.shown.size(); ++i) {
        const auto& a = f.agents[i];
        if (!a.alive) continue;
        const ImVec2 p = s.to_screen(s.shown[i] + V3{0, 0.9f, 0});
        if (s.is_hovered) {
            const float d = std::hypot(p.x - s.mouse.x, p.y - s.mouse.y);
            if (d < best) {
                best = d;
                s.hovered = static_cast<std::int32_t>(a.id);
            }
        }
        const bool selected = static_cast<std::int32_t>(a.id) == style.selected;
        if (!style.names && !selected) continue;
        const ImVec2 top = s.to_screen(s.shown[i] + V3{0, 2.4f, 0});
        const std::string& name = f.name(a.id);
        const ImVec2 ts = ImGui::CalcTextSize(name.c_str());
        const ImVec2 lo(top.x - ts.x * 0.5f - 8, top.y - ts.y - 10), hi(top.x + ts.x * 0.5f + 8, top.y - 4);
        dl->AddRectFilled(lo, hi, selected ? IM_COL32(31, 111, 235, 240) : IM_COL32(255, 255, 255, 230), 8);
        dl->AddText(ImVec2(lo.x + 8, lo.y + 3), selected ? IM_COL32_WHITE : IM_COL32(23, 33, 28, 255), name.c_str());
    }
    dl->PopClipRect();

    // A click on a house or service building opens it; a second click, or a click elsewhere, closes it.
    if (s.was_clicked && s.hovered < 0 && !style.region_tool) {
        const V3 p = s.ground_at(s.mouse);
        const int tx = static_cast<int>(std::floor(p.x / kTile)), ty = static_cast<int>(std::floor(p.z / kTile));
        std::int64_t next = -1;
        for (const auto& b : f.buildings)
            if (b.complete && b.x == tx && b.y == ty && (b.kind == "house" || b.kind == "storehouse" || civic_of(b.kind))) next = b.id;
        if (next == s.open_building) next = -1;
        if (next != s.open_building) {
            s.open_building = next;
            s.sync_buildings(f, true);
        }
    }
}

std::int32_t Scene3D::hovered_agent() const { return impl_ ? impl_->hovered : flat_.hovered_agent(); }

bool Scene3D::hovered_tile(int& x, int& y) const {
    if (!impl_) return flat_.hovered_tile(x, y);
    const Impl& s = *impl_;
    if (!s.is_hovered || s.w == 0) return false;
    const V3 p = s.ground_at(s.mouse);
    x = static_cast<int>(std::floor(p.x / kTile));
    y = static_cast<int>(std::floor(p.z / kTile));
    return x >= 0 && y >= 0 && x < s.w && y < s.h;
}

bool Scene3D::clicked() const { return impl_ ? impl_->was_clicked : flat_.clicked(); }

void Scene3D::set_weather(Weather w) { weather_ = w; }

void Scene3D::set_building_materials(const std::vector<view::BuildingMaterials>& materials) {
    materials_ = materials;
    materials_dirty_ = true;
}

void Scene3D::zoom_to(float metres) {
    if (!impl_ || !impl_->framed) zoom_goal_ = metres;
    if (impl_) {
        impl_->zoom_anchored = false;
        impl_->view_goal = std::clamp(metres, kMinView, kMaxView);
    }
}

void Scene3D::fit() {
    if (impl_) impl_->fit_pending = true;
    flat_.fit();
}

void Scene3D::rotate(int quarter_turns) {
    if (impl_) impl_->yaw_goal += 90.0f * static_cast<float>(quarter_turns);
    else flat_.rotate(quarter_turns);
}

bool Scene3D::project(float tile_x, float tile_y, ImVec2& out) const {
    if (!impl_) return flat_.project(tile_x, tile_y, out);
    const Impl& s = *impl_;
    if (s.w == 0 || s.size.x < 8) return false;
    const float x = (tile_x + 0.5f) * kTile, z = (tile_y + 0.5f) * kTile;
    out = s.to_screen(V3{x, s.height_at(x, z) + 0.3f, z});
    return true;
}

void Scene3D::look_at(float tile_x, float tile_y, bool closer) {
    if (!impl_ || !impl_->framed) {
        look_x_ = tile_x;
        look_y_ = tile_y;
        look_closer_ = closer;
    }
    if (!impl_) {
        flat_.look_at(tile_x, tile_y);
        return;
    }
    impl_->zoom_anchored = false;
    impl_->target_goal = V3{(tile_x + 0.5f) * kTile, 0, (tile_y + 0.5f) * kTile};
    if (closer) impl_->view_goal = std::min(impl_->view_goal, 160.0f);
}

void Scene3D::zoom_by(float factor) {
    if (impl_) {
        impl_->zoom_anchored = false;
        impl_->view_goal = std::clamp(impl_->view_goal / factor, kMinView, kMaxView);
    }
    else flat_.zoom_by(factor);
}

}  // namespace ase::viewer
