#pragma once

// GLSL of the 3D map: a forward pass into a linear HDR target, half-resolution ambient occlusion from the depth
// buffer, and a composite that adds fog, weather, tone mapping and the colour grade.

namespace ase::viewer::shaders {

// Mesh kinds, set per draw call; they choose the surface model in the fragment shader.
enum Kind : int { Solid = 0, Foliage = 1, Water = 2, Ground = 3, Figure = 4, Unlit = 5 };

// Vertex alpha codes for surfaces that keep their own colour: 255 takes the instance tint, 0 is a plain surface,
// the rest name a material whose detail and lighting the fragment shader draws.
enum Material : int { Plain = 0, Glass = 1, Lamp = 2, Brick = 3, Plaster = 4, Timber = 5, Masonry = 6, RoofTile = 7,
                      Slate = 8, Concrete = 9, Metal = 10, Thatch = 11, Tinted = 255 };

#define ASE_GLSL_WIND                                                                                         \
    "vec3 sway(vec3 w, mat4 m, vec3 local) {\n"                                                               \
    "    if (u_kind != 1) return w;\n"                                                                        \
    "    float h = max(local.y * length(m[1].xyz), 0.0);\n"                                                   \
    "    float ph = dot(m[3].xz, vec2(0.13, 0.071)) + u_time * 1.7;\n"                                       \
    "    float s = sin(ph) + 0.35 * sin(ph * 2.3 + 1.7) + 0.15 * sin(ph * 5.1 + local.x * 3.0);\n"            \
    "    float k = u_wind * min(0.018 * h + 0.006 * h * h, 0.9);\n"                                           \
    "    return w + vec3(0.8, 0.0, 0.6) * (s * 0.6 + 0.4) * k;\n"                                             \
    "}\n"

constexpr const char* kVertex =
    "#version 330 core\n"
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 1) in vec3 a_nrm;\n"
    "layout(location = 2) in vec4 a_col;\n"
    "layout(location = 3) in vec4 i_m0;\n"
    "layout(location = 4) in vec4 i_m1;\n"
    "layout(location = 5) in vec4 i_m2;\n"
    "layout(location = 6) in vec4 i_m3;\n"
    "layout(location = 7) in vec4 i_tint;\n"
    "uniform mat4 u_vp;\n"
    "uniform mat4 u_light;\n"
    "uniform int u_interior;\n"
    "uniform int u_kind;\n"
    "uniform float u_time;\n"
    "uniform float u_wind;\n"
    "out vec3 v_nrm;\n"
    "out vec3 v_col;\n"
    "out vec4 v_lpos;\n"
    "out vec3 v_wpos;\n"
    "out float v_ao;\n"
    "out float v_rise;\n"
    "out float v_h;\n"
    "flat out int v_code;\n" ASE_GLSL_WIND
    "void main() {\n"
    "    mat4 m = mat4(i_m0, i_m1, i_m2, i_m3);\n"
    "    vec4 w = m * vec4(a_pos, 1.0);\n"
    "    w.xyz = sway(w.xyz, m, a_pos);\n"
    // tint.a carries ground contact, plus 2 on the instances of the building opened by a click.
    "    float open = step(1.5, i_tint.a);\n"
    "    v_rise = open > 0.5 ? w.y - m[3].y : (u_interior != 0 ? 1e7 : -1e7);\n"
    "    v_h = w.y - m[3].y;\n"
    "    v_nrm = mat3(m) * a_nrm;\n"
    "    int code = int(a_col.a * 255.0 + 0.5);\n"
    "    v_code = code;\n"
    "    float tinted = code >= 200 ? 1.0 : 0.0;\n"
    "    v_col = pow(a_col.rgb, vec3(2.2)) * mix(vec3(1.0), i_tint.rgb, tinted);\n"
    "    v_ao = mix(1.0, smoothstep(0.0, 1.6, a_pos.y * length(m[1].xyz)), clamp(i_tint.a - 2.0 * open, 0.0, 1.0));\n"
    "    v_wpos = w.xyz;\n"
    "    v_lpos = u_light * w;\n"
    "    gl_Position = u_vp * w;\n"
    "}\n";

constexpr const char* kFragment = R"(#version 330 core
in vec3 v_nrm;
in vec3 v_col;
in vec4 v_lpos;
in vec3 v_wpos;
in float v_ao;
in float v_rise;
in float v_h;
flat in int v_code;
uniform float u_cut;
uniform int u_kind;
uniform float u_natural;
uniform sampler2DShadow u_shadow;
uniform sampler2D u_heights;
uniform sampler2D u_occupancy;
uniform sampler2D u_terrain;
uniform vec2 u_tiles;
uniform vec2 u_hsize;
uniform vec3 u_sun_dir;
uniform vec3 u_sun;
uniform vec3 u_sky;
uniform vec3 u_ground;
uniform vec3 u_view_dir;
uniform float u_texel;
uniform float u_time;
uniform float u_wet;
uniform float u_snow;
uniform float u_rain;
uniform float u_night;
uniform float u_water_level;
uniform int u_nlamps;
uniform vec4 u_lamps[24];
out vec4 o_color;

float hash1(vec3 p) { p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), u.x), mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), u.x), u.y);
}
float fbm(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) { s += a * vnoise(p); p = p * 2.03 + 17.1; a *= 0.5; }
    return s;
}
// Fades a pattern out before its period gets near a pixel, so distant walls stay calm instead of shimmering.
float detail(float period) { return 1.0 - smoothstep(0.25, 0.7, length(fwidth(v_wpos)) / period); }

const vec2 kPoisson[12] = vec2[](vec2(-0.326, -0.406), vec2(-0.840, -0.074), vec2(-0.696, 0.457), vec2(-0.203, 0.621),
                                 vec2(0.962, -0.195), vec2(0.473, -0.480), vec2(0.519, 0.767), vec2(0.185, -0.893),
                                 vec2(0.507, 0.064), vec2(0.896, 0.412), vec2(-0.322, -0.933), vec2(-0.792, -0.598));

float shadow_at(float spread) {
    vec3 p = v_lpos.xyz / v_lpos.w * 0.5 + 0.5;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0) return 1.0;
    float a = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    mat2 r = mat2(cos(a), sin(a), -sin(a), cos(a));
    float s = 0.0;
    for (int i = 0; i < 12; ++i) s += texture(u_shadow, vec3(p.xy + r * kPoisson[i] * u_texel * spread, p.z - 0.0005));
    return s / 12.0;
}

float terrain_height(vec2 xz) { return texture(u_heights, (xz / 10.0 + 0.5) / u_hsize).r; }

// Surface detail of the building materials, in world space.
vec3 material(vec3 c, vec3 n, int code, out float rough, out float spec) {
    rough = 0.8;
    spec = 0.04;
    vec3 p = v_wpos;
    bool wall = abs(n.y) < 0.4;
    vec2 q = abs(n.x) > abs(n.z) ? p.zy : p.xy;
    float grain = vnoise(q * 3.1 + p.y) - 0.5;
    if (code == 3) {  // brick: running bond, mortar a shade lighter
        float row = floor(q.y / 0.075);
        vec2 b = vec2(q.x / 0.215 + 0.5 * mod(row, 2.0), q.y / 0.075);
        vec2 f = fract(b);
        float mortar = max(step(f.x, 0.06), step(f.y, 0.14));
        float tone = hash2(floor(b)) - 0.5;
        float k = detail(0.075);
        c *= 1.0 + tone * 0.22 * k;
        c = mix(c, vec3(0.42, 0.40, 0.36), mortar * 0.55 * k);
        rough = 0.9;
    } else if (code == 4) {  // plaster: blotches and a faint wash
        c *= 1.0 + (fbm(q * 0.9) - 0.5) * 0.16 + grain * 0.04;
    } else if (code == 5) {  // planks or timber: grain along the board
        vec2 g = abs(n.y) > 0.6 ? p.xz : q;
        float board = floor(g.y / 0.22);
        c *= 1.0 + (hash2(vec2(board, floor(g.x / 2.7 + board * 0.37))) - 0.5) * 0.24 * detail(0.22);
        c *= 1.0 - step(fract(g.y / 0.22), 0.07) * 0.35 * detail(0.22);
        c *= 1.0 + (vnoise(vec2(g.x * 0.8, g.y * 22.0)) - 0.5) * 0.12;
    } else if (code == 6) {  // stone masonry: irregular coursed blocks
        float row = floor(q.y / 0.32);
        vec2 b = vec2(q.x / (0.45 + 0.2 * hash2(vec2(row, 3.0))) + hash2(vec2(row, 7.0)), q.y / 0.32);
        vec2 f = fract(b);
        float joint = max(step(f.x, 0.05), step(f.y, 0.08));
        float k = detail(0.32);
        c *= 1.0 + (hash2(floor(b)) - 0.5) * 0.3 * k + grain * 0.08;
        c *= 1.0 - joint * 0.4 * k;
        rough = 0.9;
    } else if (code == 7 || code == 8) {  // clay tile or slate: courses down the slope
        vec2 g = p.xz;
        float course = (code == 7 ? 0.3 : 0.24);
        float along = abs(n.x) > abs(n.z) ? p.z : p.x;
        float rowc = floor((p.y) / (course * 0.55));
        float f = fract(p.y / (course * 0.55));
        float k = detail(course * 0.55);
        c *= 1.0 - smoothstep(0.75, 1.0, f) * 0.35 * k;
        c *= 1.0 + (hash2(vec2(rowc, floor(along / (code == 7 ? 0.25 : 0.32)))) - 0.5) * 0.22 * k;
        c *= 1.0 + (fbm(g * 0.35) - 0.5) * 0.25;
        rough = code == 7 ? 0.75 : 0.55;
        spec = code == 8 ? 0.07 : 0.04;
    } else if (code == 9) {  // concrete: fine stain and formwork seams
        c *= 1.0 + (fbm(q * 0.6) - 0.5) * 0.14 + grain * 0.05;
        c *= 1.0 - step(fract(q.y / 1.2), 0.02) * 0.15 * detail(1.2);
    } else if (code == 10) {
        rough = 0.35;
        spec = 0.3;
    } else if (code == 11) {  // thatch: straw streaks down the slope
        c *= 1.0 + (vnoise(vec2((p.x + p.z) * 9.0, p.y * 1.5)) - 0.5) * 0.35;
        rough = 1.0;
    }
    // Age: grime rising from the ground and streaks under the eaves.
    if (wall && code >= 3 && code <= 9) {
        float base = smoothstep(0.0, 1.1, v_h + (vnoise(q * 1.7) - 0.5) * 0.4);
        float streak = vnoise(vec2((p.x + p.z) * 2.3, 0.0)) * smoothstep(1.2, 4.0, v_h);
        c *= mix(0.7, 1.0, base) * (1.0 - streak * 0.08);
    }
    return c;
}

void main() {
    if (v_rise > u_cut) discard;
    // A cut-open building shows the inside of its walls: light those faces from the room.
    vec3 n = normalize(gl_FrontFacing || u_cut > 1000.0 ? v_nrm : -v_nrm);
    vec3 V = -u_view_dir;
    vec3 L = -u_sun_dir;
    vec3 albedo = v_col;

    if (u_kind == 5) {
        o_color = vec4(albedo * 1.6, 1.0);
        return;
    }

    if (u_kind == 2) {
        float depth = max(u_water_level - terrain_height(v_wpos.xz), 0.0);
        vec2 uv = v_wpos.xz;
        float t = u_time;
        float e = 0.35;
        float hx = fbm(uv * 0.22 + vec2(t * 0.05, t * 0.03)) - fbm(uv * 0.22 + vec2(e, 0.0) + vec2(t * 0.05, t * 0.03));
        float hz = fbm(uv * 0.22 + vec2(t * 0.05, t * 0.03)) - fbm(uv * 0.22 + vec2(0.0, e) + vec2(t * 0.05, t * 0.03));
        float rx = 0.0, rz = 0.0;
        if (u_rain > 0.0) {
            vec2 cell = floor(uv * 0.9), f = fract(uv * 0.9) - 0.5;
            float ph = fract(t * 0.9 + hash2(cell));
            float r = length(f) - ph * 0.5;
            float ring = sin(r * 40.0) * exp(-abs(r) * 18.0) * (1.0 - ph);
            rx = f.x * ring * 0.9 * u_rain;
            rz = f.y * ring * 0.9 * u_rain;
        }
        vec3 wn = normalize(vec3(hx * 1.4 + rx, 1.0, hz * 1.4 + rz));
        vec3 shallow = vec3(0.10, 0.13, 0.085), deep = vec3(0.012, 0.035, 0.045);
        vec3 body = mix(deep, shallow, exp(-depth * 0.85));
        float sh = shadow_at(1.5);
        float fres = 0.02 + 0.98 * pow(1.0 - max(dot(wn, V), 0.0), 5.0);
        vec3 refl = mix(u_ground * 0.6, u_sky * 1.25, 0.7);
        vec3 c = body * (u_sky * 0.9 + u_sun * max(dot(wn, L), 0.0) * sh * 0.35);
        c = mix(c, refl, fres * 0.85);
        vec3 hv = normalize(L + V);
        c += u_sun * pow(max(dot(wn, hv), 0.0), 420.0) * 6.0 * sh;
        float foam = smoothstep(0.32, 0.0, depth) * (0.55 + 0.45 * vnoise(uv * 2.5 + t * 0.4));
        c = mix(c, (u_sky + u_sun * sh * 0.6) * 0.75, foam * 0.55);
        for (int i = 0; i < u_nlamps; ++i) {
            vec3 d = u_lamps[i].xyz - v_wpos;
            float k = u_lamps[i].w / (1.0 + dot(d, d) * 0.12);
            c += vec3(1.0, 0.62, 0.32) * k * 0.25;
        }
        o_color = vec4(c, 1.0);
        return;
    }

    float rough = 0.85, spec = 0.035;
    if (u_kind == 0 || u_kind == 1 || u_kind == 4) {
        float lum = dot(albedo, vec3(0.2126, 0.7152, 0.0722));
        albedo = mix(albedo, vec3(lum), u_natural) * mix(1.0, 0.86, u_natural);
        // Painted white is not a light: keep albedo under what real paint and plaster reflect.
        albedo = albedo / (1.0 + albedo * 0.6);
    }
    if (u_kind == 3) {
        float big = fbm(v_wpos.xz * 0.045), mid = fbm(v_wpos.xz * 0.21 + 7.0), small = vnoise(v_wpos.xz * 1.3);
        albedo *= mix(0.7, 1.15, big) * mix(0.85, 1.08, mid) * mix(0.92, 1.05, small);
        float green = clamp((albedo.g - albedo.r) * 12.0, 0.0, 1.0);
        albedo = mix(albedo, vec3(0.15, 0.12, 0.065), smoothstep(0.5, 0.8, big) * 0.45 * green);
        albedo = mix(albedo, albedo * vec3(0.78, 0.9, 0.7), smoothstep(0.55, 0.3, mid) * 0.5 * green);
        vec2 tile = floor(v_wpos.xz / 10.0);
        int ground = int(texture(u_terrain, (tile + 0.5) / u_tiles).r * 255.0 + 0.5);
        if (ground == 3) {
            // Ploughed rows, turned with the tile so neighbouring fields do not line up.
            bool across = hash2(tile) > 0.5;
            float row = fract((across ? v_wpos.x : v_wpos.z) / 0.9);
            float k = detail(0.9);
            albedo *= mix(1.0, 0.72 + 0.4 * smoothstep(0.15, 0.5, row) * smoothstep(0.95, 0.6, row), k);
        }
        float slope = 1.0 - n.y;
        albedo = mix(albedo, vec3(0.16, 0.15, 0.13), smoothstep(0.35, 0.7, slope) * 0.7);
    }
    if (v_code > 0 && v_code < 200 && v_code != 1 && v_code != 2) albedo = material(albedo, n, v_code, rough, spec);

    // Weather on the surface: rain darkens what soaks and opens puddles on flat ground, snow settles on what faces up.
    float porous = u_kind == 3 ? 1.0 : (u_kind == 1 ? 0.5 : 0.65);
    float puddle = 0.0;
    if (u_wet > 0.0) {
        albedo *= 1.0 - 0.42 * u_wet * porous;
        if (u_kind == 3 && n.y > 0.97) puddle = smoothstep(0.62, 0.68, fbm(v_wpos.xz * 0.13)) * u_wet;
        albedo *= 1.0 - puddle * 0.6;
        rough = mix(rough, 0.25, u_wet * 0.6);
        spec = mix(spec, 0.12, u_wet);
    }
    if (u_snow > 0.0 && u_kind != 4) {
        float cover = u_snow * smoothstep(0.45, 0.8, n.y + (vnoise(v_wpos.xz * 0.7) - 0.5) * 0.45);
        if (u_kind == 1) cover *= 0.8;
        albedo = mix(albedo, vec3(0.78, 0.8, 0.84), cover);
        rough = mix(rough, 0.6, cover);
    }

    float spread = u_kind == 1 ? 2.6 : 1.9;
    float ndl = dot(n, L);
    float diffuse = u_kind == 1 ? clamp((ndl + 0.45) / 1.45, 0.0, 1.0) : max(ndl, 0.0);
    float sh = diffuse > 0.0 ? shadow_at(spread) : 0.0;
    float ao = mix(0.5, 1.0, v_ao);
    vec3 amb = mix(u_ground, u_sky, n.y * 0.5 + 0.5) * ao;
    vec3 c = albedo * (amb + u_sun * diffuse * sh * mix(0.8, 1.0, v_ao));
    if (u_kind == 1) c += albedo * u_sun * sh * pow(max(dot(V, -L), 0.0), 3.0) * 0.25;

    vec3 hv = normalize(L + V);
    float power = mix(240.0, 12.0, rough);
    c += u_sun * sh * spec * pow(max(dot(n, hv), 0.0), power) * (power + 8.0) / 25.0 * step(0.0, ndl);
    if (puddle > 0.0) {
        float fres = 0.04 + 0.96 * pow(1.0 - max(dot(vec3(0, 1, 0), V), 0.0), 5.0);
        c = mix(c, u_sky * 0.55, puddle * (0.18 + fres));
    }

    if (v_code == 1) {
        // Glass: dark with the sky in it by day; at night a window glows while people are awake inside.
        float fres = 0.04 + 0.96 * pow(1.0 - max(dot(n, V), 0.0), 5.0);
        c = vec3(0.012, 0.016, 0.02) * (amb + u_sun * sh) + mix(u_ground, u_sky, 0.6) * (0.22 + fres * 0.6);
        vec2 tile = floor(v_wpos.xz / 10.0);
        float level = texture(u_occupancy, (tile + 0.5) / u_tiles).r;
        float pane = hash1(floor(v_wpos * vec3(0.7, 0.36, 0.7)));
        float on = level > 0.0 ? step(pane, 0.3 + 0.7 * level) : 0.0;
        float flicker = 0.92 + 0.08 * vnoise(vec2(u_time * 0.7, pane * 40.0));
        c += vec3(1.0, 0.58, 0.28) * on * u_night * 0.55 * flicker;
    } else if (v_code == 2) {
        c = mix(c, vec3(1.0, 0.66, 0.36) * 3.2, u_night);
    }

    for (int i = 0; i < u_nlamps; ++i) {
        vec3 d = u_lamps[i].xyz - v_wpos;
        float d2 = dot(d, d);
        float k = u_lamps[i].w / (1.0 + d2 * 0.18) * smoothstep(240.0, 30.0, d2);
        float wrap = clamp((dot(n, normalize(d)) + 0.3) / 1.3, 0.0, 1.0);
        c += albedo * vec3(1.0, 0.64, 0.34) * k * wrap;
    }
    o_color = vec4(c, 1.0);
}
)";

constexpr const char* kDepthVertex =
    "#version 330 core\n"
    "layout(location = 0) in vec3 a_pos;\n"
    "layout(location = 3) in vec4 i_m0;\n"
    "layout(location = 4) in vec4 i_m1;\n"
    "layout(location = 5) in vec4 i_m2;\n"
    "layout(location = 6) in vec4 i_m3;\n"
    "layout(location = 7) in vec4 i_tint;\n"
    "uniform mat4 u_light;\n"
    "uniform int u_interior;\n"
    "uniform int u_kind;\n"
    "uniform float u_time;\n"
    "uniform float u_wind;\n"
    "out float v_rise;\n" ASE_GLSL_WIND
    "void main() {\n"
    "    mat4 m = mat4(i_m0, i_m1, i_m2, i_m3);\n"
    "    vec4 w = m * vec4(a_pos, 1.0);\n"
    "    w.xyz = sway(w.xyz, m, a_pos);\n"
    "    v_rise = i_tint.a > 1.5 ? w.y - m[3].y : (u_interior != 0 ? 1e7 : -1e7);\n"
    "    gl_Position = u_light * w;\n"
    "}\n";

constexpr const char* kDepthFragment = R"(#version 330 core
in float v_rise;
uniform float u_cut;
void main() {
    if (v_rise > u_cut) discard;
}
)";

constexpr const char* kFullscreen = R"(#version 330 core
out vec2 v_uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    v_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// Ambient occlusion from the resolved depth of an orthographic view: view-space position is linear in depth.
constexpr const char* kOcclusion = R"(#version 330 core
in vec2 v_uv;
uniform sampler2D u_depth;
uniform vec2 u_half;    // half extent of the view in metres (x, y)
uniform vec2 u_range;   // near, far
uniform vec2 u_texel;   // one full-resolution texel in uv
uniform float u_radius; // metres
out float o_ao;
vec3 at(vec2 uv) {
    float d = texture(u_depth, uv).r;
    return vec3((uv * 2.0 - 1.0) * u_half, -(u_range.x + d * (u_range.y - u_range.x)));
}
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
void main() {
    float d0 = texture(u_depth, v_uv).r;
    if (d0 >= 1.0) { o_ao = 1.0; return; }
    vec3 p = at(v_uv);
    vec3 px = at(v_uv + vec2(u_texel.x, 0.0)) - p, nx = p - at(v_uv - vec2(u_texel.x, 0.0));
    vec3 py = at(v_uv + vec2(0.0, u_texel.y)) - p, ny = p - at(v_uv - vec2(0.0, u_texel.y));
    vec3 dx = abs(px.z) < abs(nx.z) ? px : nx, dy = abs(py.z) < abs(ny.z) ? py : ny;
    vec3 n = normalize(cross(dx, dy));
    float pix = 2.0 * u_half.y * u_texel.y;
    float r = max(u_radius, pix * 3.0);
    float a0 = hash2(gl_FragCoord.xy) * 6.2831853;
    vec3 t = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0, 1, 0)) : cross(n, vec3(1, 0, 0)));
    vec3 b = cross(n, t);
    float occ = 0.0;
    const int N = 12;
    for (int i = 0; i < N; ++i) {
        float fi = (float(i) + 0.5) / float(N);
        float ang = a0 + float(i) * 2.399963;
        float rad = sqrt(fi) * r;
        float up = sqrt(1.0 - fi) * r;
        vec3 s = p + (t * cos(ang) + b * sin(ang)) * rad + n * (up * 0.6 + pix * 0.5);
        vec2 uv = (s.xy / u_half) * 0.5 + 0.5;
        if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) continue;
        float sz = at(uv).z;
        float diff = sz - s.z;
        occ += step(0.03, diff) * smoothstep(0.0, 1.0, r / abs(p.z - sz));
    }
    o_ao = clamp(1.0 - occ / float(N) * 1.25, 0.0, 1.0);
}
)";

constexpr const char* kComposite = R"(#version 330 core
in vec2 v_uv;
uniform sampler2D u_color;
uniform sampler2D u_depth;
uniform sampler2D u_ao;
uniform vec3 u_cam_pos;
uniform vec3 u_cam_right;  // scaled by the half width of the view
uniform vec3 u_cam_up;     // scaled by the half height
uniform vec3 u_cam_fwd;
uniform vec2 u_res;
uniform vec2 u_range;
uniform float u_focus;       // view depth of the camera target
uniform vec3 u_fog;
uniform float u_fog_far;     // density with depth behind the target
uniform float u_fog_low;     // density of the mist lying over low ground
uniform float u_water_level;
uniform float u_exposure;
uniform float u_time;
uniform float u_rain;
uniform float u_snowfall;
uniform float u_ao_on;
uniform vec3 u_bg_top;
uniform vec3 u_bg_bottom;
uniform float u_sat;
uniform vec3 u_shadow_tint;
uniform vec3 u_light_tint;
out vec4 o_color;
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
float lin(float d) { return u_range.x + d * (u_range.y - u_range.x); }
void main() {
    vec2 uv = v_uv;
    float d = texture(u_depth, uv).r;
    vec3 c;
    if (d >= 1.0) {
        c = mix(u_bg_bottom, u_bg_top, smoothstep(0.0, 1.0, uv.y));
    } else {
        c = texture(u_color, uv).rgb;
        if (u_ao_on > 0.5) {
            // Depth-aware upsampling of the half-resolution occlusion.
            vec2 ht = 2.0 / u_res;
            float z0 = lin(d), sum = 0.0, wsum = 0.0;
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x) {
                    vec2 o = vec2(x, y) * ht;
                    float zz = lin(texture(u_depth, uv + o).r);
                    float w = exp(-abs(zz - z0) * 2.0);
                    sum += texture(u_ao, uv + o).r * w;
                    wsum += w;
                }
            float ao = sum / max(wsum, 1e-4);
            c *= mix(1.0, ao, 0.85);
        }
        vec2 ndc = uv * 2.0 - 1.0;
        vec3 w = u_cam_pos + u_cam_right * ndc.x + u_cam_up * ndc.y + u_cam_fwd * lin(d);
        float behind = max(lin(d) - u_focus - 40.0, 0.0);
        float fog = 1.0 - exp(-behind * u_fog_far);
        fog = max(fog, (1.0 - exp(-u_fog_low * 6.0)) * exp(-max(w.y - u_water_level - 0.4, 0.0) * 0.3));
        c = mix(c, u_fog, clamp(fog, 0.0, 0.92));
    }

    if (u_rain > 0.0) {
        vec2 p = gl_FragCoord.xy;
        float streaks = 0.0;
        for (int l = 0; l < 3; ++l) {
            float s = 1.0 + float(l) * 0.7;
            vec2 q = vec2(p.x + p.y * 0.18, p.y + u_time * 900.0 / s) / vec2(3.0 * s, 46.0 * s);
            vec2 cell = floor(q);
            float h = hash2(cell + float(l) * 13.0);
            float y = fract(q.y + h);
            float x = abs(fract(q.x) - 0.5);
            streaks += step(0.86, h) * smoothstep(0.12, 0.0, x) * smoothstep(0.0, 0.25, y) * smoothstep(1.0, 0.55, y) / s;
        }
        c = mix(c, u_fog * 1.25 + 0.03, clamp(streaks * 0.22 * u_rain, 0.0, 0.4));
    }
    if (u_snowfall > 0.0) {
        vec2 p = gl_FragCoord.xy;
        float flakes = 0.0;
        for (int l = 0; l < 3; ++l) {
            float s = 9.0 + float(l) * 7.0;
            vec2 q = p / s + vec2(sin(u_time * 0.6 + float(l)) * 0.6, u_time * (1.3 - float(l) * 0.3));
            vec2 cell = floor(q);
            float h = hash2(cell + float(l) * 7.0);
            vec2 f = fract(q) - 0.5 - (vec2(hash2(cell + 1.3), hash2(cell + 2.7)) - 0.5) * 0.6;
            flakes += step(0.7, h) * smoothstep(0.11 - float(l) * 0.025, 0.0, length(f));
        }
        c = mix(c, vec3(0.9, 0.92, 0.95) * max(u_exposure, 0.6), clamp(flakes * 0.85 * u_snowfall, 0.0, 0.9));
    }

    c *= u_exposure;
    c = aces(c);
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.3);
    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = mix(vec3(l), c, u_sat);
    c *= mix(u_shadow_tint, u_light_tint, smoothstep(0.1, 0.7, l));
    vec2 v = uv - 0.5;
    c *= 1.0 - dot(v, v) * 0.42;
    c = pow(max(c, 0.0), vec3(1.0 / 2.2));
    c += (hash2(gl_FragCoord.xy + fract(u_time) * 91.0) - 0.5) * 0.012;
    o_color = vec4(c, 1.0);
}
)";

#undef ASE_GLSL_WIND

}  // namespace ase::viewer::shaders
