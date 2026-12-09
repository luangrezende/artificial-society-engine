#include "genesis_scene.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string_view>

#include "genesis_colors.hpp"
#include "geom.hpp"
#include "gl3.hpp"

namespace ase::viewer {

namespace gv = view::genesis;
namespace colors = genesis_colors;
using namespace geom;
using namespace gl;

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kFov = 0.72f;
constexpr int kShadowSize = 2048;
constexpr int kMaxFires = 8;
constexpr float kWaterDepth = 0.12f;
constexpr float kPostInset = 0.32f;
constexpr float kSlab = 0.06f, kLayerStep = 0.07f;

const char* kVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
layout(location = 2) in vec4 a_col;
uniform mat4 u_vp;
uniform mat4 u_light;
out vec3 v_pos;
out vec3 v_nrm;
out vec4 v_col;
out vec4 v_shadow;
void main() {
    v_pos = a_pos;
    v_nrm = a_nrm;
    v_col = a_col;
    v_shadow = u_light * vec4(a_pos, 1.0);
    gl_Position = u_vp * vec4(a_pos, 1.0);
}
)";

const char* kFrag = R"(#version 330 core
in vec3 v_pos;
in vec3 v_nrm;
in vec4 v_col;
in vec4 v_shadow;
uniform vec3 u_eye;
uniform vec3 u_sun_dir;
uniform vec3 u_sun;
uniform vec3 u_sky;
uniform vec3 u_bounce;
uniform vec3 u_fog;
uniform vec2 u_fog_range;
uniform sampler2DShadow u_shadow_map;
uniform vec4 u_fires[8];
uniform int u_fire_count;
out vec4 o_col;

float sun_visibility(vec3 n) {
    vec3 p = v_shadow.xyz / v_shadow.w * 0.5 + 0.5;
    if (p.x <= 0.0 || p.x >= 1.0 || p.y <= 0.0 || p.y >= 1.0 || p.z >= 1.0) return 1.0;
    float bias = 0.0006 + 0.002 * (1.0 - abs(dot(n, u_sun_dir)));
    vec2 texel = 1.0 / vec2(textureSize(u_shadow_map, 0));
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            lit += texture(u_shadow_map, vec3(p.xy + vec2(x, y) * texel * 1.5, p.z - bias));
    return lit / 9.0;
}

void main() {
    vec3 albedo = pow(v_col.rgb, vec3(2.2));
    vec3 n = normalize(v_nrm);
    if (dot(n, u_eye - v_pos) < 0.0) n = -n;
    vec3 light = mix(u_bounce, u_sky, n.y * 0.5 + 0.5);
    light += u_sun * max(dot(n, u_sun_dir), 0.0) * sun_visibility(n);
    for (int i = 0; i < u_fire_count; ++i) {
        vec3 d = u_fires[i].xyz - v_pos;
        float k = u_fires[i].w / (1.0 + dot(d, d));
        light += vec3(1.0, 0.5, 0.18) * k * (max(dot(n, normalize(d)), 0.0) * 0.7 + 0.3);
    }
    vec3 c = albedo * light;
    c = mix(c, albedo * 1.4, 1.0 - v_col.a);
    c = vec3(1.0) - exp(-c * 1.15);
    c = mix(c, u_fog, smoothstep(u_fog_range.x, u_fog_range.y, length(u_eye - v_pos)));
    o_col = vec4(pow(c, vec3(1.0 / 2.2)), 1.0);
}
)";

const char* kShadowVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
uniform mat4 u_light;
void main() { gl_Position = u_light * vec4(a_pos, 1.0); }
)";

const char* kShadowFrag = R"(#version 330 core
void main() {}
)";

GLuint compile(GLenum type, const char* src) {
    const GLuint s = CreateShader(type);
    ShaderSource(s, 1, &src, nullptr);
    CompileShader(s);
    GLint ok = 0;
    GetShaderiv(s, COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        GetShaderInfoLog(s, sizeof log, nullptr, log);
        DeleteShader(s);
        throw std::runtime_error(std::string("shader: ") + log);
    }
    return s;
}

GLuint link(const char* vs, const char* fs) {
    const GLuint v = compile(VERTEX_SHADER, vs), f = compile(FRAGMENT_SHADER, fs);
    const GLuint p = CreateProgram();
    AttachShader(p, v);
    AttachShader(p, f);
    LinkProgram(p);
    DeleteShader(v);
    DeleteShader(f);
    GLint ok = 0;
    GetProgramiv(p, LINK_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        GetProgramInfoLog(p, sizeof log, nullptr, log);
        DeleteProgram(p);
        throw std::runtime_error(std::string("program: ") + log);
    }
    return p;
}

M4 perspective(float fovy, float aspect, float n, float f) {
    M4 p;
    const float t = 1.0f / std::tan(fovy * 0.5f);
    p.at(0, 0) = t / aspect;
    p.at(1, 1) = t;
    p.at(2, 2) = (f + n) / (n - f);
    p.at(2, 3) = 2 * f * n / (n - f);
    p.at(3, 2) = -1;
    return p;
}

Rgb scaled(Rgb c, float k) { return {c.r * k, c.g * k, c.b * k}; }
Rgb from_imu32(ImU32 c) {
    return {static_cast<float>(c & 0xFF) / 255.0f, static_cast<float>((c >> 8) & 0xFF) / 255.0f,
            static_cast<float>((c >> 16) & 0xFF) / 255.0f};
}
V3 to_linear3(Rgb c) { return {to_linear(c.r), to_linear(c.g), to_linear(c.b)}; }

// Vertex alpha below 255 marks light the surface gives off itself (flame, selection ring).
void glow(std::vector<Vtx>& v, std::size_t from, float amount) {
    const auto a = static_cast<std::uint8_t>(std::clamp(1.0f - amount, 0.0f, 1.0f) * 255.0f + 0.5f);
    for (std::size_t i = from; i < v.size(); ++i) v[i].c[3] = a;
}

std::string_view name_of(const std::vector<std::string>& names, std::size_t i) {
    return i < names.size() ? std::string_view(names[i]) : std::string_view();
}

void element_box(const gv::Element& e, V3& lo, V3& hi) {
    const float x = e.x, y = e.y, z = e.z;
    if (e.flat) {
        const float y0 = z + static_cast<float>(e.layer) * kLayerStep;
        lo = {x + 0.02f, y0, y + 0.02f};
        hi = {x + 0.98f, y0 + kSlab, y + 0.98f};
    } else {
        lo = {x + kPostInset, z, y + kPostInset};
        hi = {x + 1 - kPostInset, z + 1, y + 1 - kPostInset};
    }
}

bool ray_box(V3 o, V3 d, V3 lo, V3 hi, float& t) {
    float t0 = 0, t1 = 1e9f;
    const float os[3] = {o.x, o.y, o.z}, ds[3] = {d.x, d.y, d.z}, ls[3] = {lo.x, lo.y, lo.z}, hs[3] = {hi.x, hi.y, hi.z};
    for (int i = 0; i < 3; ++i) {
        if (std::abs(ds[i]) < 1e-6f) {
            if (os[i] < ls[i] || os[i] > hs[i]) return false;
            continue;
        }
        float a = (ls[i] - os[i]) / ds[i], b = (hs[i] - os[i]) / ds[i];
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 > t1) return false;
    }
    t = t0;
    return true;
}

int boulders(const gv::Ground& g) { return g.stock_max > 0 ? (2 * g.stock + g.stock_max - 1) / g.stock_max : 1; }

Rgb cell_rgb(std::string_view kind, int x, int y, bool spent) {
    Rgb c = rgb(colors::ground(kind));
    if (spent) c = mix(c, rgb(colors::ground("bare")), 0.45f);
    return scaled(c, 0.96f + 0.08f * hash(x, y, 3));
}

struct Light {
    V3 sun_dir{0, 1, 0}, sun{}, sky{}, bounce{}, fog{};
    Rgb clear{};
    float fog_near = 0, fog_far = 0;
};

// The picture's light follows the frame's hour and sky; it does not feed back into anything the engine computes.
Light light_for(const gv::Frame& f, float size, float camera_distance) {
    Light l;
    const float hour = static_cast<float>(f.minute) / 60.0f;
    const float elevation = std::sin(kPi * (hour - 6.0f) / 12.0f);
    const float day = std::clamp((elevation + 0.12f) / 0.37f, 0.0f, 1.0f);
    const bool fog = f.sky == "fog";
    const float cloud = f.raining || f.sky == "rain" || f.sky == "snow" ? 0.8f : f.sky == "cloudy" || fog ? 0.6f : 0.0f;
    const float azimuth = kPi * (hour - 6.0f) / 12.0f;
    const float e = std::max(elevation, 0.08f) * 1.1f;
    const V3 sun = normalize(V3{std::cos(azimuth) * std::cos(e), std::sin(e), std::sin(azimuth) * std::cos(e) + 0.25f});
    const V3 moon = normalize(V3{-0.35f, 0.8f, 0.45f});
    const bool by_day = day > 0.3f;
    l.sun_dir = by_day ? sun : moon;
    const float sun_k = std::clamp(elevation / 0.2f, 0.0f, 1.0f) * (1.0f - 0.8f * cloud) * 3.0f;
    l.sun = by_day ? V3{1.0f * sun_k, 0.93f * sun_k, 0.82f * sun_k} : V3{0.05f, 0.06f, 0.1f};
    const float amb = 1.0f + 0.25f * cloud;
    l.sky = lerp(V3{0.035f, 0.045f, 0.08f}, V3{0.42f * amb, 0.5f * amb, 0.62f * amb}, day);
    l.bounce = lerp(V3{0.02f, 0.02f, 0.03f}, V3{0.2f, 0.18f, 0.14f}, day);
    const Rgb day_sky = mix(rgb(0x9CC3E6), rgb(0xB7BEC6), cloud);
    Rgb clear = mix(rgb(0x0C1322), day_sky, day);
    const float twilight = std::exp(-elevation * elevation * 40.0f) * (1.0f - cloud);
    l.clear = mix(clear, rgb(0xE2A271), 0.4f * twilight);
    l.fog = to_linear3(l.clear);
    l.fog_near = fog ? camera_distance * 0.5f : camera_distance + size * 0.6f;
    l.fog_far = fog ? camera_distance * 2.0f : camera_distance + size * 2.5f;
    return l;
}

}  // namespace

struct GenesisScene::Mesh {
    GLuint vao = 0, vbo = 0;
    GLsizei count = 0;

    void upload(const std::vector<Vtx>& v) {
        if (!vao) {
            GenVertexArrays(1, &vao);
            GenBuffers(1, &vbo);
            BindVertexArray(vao);
            BindBuffer(ARRAY_BUFFER, vbo);
            VertexAttribPointer(0, 3, FLOAT, 0, sizeof(Vtx), reinterpret_cast<const void*>(offsetof(Vtx, p)));
            VertexAttribPointer(1, 3, FLOAT, 0, sizeof(Vtx), reinterpret_cast<const void*>(offsetof(Vtx, n)));
            VertexAttribPointer(2, 4, UNSIGNED_BYTE, 1, sizeof(Vtx), reinterpret_cast<const void*>(offsetof(Vtx, c)));
            EnableVertexAttribArray(0);
            EnableVertexAttribArray(1);
            EnableVertexAttribArray(2);
            BindVertexArray(0);
        }
        BindBuffer(ARRAY_BUFFER, vbo);
        BufferData(ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(Vtx)), v.data(), DYNAMIC_DRAW);
        BindBuffer(ARRAY_BUFFER, 0);
        count = static_cast<GLsizei>(v.size());
    }
    void draw() const {
        if (!count) return;
        BindVertexArray(vao);
        DrawArrays(TRIANGLES, 0, count);
    }
    void release() {
        if (vbo) DeleteBuffers(1, &vbo);
        if (vao) DeleteVertexArrays(1, &vao);
        vao = vbo = 0;
    }
};

struct GenesisScene::Gpu {
    GLuint prog = 0, shadow_prog = 0;
    GLint u_vp = -1, u_light = -1, u_eye = -1, u_sun_dir = -1, u_sun = -1, u_sky = -1, u_bounce = -1, u_fog = -1,
          u_fog_range = -1, u_shadow_map = -1, u_fires = -1, u_fire_count = -1, s_light = -1;
    Mesh ground, things;
    GLuint shadow_fbo = 0, shadow_tex = 0;
    GLuint msaa_fbo = 0, msaa_color = 0, msaa_depth = 0, out_fbo = 0, out_tex = 0;
    int w = 0, h = 0, samples = 4;
    std::vector<float> fires;  // x, h, y, strength

    Gpu() {
        prog = link(kVert, kFrag);
        shadow_prog = link(kShadowVert, kShadowFrag);
        auto u = [&](const char* n) { return GetUniformLocation(prog, n); };
        u_vp = u("u_vp"), u_light = u("u_light"), u_eye = u("u_eye"), u_sun_dir = u("u_sun_dir"), u_sun = u("u_sun");
        u_sky = u("u_sky"), u_bounce = u("u_bounce"), u_fog = u("u_fog"), u_fog_range = u("u_fog_range");
        u_shadow_map = u("u_shadow_map"), u_fires = u("u_fires"), u_fire_count = u("u_fire_count");
        s_light = GetUniformLocation(shadow_prog, "u_light");

        GenTextures(1, &shadow_tex);
        BindTexture(TEXTURE_2D, shadow_tex);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(DEPTH_COMPONENT24), kShadowSize, kShadowSize, 0, DEPTH_COMPONENT, FLOAT, nullptr);
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, static_cast<GLint>(CLAMP_TO_EDGE));
        TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, static_cast<GLint>(CLAMP_TO_EDGE));
        TexParameteri(TEXTURE_2D, TEXTURE_COMPARE_MODE, static_cast<GLint>(COMPARE_REF_TO_TEXTURE));
        TexParameteri(TEXTURE_2D, TEXTURE_COMPARE_FUNC, static_cast<GLint>(LEQUAL));
        BindTexture(TEXTURE_2D, 0);
        GenFramebuffers(1, &shadow_fbo);
        BindFramebuffer(FRAMEBUFFER, shadow_fbo);
        FramebufferTexture2D(FRAMEBUFFER, DEPTH_ATTACHMENT, TEXTURE_2D, shadow_tex, 0);
        DrawBuffer(NONE);
        ReadBuffer(NONE);
        const bool complete = CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
        BindFramebuffer(FRAMEBUFFER, 0);
        if (!complete) throw std::runtime_error("shadow framebuffer incomplete");
        GLint max_samples = 0;
        GetIntegerv(MAX_SAMPLES, &max_samples);
        samples = std::clamp(max_samples, 1, 4);
    }

    ~Gpu() {
        ground.release();
        things.release();
        release_targets();
        if (shadow_fbo) DeleteFramebuffers(1, &shadow_fbo);
        if (shadow_tex) DeleteTextures(1, &shadow_tex);
        if (prog) DeleteProgram(prog);
        if (shadow_prog) DeleteProgram(shadow_prog);
    }

    void release_targets() {
        if (msaa_fbo) DeleteFramebuffers(1, &msaa_fbo);
        if (out_fbo) DeleteFramebuffers(1, &out_fbo);
        if (msaa_color) DeleteRenderbuffers(1, &msaa_color);
        if (msaa_depth) DeleteRenderbuffers(1, &msaa_depth);
        if (out_tex) DeleteTextures(1, &out_tex);
        msaa_fbo = out_fbo = msaa_color = msaa_depth = out_tex = 0;
        w = h = 0;
    }

    void targets(int fw, int fh) {
        if (fw == w && fh == h) return;
        release_targets();
        w = fw, h = fh;
        GenRenderbuffers(1, &msaa_color);
        BindRenderbuffer(RENDERBUFFER, msaa_color);
        RenderbufferStorageMultisample(RENDERBUFFER, samples, RGBA8, w, h);
        GenRenderbuffers(1, &msaa_depth);
        BindRenderbuffer(RENDERBUFFER, msaa_depth);
        RenderbufferStorageMultisample(RENDERBUFFER, samples, DEPTH24_STENCIL8, w, h);
        BindRenderbuffer(RENDERBUFFER, 0);
        GenFramebuffers(1, &msaa_fbo);
        BindFramebuffer(FRAMEBUFFER, msaa_fbo);
        FramebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT0, RENDERBUFFER, msaa_color);
        FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_STENCIL_ATTACHMENT, RENDERBUFFER, msaa_depth);
        const bool msaa_ok = CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
        GenTextures(1, &out_tex);
        BindTexture(TEXTURE_2D, out_tex);
        TexImage2D(TEXTURE_2D, 0, static_cast<GLint>(RGBA8), w, h, 0, RGBA, UNSIGNED_BYTE, nullptr);
        TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, static_cast<GLint>(LINEAR));
        TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, static_cast<GLint>(LINEAR));
        BindTexture(TEXTURE_2D, 0);
        GenFramebuffers(1, &out_fbo);
        BindFramebuffer(FRAMEBUFFER, out_fbo);
        FramebufferTexture2D(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, out_tex, 0);
        const bool out_ok = CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
        BindFramebuffer(FRAMEBUFFER, 0);
        if (!msaa_ok || !out_ok) throw std::runtime_error("map framebuffer incomplete");
    }
};

GenesisScene::GenesisScene() = default;
GenesisScene::~GenesisScene() = default;

void GenesisScene::build_ground(const gv::Frame& f, const Style& style) {
    std::vector<Vtx> v;
    const int n = f.size;
    const float s = static_cast<float>(n);
    const Rgb skirt = mix(rgb(colors::ground("grass")), rgb(0x6E7B5E), 0.45f);
    auto skirt_rect = [&](float x0, float z0, float x1, float z1) { quad(v, {x0, -0.02f, z0}, {x0, -0.02f, z1}, {x1, -0.02f, z1}, {x1, -0.02f, z0}, skirt); };
    skirt_rect(-s, -s, 2 * s, 0);
    skirt_rect(-s, s, 2 * s, 2 * s);
    skirt_rect(-s, 0, 0, s);
    skirt_rect(s, 0, 2 * s, s);

    auto kind_at = [&](int x, int y) -> std::string_view {
        if (x < 0 || y < 0 || x >= n || y >= n) return {};
        return name_of(f.grounds, f.cells[static_cast<std::size_t>(y) * n + x].kind);
    };
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const gv::Ground& g = f.cells[static_cast<std::size_t>(y) * n + x];
            const std::string_view kind = name_of(f.grounds, g.kind);
            const Rgb c = cell_rgb(kind, x, y, false);
            const float fx = static_cast<float>(x), fy = static_cast<float>(y);
            const bool water = kind == "water";
            const float h = water ? -kWaterDepth : 0.0f;
            quad(v, {fx, h, fy}, {fx, h, fy + 1}, {fx + 1, h, fy + 1}, {fx + 1, h, fy}, c);
            if (water) {
                const Rgb bank = rgb(0x8C7A5C);
                if (kind_at(x - 1, y) != "water") quad(v, {fx, -kWaterDepth, fy}, {fx, 0, fy}, {fx, 0, fy + 1}, {fx, -kWaterDepth, fy + 1}, bank);
                if (kind_at(x + 1, y) != "water") quad(v, {fx + 1, -kWaterDepth, fy}, {fx + 1, 0, fy}, {fx + 1, 0, fy + 1}, {fx + 1, -kWaterDepth, fy + 1}, bank);
                if (kind_at(x, y - 1) != "water") quad(v, {fx, -kWaterDepth, fy}, {fx, 0, fy}, {fx + 1, 0, fy}, {fx + 1, -kWaterDepth, fy}, bank);
                if (kind_at(x, y + 1) != "water") quad(v, {fx, -kWaterDepth, fy + 1}, {fx, 0, fy + 1}, {fx + 1, 0, fy + 1}, {fx + 1, -kWaterDepth, fy + 1}, bank);
            } else if (kind == "forest") {
                const float tx = fx + 0.4f + 0.2f * hash(x, y, 5), ty = fy + 0.4f + 0.2f * hash(x, y, 6);
                cylinder(v, {tx, 0, ty}, 0.09f, 0.06f, 2.3f, 6, rgb(0x6B4A2B));
                if (style.crowns) {
                    const Rgb crown = mix(rgb(colors::ground("forest")), rgb(0x1F3D1C), 0.3f + 0.15f * hash(x, y, 7));
                    sphere(v, {tx, 2.55f, ty}, 0.74f, 8, 6, crown);
                }
            } else if (kind == "bush") {
                sphere(v, {fx + 0.5f, 0.05f, fy + 0.5f}, 0.34f, 8, 6, mix(rgb(colors::ground("bush")), rgb(0x2E4A22), 0.35f), 4);
            }
        }
    gpu_->ground.upload(v);
}

void GenesisScene::build_things(const gv::Frame& f, const Style& style) {
    std::vector<Vtx> v;
    const int n = f.size;
    auto ground_rgb_at = [&](int x, int y) {
        return cell_rgb(name_of(f.grounds, f.cells[static_cast<std::size_t>(y) * n + x].kind), x, y, false);
    };
    // What a cell still holds changes almost every frame at high speed, so it lives here and the trees do not.
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const gv::Ground& g = f.cells[static_cast<std::size_t>(y) * n + x];
            const std::string_view kind = name_of(f.grounds, g.kind);
            const float fx = static_cast<float>(x), fy = static_cast<float>(y);
            if ((kind == "forest" || kind == "bush") && g.stock_max > 0 && g.stock == 0)
                quad(v, {fx, 0.004f, fy}, {fx, 0.004f, fy + 1}, {fx + 1, 0.004f, fy + 1}, {fx + 1, 0.004f, fy}, cell_rgb(kind, x, y, true));
            if (kind == "rock")
                for (int i = 0; i < boulders(g); ++i) {
                    const float bx = fx + 0.2f + 0.5f * hash(x, y, 10 + i), by = fy + 0.2f + 0.5f * hash(x, y, 20 + i);
                    const float r = 0.14f + 0.12f * hash(x, y, 30 + i);
                    box(v, {bx - r, 0, by - r}, {bx + r, r * 1.3f, by + r}, scaled(rgb(0x8E8C86), 0.9f + 0.2f * hash(x, y, 40 + i)));
                }
            if (kind == "bush")
                for (int i = 0; i < std::min<int>(g.stock, 3); ++i) {
                    const float bx = fx + 0.3f + 0.2f * static_cast<float>(i), by = fy + 0.35f + 0.3f * hash(x, y, 50 + i);
                    box(v, {bx - 0.05f, 0.3f, by - 0.05f}, {bx + 0.05f, 0.4f, by + 0.05f}, rgb(0xB5463F));
                }
        }
    if (style.shelter)
        for (const gv::Shelter& s : f.shelters)
            if (s.rain > 0 && s.x >= 0 && s.y >= 0 && s.x < n && s.y < n) {
                const float x = s.x, y = s.y;
                quad(v, {x, 0.008f, y}, {x, 0.008f, y + 1}, {x + 1, 0.008f, y + 1}, {x + 1, 0.008f, y},
                     mix(ground_rgb_at(s.x, s.y), rgb(0x2563EB), 0.15f + 0.55f * s.rain));
            }

    for (const gv::Person& p : f.people) {
        if (p.home_x < 0) continue;
        const Rgb c = rgb(colors::person(p.id));
        const float x0 = p.home_x + 0.08f, x1 = p.home_x + 0.92f, y0 = p.home_y + 0.08f, y1 = p.home_y + 0.92f, w = 0.05f, h = 0.03f;
        const std::size_t from = v.size();
        box(v, {x0, 0, y0}, {x1, h, y0 + w}, c);
        box(v, {x0, 0, y1 - w}, {x1, h, y1}, c);
        box(v, {x0, 0, y0}, {x0 + w, h, y1}, c);
        box(v, {x1 - w, 0, y0}, {x1, h, y1}, c);
        glow(v, from, 0.4f);
    }

    const Rgb fibre = rgb(colors::matter("fiber"));
    for (const gv::Element& e : f.elements) {
        Rgb c = rgb(colors::matter(name_of(f.matters, e.matter)));
        c = mix(c, rgb(0x8A8A8A), 0.5f * std::clamp(e.wear, 0.0f, 1.0f));
        V3 lo, hi;
        element_box(e, lo, hi);
        box(v, lo, hi, scaled(c, 0.94f + 0.12f * hash(e.x, e.y, static_cast<int>(e.id % 97))));
        if (!e.tied) continue;
        if (e.flat) {
            const float cx = (lo.x + hi.x) * 0.5f, cz = (lo.z + hi.z) * 0.5f;
            box(v, {lo.x, hi.y, cz - 0.03f}, {hi.x, hi.y + 0.015f, cz + 0.03f}, fibre);
            box(v, {cx - 0.03f, hi.y, lo.z}, {cx + 0.03f, hi.y + 0.015f, hi.z}, fibre);
        } else {
            const float m = (lo.y + hi.y) * 0.5f;
            box(v, {lo.x - 0.02f, m - 0.04f, lo.z - 0.02f}, {hi.x + 0.02f, m + 0.04f, hi.z + 0.02f}, fibre);
        }
    }

    std::vector<std::uint8_t> on_cell(static_cast<std::size_t>(n) * n, 0);
    for (const gv::Piece& pc : f.loose) {
        if (pc.holder != gv::kNobody || pc.x < 0 || pc.y < 0 || pc.x >= n || pc.y >= n) continue;
        std::uint8_t& k = on_cell[static_cast<std::size_t>(pc.y) * n + pc.x];
        if (k >= 4) continue;
        const float ox = pc.x + 0.18f + 0.38f * static_cast<float>(k % 2), oy = pc.y + 0.18f + 0.38f * static_cast<float>(k / 2);
        ++k;
        box(v, {ox, 0, oy}, {ox + 0.24f, 0.1f, oy + 0.24f}, rgb(colors::matter(name_of(f.matters, pc.matter))));
    }

    gpu_->fires.clear();
    for (const gv::Fire& fire : f.fires) {
        const float cx = fire.x + 0.5f, cz = fire.y + 0.5f;
        box(v, {cx - 0.3f, 0, cz - 0.05f}, {cx + 0.3f, 0.09f, cz + 0.05f}, rgb(0x4A3020));
        box(v, {cx - 0.05f, 0.05f, cz - 0.3f}, {cx + 0.05f, 0.14f, cz + 0.3f}, rgb(0x4A3020));
        const std::size_t from = v.size();
        cylinder(v, {cx, 0.1f, cz}, 0.2f, 0.0f, 0.55f, 7, rgb(0xEA580C));
        cylinder(v, {cx, 0.1f, cz}, 0.1f, 0.0f, 0.38f, 6, rgb(0xFACC15));
        glow(v, from, 1.0f);
        if (gpu_->fires.size() < 4 * kMaxFires)
            gpu_->fires.insert(gpu_->fires.end(), {cx, 0.45f, cz, 1.2f + 0.15f * std::min(fire.fuel_hours, 6.0f)});
    }

    std::vector<std::uint8_t> crowd(static_cast<std::size_t>(n) * n, 0);
    for (const gv::Person& p : f.people) {
        if (p.x < 0 || p.y < 0 || p.x >= n || p.y >= n) continue;
        const std::uint8_t k = crowd[static_cast<std::size_t>(p.y) * n + p.x]++;
        const float cx = p.x + 0.5f + (k == 0 ? 0.0f : (k % 2 ? 0.22f : -0.22f)), cz = p.y + 0.5f + (k >= 3 ? 0.22f : 0.0f);
        const Rgb body = p.alive ? rgb(colors::person(p.id)) : rgb(0x8C8C8C);
        const Rgb head = mix(body, rgb(0xFFFFFF), 0.55f);
        if (!p.alive || p.act == "sleep") {
            box(v, {cx - 0.55f, 0, cz - 0.17f}, {cx + 0.4f, 0.24f, cz + 0.17f}, body);
            sphere(v, {cx + 0.55f, 0.14f, cz}, 0.13f, 8, 6, head);
        } else if (p.act == "rest") {
            cylinder(v, {cx, 0, cz}, 0.2f, 0.15f, 0.62f, 10, body);
            sphere(v, {cx, 0.8f, cz}, 0.14f, 10, 7, head);
        } else {
            cylinder(v, {cx, 0, cz}, 0.17f, 0.15f, 1.15f, 10, body);
            sphere(v, {cx, 1.33f, cz}, 0.14f, 10, 7, head);
            for (std::uint8_t i = 0; i < std::min<std::uint8_t>(p.carrying, 3); ++i) {
                const float hy = 0.72f + 0.16f * static_cast<float>(i);
                box(v, {cx + 0.16f, hy, cz - 0.07f}, {cx + 0.3f, hy + 0.13f, cz + 0.07f}, rgb(0x5B4636));
            }
        }
        if (p.id == style.selected) {
            const std::size_t from = v.size();
            const Rgb ring = from_imu32(style.accent);
            constexpr int kSegs = 28;
            for (int i = 0; i < kSegs; ++i) {
                const float a0 = 2 * kPi * static_cast<float>(i) / kSegs, a1 = 2 * kPi * static_cast<float>(i + 1) / kSegs;
                const V3 i0{cx + std::cos(a0) * 0.44f, 0.02f, cz + std::sin(a0) * 0.44f}, i1{cx + std::cos(a1) * 0.44f, 0.02f, cz + std::sin(a1) * 0.44f};
                const V3 o0{cx + std::cos(a0) * 0.56f, 0.02f, cz + std::sin(a0) * 0.56f}, o1{cx + std::cos(a1) * 0.56f, 0.02f, cz + std::sin(a1) * 0.56f};
                quad(v, i0, o0, o1, i1, ring);
            }
            glow(v, from, 1.0f);
        }
    }
    gpu_->things.upload(v);
}

void GenesisScene::fit(const gv::Frame& f, bool whole_world) {
    const float world = static_cast<float>(f.size);
    // Where people live: the median sleeping spot (or position) and the distance that holds most of them, so one
    // person living far away does not push the camera back until figures are specks.
    std::vector<float> xs, ys;
    for (const gv::Person& p : f.people)
        if (p.alive) {
            xs.push_back((p.home_x >= 0 ? p.home_x : p.x) + 0.5f);
            ys.push_back((p.home_x >= 0 ? p.home_y : p.y) + 0.5f);
        }
    if (whole_world || xs.empty()) {
        target_x_ = target_y_ = world * 0.5f;
        dist_ = std::clamp(world * 0.5f / tan_half_ * 1.05f, 4.0f, world * 2.0f);
        return;
    }
    auto median = [](std::vector<float> v) {
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    target_x_ = median(xs);
    target_y_ = median(ys);
    std::vector<float> reach;
    for (std::size_t i = 0; i < xs.size(); ++i) reach.push_back(std::max(std::abs(xs[i] - target_x_), std::abs(ys[i] - target_y_)));
    std::sort(reach.begin(), reach.end());
    const float r = reach[std::min(reach.size() - 1, reach.size() * 7 / 10)];
    const float extent = std::max(16.0f, 2 * r + 6);
    dist_ = std::clamp(extent * 0.5f / tan_half_ * 1.1f, 4.0f, world * 2.0f);
}

void GenesisScene::camera(ImVec2 size) {
    aspect_ = size.x / std::max(size.y, 1.0f);
    tan_half_ = std::tan(kFov * 0.5f);
    const V3 target{target_x_, 0.4f, target_y_};
    const V3 eye = target + V3{std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_)} * dist_;
    const M4 view = look_at_matrix(eye, target, {0, 1, 0});
    const M4 proj = perspective(kFov, aspect_, 0.1f, dist_ * 4.0f + 200.0f);
    view_proj_ = (proj * view).m;
    const V3 f = normalize(target - eye), s = normalize(cross(f, {0, 1, 0})), u = cross(s, f);
    eye_[0] = eye.x, eye_[1] = eye.y, eye_[2] = eye.z;
    fwd_[0] = f.x, fwd_[1] = f.y, fwd_[2] = f.z;
    right_[0] = s.x, right_[1] = s.y, right_[2] = s.z;
    up_[0] = u.x, up_[1] = u.y, up_[2] = u.z;
}

bool GenesisScene::project(float x, float y, float h, ImVec2& out) const {
    M4 vp;
    vp.m = view_proj_;
    const auto p = apply(vp, {x, h, y});
    if (p[3] <= 0.05f) return false;
    out = ImVec2(origin_.x + (p[0] / p[3] + 1) * 0.5f * size_.x, origin_.y + (1 - p[1] / p[3]) * 0.5f * size_.y);
    return true;
}

bool GenesisScene::hovered_cell(int& x, int& y) const {
    if (hover_x_ < 0) return false;
    x = hover_x_, y = hover_y_;
    return true;
}

void GenesisScene::pick(const gv::Frame& f, ImVec2 origin, ImVec2 size) {
    hovered_person_ = -1;
    hover_x_ = hover_y_ = -1;
    if (!ImGui::IsItemHovered()) return;
    const ImVec2 m = ImGui::GetIO().MousePos;
    const float nx = (m.x - origin.x) / size.x * 2 - 1, ny = 1 - (m.y - origin.y) / size.y * 2;
    const V3 eye{eye_[0], eye_[1], eye_[2]};
    const V3 dir = normalize(V3{fwd_[0], fwd_[1], fwd_[2]} + V3{right_[0], right_[1], right_[2]} * (nx * tan_half_ * aspect_) +
                             V3{up_[0], up_[1], up_[2]} * (ny * tan_half_));

    // People are picked on screen so a small figure stays easy to hit from far away.
    float best = 1e9f;
    for (const gv::Person& p : f.people) {
        const bool lying = !p.alive || p.act == "sleep";
        ImVec2 at;
        if (!project(p.x + 0.5f, p.y + 0.5f, lying ? 0.15f : p.act == "rest" ? 0.45f : 0.75f, at)) continue;
        const float d = std::hypot(at.x - m.x, at.y - m.y);
        const float depth = dot(V3{p.x + 0.5f, 0.7f, p.y + 0.5f} - eye, V3{fwd_[0], fwd_[1], fwd_[2]});
        const float radius = std::max(10.0f, 0.45f / (std::max(depth, 0.5f) * tan_half_) * size.y * 0.5f);
        if (d <= radius && d < best) best = d, hovered_person_ = p.id;
    }

    float t_hit = 1e9f;
    int hx = -1, hy = -1;
    if (dir.y < -1e-4f) {
        t_hit = -eye.y / dir.y;
        hx = static_cast<int>(std::floor(eye.x + dir.x * t_hit));
        hy = static_cast<int>(std::floor(eye.z + dir.z * t_hit));
    }
    for (const gv::Element& e : f.elements) {
        V3 lo, hi;
        element_box(e, lo, hi);
        float t = 0;
        if (ray_box(eye, dir, lo, hi, t) && t < t_hit) t_hit = t, hx = e.x, hy = e.y;
    }
    if (hx >= 0 && hy >= 0 && hx < f.size && hy < f.size) hover_x_ = hx, hover_y_ = hy;
}

bool GenesisScene::draw(const gv::Frame& f, const Style& style, ImVec2 origin, ImVec2 size) {
    clicked_ = false;
    if (!error_.empty()) return false;
    if (f.size <= 0 || size.x < 8 || size.y < 8) return true;
    try {
        if (!started_) {
            started_ = true;
            const char* missing = nullptr;
            if (!gl::load(&missing)) throw std::runtime_error(std::string("OpenGL 3.3 entry point missing: ") + (missing ? missing : "?"));
            gpu_ = std::make_unique<Gpu>();
        }
        const ImGuiIO& io = ImGui::GetIO();
        gpu_->targets(std::max(1, static_cast<int>(size.x * io.DisplayFramebufferScale.x)),
                      std::max(1, static_cast<int>(size.y * io.DisplayFramebufferScale.y)));

        const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
        const float world = static_cast<float>(f.size);
        if (hovered && io.MouseWheel != 0.0f) dist_ = std::clamp(dist_ * std::pow(0.88f, io.MouseWheel), 3.0f, std::max(20.0f, world * 2.0f));
        if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) {
            yaw_ -= io.MouseDelta.x * 0.008f;
            pitch_ = std::clamp(pitch_ + io.MouseDelta.y * 0.006f, 0.2f, 1.45f);
        }
        if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
            const float k = 2 * tan_half_ * dist_ / size.y;
            const float gx = fwd_[0], gz = fwd_[2], gl = std::max(std::hypot(gx, gz), 1e-4f);
            target_x_ += (-right_[0] * io.MouseDelta.x + gx / gl * io.MouseDelta.y) * k;
            target_y_ += (-right_[2] * io.MouseDelta.x + gz / gl * io.MouseDelta.y) * k;
            target_x_ = std::clamp(target_x_, -2.0f, world + 2);
            target_y_ = std::clamp(target_y_, -2.0f, world + 2);
        }
        if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const ImVec2 d = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
            clicked_ = std::hypot(d.x, d.y) < 4.0f;
        }
        origin_ = origin, size_ = size;
        camera(size);

        kinds_.resize(f.cells.size());
        for (std::size_t i = 0; i < f.cells.size(); ++i) kinds_[i] = f.cells[i].kind;
        if (kinds_ != built_kinds_ || built_crowns_ != style.crowns) {
            build_ground(f, style);
            built_kinds_ = kinds_;
            built_crowns_ = style.crowns;
        }
        if (built_tick_ != f.tick || built_shelter_ != style.shelter || built_selected_ != style.selected) {
            build_things(f, style);
            built_tick_ = f.tick;
            built_shelter_ = style.shelter;
            built_selected_ = style.selected;
        }
        pick(f, origin, size);

        const Light light = light_for(f, world, dist_);
        const V3 center{world * 0.5f, 0, world * 0.5f};
        const float r = world * 0.75f + 3;
        const V3 up = std::abs(light.sun_dir.y) > 0.99f ? V3{0, 0, -1} : V3{0, 1, 0};
        const M4 light_vp = ortho(-r, r, -r, r, 0.1f, r * 4) * look_at_matrix(center + light.sun_dir * (r * 2), center, up);

        GLint prev_fbo = 0, prev_viewport[4]{};
        GetIntegerv(FRAMEBUFFER_BINDING, &prev_fbo);
        GetIntegerv(VIEWPORT, prev_viewport);
        const bool scissor = IsEnabled(SCISSOR_TEST) != 0;
        Disable(SCISSOR_TEST);
        Disable(BLEND);
        Disable(CULL_FACE);
        Enable(DEPTH_TEST);
        DepthFunc(LESS);
        DepthMask(1);

        BindFramebuffer(FRAMEBUFFER, gpu_->shadow_fbo);
        Viewport(0, 0, kShadowSize, kShadowSize);
        Clear(DEPTH_BUFFER_BIT);
        UseProgram(gpu_->shadow_prog);
        UniformMatrix4fv(gpu_->s_light, 1, 0, light_vp.m.data());
        Enable(POLYGON_OFFSET_FILL);
        PolygonOffset(2.0f, 4.0f);
        gpu_->ground.draw();
        gpu_->things.draw();
        Disable(POLYGON_OFFSET_FILL);

        BindFramebuffer(FRAMEBUFFER, gpu_->msaa_fbo);
        Viewport(0, 0, gpu_->w, gpu_->h);
        ClearColor(light.clear.r, light.clear.g, light.clear.b, 1);
        Clear(COLOR_BUFFER_BIT | DEPTH_BUFFER_BIT);
        UseProgram(gpu_->prog);
        UniformMatrix4fv(gpu_->u_vp, 1, 0, view_proj_.data());
        UniformMatrix4fv(gpu_->u_light, 1, 0, light_vp.m.data());
        Uniform3fv(gpu_->u_eye, 1, eye_);
        const float sun_dir[3] = {light.sun_dir.x, light.sun_dir.y, light.sun_dir.z};
        const float sun[3] = {light.sun.x, light.sun.y, light.sun.z};
        const float sky[3] = {light.sky.x, light.sky.y, light.sky.z};
        const float bounce[3] = {light.bounce.x, light.bounce.y, light.bounce.z};
        const float fog[3] = {light.fog.x, light.fog.y, light.fog.z};
        Uniform3fv(gpu_->u_sun_dir, 1, sun_dir);
        Uniform3fv(gpu_->u_sun, 1, sun);
        Uniform3fv(gpu_->u_sky, 1, sky);
        Uniform3fv(gpu_->u_bounce, 1, bounce);
        Uniform3fv(gpu_->u_fog, 1, fog);
        Uniform2f(gpu_->u_fog_range, light.fog_near, light.fog_far);
        std::vector<float> fires = gpu_->fires;
        const float flicker = 0.9f + 0.1f * std::sin(static_cast<float>(ImGui::GetTime()) * 9.0f);
        for (std::size_t i = 3; i < fires.size(); i += 4) fires[i] *= flicker;
        if (!fires.empty()) Uniform4fv(gpu_->u_fires, static_cast<GLsizei>(fires.size() / 4), fires.data());
        Uniform1i(gpu_->u_fire_count, static_cast<GLint>(fires.size() / 4));
        ActiveTexture(TEXTURE0);
        BindTexture(TEXTURE_2D, gpu_->shadow_tex);
        Uniform1i(gpu_->u_shadow_map, 0);
        gpu_->ground.draw();
        gpu_->things.draw();

        BindFramebuffer(READ_FRAMEBUFFER, gpu_->msaa_fbo);
        BindFramebuffer(DRAW_FRAMEBUFFER, gpu_->out_fbo);
        BlitFramebuffer(0, 0, gpu_->w, gpu_->h, 0, 0, gpu_->w, gpu_->h, COLOR_BUFFER_BIT, NEAREST);

        BindFramebuffer(FRAMEBUFFER, static_cast<GLuint>(prev_fbo));
        Viewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);
        if (scissor) Enable(SCISSOR_TEST);
        Disable(DEPTH_TEST);
        BindTexture(TEXTURE_2D, 0);
        BindVertexArray(0);
        UseProgram(0);

        ImGui::GetWindowDrawList()->AddImageRounded(static_cast<ImTextureID>(gpu_->out_tex), origin, ImVec2(origin.x + size.x, origin.y + size.y),
                                                    ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 10.0f);
        return true;
    } catch (const std::exception& e) {
        error_ = e.what();
        gpu_.reset();
        return false;
    }
}

}  // namespace ase::viewer
