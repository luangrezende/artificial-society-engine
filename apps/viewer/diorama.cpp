#include "diorama.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>

namespace ase::viewer {

namespace {

constexpr float kTW = 32, kTH = 16, kEH = 9, kBase = -3.2f;
constexpr std::array<float, 6> kElev = {1.0f, 0.45f, 1.15f, 1.08f, 2.7f, 1.12f};

constexpr ImU32 hex(std::uint32_t v) { return IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255); }

constexpr std::array<ImU32, 6> kTop = {hex(0x8BD448), hex(0x34B4F2), hex(0x5DBA3C), hex(0xF5CB4E), hex(0xC9C4BC), hex(0x76C83E)};
constexpr std::array<ImU32, 6> kSide = {hex(0xB37A45), hex(0x2B93CC), hex(0xA06A3A), hex(0xC48A45), hex(0xA49F98), hex(0xAA7442)};

ImU32 shade(ImU32 c, float k) {
    auto ch = [&](int s) { return static_cast<ImU32>(std::clamp(static_cast<float>((c >> s) & 0xFF) * k, 0.0f, 255.0f)) << s; };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (c & IM_COL32_A_MASK);
}

ImU32 mix(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto ch = [&](int s) {
        const float x = static_cast<float>((a >> s) & 0xFF), y = static_cast<float>((b >> s) & 0xFF);
        return static_cast<ImU32>(x + (y - x) * t) << s;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
}

float hash(int x, int y, int salt = 0) {
    const double n = std::sin(x * 127.1 + y * 311.7 + salt * 74.7) * 43758.5453;
    return static_cast<float>(n - std::floor(n));
}

ImU32 activity_color(std::string_view a) {
    if (a == "idle") return hex(0xB7BDB9);
    if (a == "move_to" || a == "explore") return hex(0xF4F1E8);
    if (a == "gather" || a == "deposit" || a == "take") return hex(0xF2B93B);
    if (a == "eat" || a == "drink") return hex(0xF08A3C);
    if (a == "rest" || a == "sleep") return hex(0x6E8FEA);
    if (a == "build" || a == "build_road") return hex(0xC9633D);
    if (a == "plant") return hex(0x6FA34A);
    if (a == "form_group" || a == "join_group" || a == "leave_group" || a == "vote" || a == "vote_law" || a == "run_for_office" ||
        a == "propose_law")
        return hex(0x9C7BEA);
    if (a == "work" || a == "buy" || a == "sell" || a == "study") return hex(0x2BA3A3);
    return hex(0xE56FAE);
}

ImVec2 lerp(ImVec2 a, ImVec2 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

}  // namespace

void Diorama::poly(std::initializer_list<ImVec2> pts, ImU32 col) {
    dl_->AddConvexPolyFilled(pts.begin(), static_cast<int>(pts.size()), lit(col));
}

void Diorama::hexagon(ImVec2 c, float rx, float ry, ImU32 col, float rot) {
    ImVec2 p[6];
    for (int i = 0; i < 6; ++i) {
        const float a = std::numbers::pi_v<float> / 3 * static_cast<float>(i) + rot;
        p[i] = ImVec2(c.x + std::cos(a) * rx, c.y + std::sin(a) * ry);
    }
    dl_->AddConvexPolyFilled(p, 6, lit(col));
}

ImU32 Diorama::lit(ImU32 c) const {
    if (light_ >= 0.999f) return c;
    return mix(shade(c, light_), (c & IM_COL32_A_MASK) | (hex(0x283A6B) & ~IM_COL32_A_MASK), night_ * 0.12f);
}

ImVec2 Diorama::rotated(float px, float py) const {
    const float W = static_cast<float>(w_), H = static_cast<float>(h_);
    switch (rot_) {
        case 1: return {H - py, px};
        case 2: return {W - px, H - py};
        case 3: return {py, W - px};
        default: return {px, py};
    }
}

void Diorama::world_of(int u, int v, int& x, int& y) const {
    switch (rot_) {
        case 1: x = v; y = h_ - 1 - u; break;
        case 2: x = w_ - 1 - u; y = h_ - 1 - v; break;
        case 3: x = w_ - 1 - v; y = u; break;
        default: x = u; y = v; break;
    }
}

ImVec2 Diorama::proj(float u, float v, float z) const {
    return {origin_.x + pan_.x + (u - v) * kTW * 0.5f * zoom_, origin_.y + pan_.y + ((u + v) * kTH * 0.5f - z * kEH) * zoom_};
}

ImVec2 Diorama::unproject(ImVec2 s, float z) const {
    const float d = (s.x - origin_.x - pan_.x) / (kTW * 0.5f * zoom_);
    const float sum = ((s.y - origin_.y - pan_.y) / zoom_ + z * kEH) / (kTH * 0.5f);
    return {(sum + d) * 0.5f, (sum - d) * 0.5f};
}

void Diorama::fit_now(ImVec2 size) {
    const int rw = rot_ % 2 ? h_ : w_, rh = rot_ % 2 ? w_ : h_;
    const float left = -static_cast<float>(rh) * kTW * 0.5f, right = static_cast<float>(rw) * kTW * 0.5f;
    const float top = -4.5f * kEH, bottom = static_cast<float>(rw + rh) * kTH * 0.5f - kBase * kEH;
    zoom_ = std::clamp(std::min(size.x / (right - left), size.y / (bottom - top)) * 0.94f, 0.15f, 8.0f);
    pan_ = ImVec2((size.x - (right - left) * zoom_) * 0.5f - left * zoom_, (size.y - (bottom - top) * zoom_) * 0.5f - top * zoom_);
    fit_ = false;
}

void Diorama::rotate(int quarter_turns) {
    if (w_ == 0) {
        rot_ = ((rot_ + quarter_turns) % 4 + 4) % 4;
        return;
    }
    // Keep the world point at the centre of the view where it is.
    const ImVec2 centre(origin_.x + size_.x * 0.5f, origin_.y + size_.y * 0.5f);
    const ImVec2 r = unproject(centre, 1.0f);
    float wx = 0, wy = 0;
    const float W = static_cast<float>(w_), H = static_cast<float>(h_);
    switch (rot_) {
        case 1: wx = r.y; wy = H - r.x; break;
        case 2: wx = W - r.x; wy = H - r.y; break;
        case 3: wx = W - r.y; wy = r.x; break;
        default: wx = r.x; wy = r.y; break;
    }
    rot_ = ((rot_ + quarter_turns) % 4 + 4) % 4;
    const ImVec2 nr = rotated(wx, wy);
    const ImVec2 now = proj(nr.x, nr.y, 1.0f);
    pan_.x += centre.x - now.x;
    pan_.y += centre.y - now.y;
}

void Diorama::zoom_by(float factor) {
    const ImVec2 c(size_.x * 0.5f, size_.y * 0.5f);
    const float nz = std::clamp(zoom_ * factor, 0.15f, 8.0f);
    pan_ = ImVec2(c.x - (c.x - pan_.x) * nz / zoom_, c.y - (c.y - pan_.y) * nz / zoom_);
    zoom_ = nz;
}

bool Diorama::hovered_tile(int& x, int& y) const {
    if (!hovered_ || w_ == 0) return false;
    const ImVec2 r = unproject(mouse_, 1.0f);
    const int u = static_cast<int>(std::floor(r.x)), v = static_cast<int>(std::floor(r.y));
    const int rw = rot_ % 2 ? h_ : w_, rh = rot_ % 2 ? w_ : h_;
    if (u < 0 || v < 0 || u >= rw || v >= rh) return false;
    world_of(u, v, x, y);
    return true;
}

void Diorama::update_motion(const view::Frame& f, double now, double move_seconds) {
    if (motion_.size() != f.agents.size()) {
        motion_.assign(f.agents.size(), {});
        for (std::size_t i = 0; i < f.agents.size(); ++i) {
            const ImVec2 p(f.agents[i].x + 0.5f, f.agents[i].y + 0.5f);
            motion_[i] = {p, p};
        }
        motion_tick_ = f.tick;
    }
    const float t = motion_seconds_ > 0 ? static_cast<float>(std::clamp((now - motion_start_) / motion_seconds_, 0.0, 1.0)) : 1.0f;
    if (f.tick != motion_tick_) {
        for (std::size_t i = 0; i < f.agents.size(); ++i) {
            const ImVec2 cur = lerp(motion_[i].from, motion_[i].to, t);
            const ImVec2 to(f.agents[i].x + 0.5f, f.agents[i].y + 0.5f);
            const bool jump = std::abs(to.x - cur.x) + std::abs(to.y - cur.y) > 6 || f.tick < motion_tick_;
            motion_[i] = {jump ? to : cur, to};
        }
        motion_tick_ = f.tick;
        motion_start_ = now;
        motion_seconds_ = std::clamp(move_seconds, 0.0, 0.6);
    }
    const float k = motion_seconds_ > 0 ? static_cast<float>(std::clamp((now - motion_start_) / motion_seconds_, 0.0, 1.0)) : 1.0f;
    const float eased = k * k * (3 - 2 * k);
    shown_.resize(f.agents.size());
    for (std::size_t i = 0; i < f.agents.size(); ++i) shown_[i] = lerp(motion_[i].from, motion_[i].to, eased);
}

void Diorama::tree(ImVec2 rp, float z, float s) {
    const ImVec2 b = proj(rp.x, rp.y, z);
    const float k = s * zoom_;
    hexagon(ImVec2(b.x, b.y + 1 * k), 7 * k, 3.2f * k, IM_COL32(20, 40, 20, 56));
    poly({ImVec2(b.x - 1.6f * k, b.y), ImVec2(b.x + 1.6f * k, b.y), ImVec2(b.x + 1.6f * k, b.y - 7 * k), ImVec2(b.x - 1.6f * k, b.y - 7 * k)}, hex(0x7A5133));
    const float tiers[2][3] = {{0, 11, 24}, {10, 8.5f, 20}};
    for (const auto& t : tiers) {
        const float y0 = b.y - 5 * k - t[0] * k, r = t[1] * k, top = y0 - t[2] * k;
        poly({ImVec2(b.x - r, y0), ImVec2(b.x, y0 + 3 * k), ImVec2(b.x, top)}, hex(0x3FAE4A));
        poly({ImVec2(b.x, y0 + 3 * k), ImVec2(b.x + r, y0), ImVec2(b.x, top)}, hex(0x23874A));
    }
}

void Diorama::bush(ImVec2 rp, float z) {
    const ImVec2 b = proj(rp.x, rp.y, z);
    const float k = zoom_;
    hexagon(ImVec2(b.x, b.y - 4 * k), 8 * k, 5.5f * k, hex(0x4EA83A));
    hexagon(ImVec2(b.x - 1.5f * k, b.y - 6 * k), 5 * k, 3.2f * k, hex(0x6CC243));
    const float berries[3][2] = {{-3, -5}, {2, -3}, {4, -7}};
    for (const auto& o : berries) hexagon(ImVec2(b.x + o[0] * k, b.y + o[1] * k), 1.3f * k, 1.3f * k, hex(0xEE3E68));
}

void Diorama::building(const view::Building& b, int u, int v, float z) {
    const float fu = static_cast<float>(u), fv = static_cast<float>(v);
    auto box = [&](float ins, float hgt, ImU32 wall_l, ImU32 wall_r, ImU32 roof_l, ImU32 roof_r, float roof_h) {
        const float a = fu + ins, c = fu + 1 - ins, d = fv + ins, e = fv + 1 - ins, zt = z + hgt, o = 0.06f;
        poly({proj(a, e, z), proj(c, e, z), proj(c, e, zt), proj(a, e, zt)}, wall_l);
        poly({proj(c, d, z), proj(c, e, z), proj(c, e, zt), proj(c, d, zt)}, wall_r);
        const float ym = (d + e) * 0.5f, zr = zt + roof_h;
        poly({proj(a - o, d - o, zt), proj(c + o, d - o, zt), proj(c + o, ym, zr), proj(a - o, ym, zr)}, roof_r);
        poly({proj(a - o, ym, zr), proj(c + o, ym, zr), proj(c + o, e + o, zt), proj(a - o, e + o, zt)}, roof_l);
        poly({proj(c + o, ym, zr), proj(c + o, e + o, zt), proj(c + o, d - o, zt)}, shade(wall_r, 0.92f));
    };
    if (b.kind == "house") {
        box(0.16f, 1.5f, hex(0xF1E3C2), hex(0xD6C29A), hex(0xC9714A), hex(0xA85A3A), 1.3f);
    } else if (b.kind == "house_small") {
        box(0.26f, 1.0f, hex(0xF0E2C4), hex(0xD4C2A0), hex(0xC9714A), hex(0xA85A3A), 1.1f);
    } else if (b.kind == "townhouse") {
        box(0.14f, 2.6f, hex(0xDCE3E8), hex(0xBCC5CC), hex(0x5F6B7A), hex(0x4C5663), 0.7f);
    } else if (b.kind == "apartment") {
        box(0.08f, 5.2f, hex(0xB5603F), hex(0x964D33), hex(0xD8D2C8), hex(0xBDB6AA), 0.15f);
    } else if (b.kind == "storehouse") {
        box(0.06f, 2.0f, hex(0xC99A63), hex(0xA97C4A), hex(0x7E6A5A), hex(0x655447), 1.2f);
    } else if (b.kind == "well") {
        const ImVec2 c = proj(fu + 0.5f, fv + 0.5f, z);
        for (int i = 0; i < 3; ++i)
            hexagon(ImVec2(c.x, c.y - static_cast<float>(i) * 3 * zoom_), 11 * zoom_, 6 * zoom_, i == 2 ? hex(0xC8C3BA) : shade(hex(0xA8A29A), 0.9f + 0.05f * static_cast<float>(i)));
        hexagon(ImVec2(c.x, c.y - 7 * zoom_), 7 * zoom_, 3.8f * zoom_, hex(0x34B4F2));
    } else if (b.kind == "market") {
        box(0.1f, 1.4f, hex(0xEFE3C8), hex(0xD4C6A8), hex(0xD9534F), hex(0xB8433F), 0.5f);
    } else if (b.kind == "town_hall") {
        box(0.06f, 2.0f, hex(0xF2EEE6), hex(0xD6D0C4), hex(0x5F6B7A), hex(0x4C5663), 0.8f);
    } else if (b.kind == "church") {
        box(0.2f, 2.6f, hex(0xF7F4EE), hex(0xDAD5CB), hex(0x9C4A2E), hex(0x7E3B25), 1.6f);
    } else if (b.kind == "clinic") {
        box(0.1f, 1.6f, hex(0xFAFAF7), hex(0xDCDCD6), hex(0xD93A3A), hex(0xB82F2F), 0.4f);
    } else if (b.kind == "school") {
        box(0.08f, 1.5f, hex(0xEBC86A), hex(0xCCAA52), hex(0xC9633D), hex(0xA85A3A), 1.0f);
    } else if (b.kind == "sawmill") {
        box(0.08f, 1.3f, hex(0xA8794A), hex(0x8A603A), hex(0x7B5A3C), hex(0x634830), 0.9f);
    } else if (b.kind == "quarry") {
        box(0.1f, 1.2f, hex(0xCFC7B8), hex(0xB0A99C), hex(0x6F6A62), hex(0x5A564F), 0.3f);
    } else if (b.kind == "brickworks") {
        box(0.1f, 1.6f, hex(0xB8623F), hex(0x984F32), hex(0x8E4A31), hex(0x733B27), 0.5f);
    } else if (b.kind == "bakery") {
        box(0.12f, 1.3f, hex(0xF0CF9C), hex(0xCFB07C), hex(0xB0482F), hex(0x8E3A26), 0.7f);
    } else if (b.kind == "restaurant") {
        box(0.1f, 1.4f, hex(0x3F6F6C), hex(0x2F5553), hex(0x3E8E5A), hex(0x2F7046), 0.3f);
    } else if (b.kind == "shop") {
        box(0.14f, 1.5f, hex(0xC6D3EA), hex(0xA3B1CB), hex(0x2F4F8F), hex(0x243E73), 0.2f);
    } else {
        const float zp = z + 0.12f;
        poly({proj(fu - 0.3f, fv - 0.3f, zp), proj(fu + 1.3f, fv - 0.3f, zp), proj(fu + 1.3f, fv + 1.3f, zp), proj(fu - 0.3f, fv + 1.3f, zp)}, hex(0xDCD5C5));
        poly({proj(fu + 0.2f, fv + 0.2f, zp), proj(fu + 0.8f, fv + 0.2f, zp), proj(fu + 0.8f, fv + 0.8f, zp), proj(fu + 0.2f, fv + 0.8f, zp)}, hex(0xC9C0AC));
    }
}

void Diorama::person(const view::Agent& a, const std::string& name, ImVec2 rp, float z, const DioramaStyle& style) {
    const ImVec2 b = proj(rp.x, rp.y, z);
    const float k = std::max(zoom_, 0.6f);
    ImU32 col = hex(0x8A8F8C);
    if (a.alive) {
        switch (style.agents) {
            case AgentColor::Activity: col = activity_color(a.action); break;
            case AgentColor::Needs:
                col = mix(hex(0x5FBF7A), hex(0xE8743B), std::max({a.hunger, a.thirst, a.fatigue, a.loneliness, a.safety}) / 70.0f);
                break;
            case AgentColor::Mood: col = mix(hex(0xE8743B), hex(0x4FA3E0), (a.happiness - 0.5f) * 2.0f); break;
            case AgentColor::Layer: {
                const std::uint32_t c = a.id < style.layer.size() ? style.layer[a.id] : 0xB7BDB9;
                col = (c & kFaded) ? IM_COL32(150, 158, 154, 110) : hex(c & 0xFFFFFF);
                break;
            }
        }
    }
    const bool selected = static_cast<std::int32_t>(a.id) == style.selected;
    if (!selected && std::ranges::find(style.marked, static_cast<std::int32_t>(a.id)) != style.marked.end())
        dl_->AddEllipse(ImVec2(b.x, b.y + 0.5f * k), ImVec2(8.0f * k, 4.0f * k), IM_COL32(31, 111, 235, 220), 0, 0, 1.5f);
    hexagon(ImVec2(b.x, b.y + 0.5f * k), 5.5f * k, 2.6f * k, IM_COL32(10, 30, 20, 70));
    if (selected) {
        ImVec2 ring[6];
        for (int i = 0; i < 6; ++i) {
            const float t = std::numbers::pi_v<float> / 3 * static_cast<float>(i);
            ring[i] = ImVec2(b.x + std::cos(t) * 10 * k, b.y + 0.5f * k + std::sin(t) * 5.2f * k);
        }
        dl_->AddPolyline(ring, 6, hex(0x1F6FEB), 2.2f, ImDrawFlags_Closed);
    }
    poly({ImVec2(b.x - 4 * k, b.y), ImVec2(b.x, b.y + 1.6f * k), ImVec2(b.x, b.y - 11 * k), ImVec2(b.x - 3.2f * k, b.y - 10 * k)}, col);
    poly({ImVec2(b.x, b.y + 1.6f * k), ImVec2(b.x + 4 * k, b.y), ImVec2(b.x + 3.2f * k, b.y - 10 * k), ImVec2(b.x, b.y - 11 * k)}, shade(col, 0.78f));
    hexagon(ImVec2(b.x, b.y - 14 * k), 3.6f * k, 3.6f * k, hex(0xF2D3B1), std::numbers::pi_v<float> / 6);
    poly({ImVec2(b.x - 3.6f * k, b.y - 14.5f * k), ImVec2(b.x, b.y - 18.2f * k), ImVec2(b.x + 3.6f * k, b.y - 14.5f * k), ImVec2(b.x, b.y - 13.6f * k)},
         shade(hex(0x5A3B28), 1.0f + hash(static_cast<int>(a.id), 1) * 0.6f));
    if (a.thinking)
        for (int o : {-4, 0, 4}) hexagon(ImVec2(b.x + static_cast<float>(o) * k, b.y - 24 * k), 1.5f * k, 1.5f * k, IM_COL32(255, 255, 255, 255));
    if (selected || style.names) labels_.push_back({ImVec2(b.x, b.y - 30 * k), name, selected});
    hits_.push_back({static_cast<std::int32_t>(a.id), ImVec2(b.x, b.y - 8 * k), 9 * k});
}

void Diorama::tile(const view::Frame& f, int u, int v, const DioramaStyle& style) {
    const int rw = rot_ % 2 ? h_ : w_, rh = rot_ % 2 ? w_ : h_;
    int x = 0, y = 0;
    world_of(u, v, x, y);
    const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x);
    const std::uint8_t t = std::min<std::uint8_t>(f.terrain[i], 5);
    const float z = kElev[t], j = (hash(x, y) - 0.5f) * 0.05f;
    const float fu = static_cast<float>(u), fv = static_cast<float>(v);

    ImU32 top = kTop[t];
    if (t == 1) top = mix(top, hex(0x7FD8FF), hash(x, y, 3) * 0.3f);
    if (style.resources) top = f.capacity[i] > 0 ? shade(top, 0.3f + 0.7f * static_cast<float>(f.amount[i]) / static_cast<float>(f.capacity[i])) : shade(top, 0.4f);

    const ImDrawListFlags flags = dl_->Flags;
    dl_->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    dl_->AddTriangleFilled(proj(fu, fv, z), proj(fu + 1, fv, z), proj(fu + 1, fv + 1, z), lit(shade(top, 1.03f + j)));
    dl_->AddTriangleFilled(proj(fu, fv, z), proj(fu + 1, fv + 1, z), proj(fu, fv + 1, z), lit(shade(top, 0.985f + j)));
    if (t == 3)
        for (int r = 0; r < 3; ++r) {
            const float vv = fv + 0.2f + 0.3f * static_cast<float>(r);
            dl_->AddQuadFilled(proj(fu + 0.05f, vv, z), proj(fu + 0.95f, vv, z), proj(fu + 0.95f, vv + 0.08f, z), proj(fu + 0.05f, vv + 0.08f, z), lit(hex(0xDDA736)));
        }

    auto neighbour_z = [&](int nu, int nv) {
        if (nu >= rw || nv >= rh) return kBase;
        int nx = 0, ny = 0;
        world_of(nu, nv, nx, ny);
        return kElev[std::min<std::uint8_t>(f.terrain[static_cast<std::size_t>(ny) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(nx)], 5)];
    };
    auto side = [&](ImVec2 a0, ImVec2 a1, float zn, ImU32 col, ImU32 soil, bool edge) {
        auto at = [&](ImVec2 p, float zz) { return proj(p.x, p.y, zz); };
        if (!edge) {
            dl_->AddQuadFilled(at(a0, z), at(a1, z), at(a1, zn), at(a0, zn), lit(col));
            return;
        }
        const float zt = std::max(zn, z - 0.45f), zm = (zt + zn) * 0.5f;
        dl_->AddQuadFilled(at(a0, z), at(a1, z), at(a1, zt), at(a0, zt), lit(col));
        dl_->AddQuadFilled(at(a0, zt), at(a1, zt), at(a1, zn), at(a0, zn), lit(soil));
        dl_->AddQuadFilled(at(a0, zm + 0.05f), at(a1, zm + 0.05f), at(a1, zm - 0.05f), at(a0, zm - 0.05f), lit(shade(soil, 0.82f)));
    };
    const float zr = neighbour_z(u + 1, v), zl = neighbour_z(u, v + 1);
    if (z > zr) side(ImVec2(fu + 1, fv), ImVec2(fu + 1, fv + 1), zr, shade(kSide[t], 0.74f), hex(0x7A5236), u + 1 >= rw);
    if (z > zl) side(ImVec2(fu, fv + 1), ImVec2(fu + 1, fv + 1), zl, shade(kSide[t], 0.9f), hex(0x946543), v + 1 >= rh);
    dl_->Flags = flags;

    const std::int32_t bi = building_at_[i];
    if (bi >= 0) building(f.buildings[static_cast<std::size_t>(bi)], u, v, z);
    else if (t == 2 && hash(x, y, 7) > 0.22f) tree(rotated(static_cast<float>(x) + 0.3f + hash(x, y, 1) * 0.4f, static_cast<float>(y) + 0.3f + hash(x, y, 2) * 0.4f), z, 0.75f + hash(x, y, 5) * 0.5f);
    else if (t == 5 && hash(x, y, 9) > 0.35f) bush(rotated(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f), z);
    else if (t == 4 && hash(x, y, 4) > 0.75f) {
        const ImVec2 q = proj(fu + 0.5f, fv + 0.5f, z);
        hexagon(ImVec2(q.x, q.y - 3 * zoom_), 6 * zoom_, 3.5f * zoom_, hex(0xD0CBC3), 0.3f);
    }

    const int count = bucket_start_[i + 1] - bucket_start_[i];
    for (int n = 0; n < count; ++n) {
        const int ai = bucket_items_[static_cast<std::size_t>(bucket_start_[i] + n)];
        const auto& a = f.agents[static_cast<std::size_t>(ai)];
        ImVec2 wp = shown_[static_cast<std::size_t>(ai)];
        ImVec2 rp = rotated(wp.x, wp.y);
        const bool inside = std::abs(wp.x - (static_cast<float>(x) + 0.5f)) < 0.05f && std::abs(wp.y - (static_cast<float>(y) + 0.5f)) < 0.05f;
        if (inside && bi >= 0 && f.buildings[static_cast<std::size_t>(bi)].kind != "plaza") {
            // Standing in front of the building, not on its roof.
            rp = ImVec2(fu + 0.12f + static_cast<float>(n % 4) * 0.25f, fv + 0.97f);
        } else if (inside && count > 1) {
            const float ang = static_cast<float>(n) * 2.4f, r = std::min(0.42f, 0.14f + 0.04f * static_cast<float>(n));
            rp = rotated(wp.x + std::cos(ang) * r, wp.y + std::sin(ang) * r);
        }
        person(a, f.name(a.id), rp, z, style);
    }
}

void Diorama::draw(const view::Frame& f, const DioramaStyle& style, ImVec2 size, double move_seconds) {
    dl_ = ImGui::GetWindowDrawList();
    origin_ = ImGui::GetCursorScreenPos();
    if (f.width != w_ || f.height != h_) fit_ = true;
    w_ = f.width;
    h_ = f.height;
    size_ = size;
    clicked_ = false;
    hovered_agent_ = -1;
    if (size.x < 8 || size.y < 8 || w_ <= 0 || h_ <= 0) return;

    ImGui::InvisibleButton("##diorama", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    hovered_ = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();
    mouse_ = io.MousePos;
    if (ImGui::IsItemActivated()) dragged_ = false;
    if (ImGui::IsItemActive()) {
        const bool any_drag = ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 2.0f) ||
                              ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 2.0f);
        if (any_drag) {
            dragged_ = true;
            if (!(style.region_tool && ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
                pan_.x += io.MouseDelta.x;
                pan_.y += io.MouseDelta.y;
            }
        }
    }
    if (ImGui::IsItemDeactivated() && !dragged_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) clicked_ = true;
    if (fit_) fit_now(size);
    if (hovered_ && io.MouseWheel != 0) {
        const ImVec2 m(io.MousePos.x - origin_.x, io.MousePos.y - origin_.y);
        const float nz = std::clamp(zoom_ * std::pow(1.15f, io.MouseWheel), 0.15f, 8.0f);
        pan_ = ImVec2(m.x - (m.x - pan_.x) * nz / zoom_, m.y - (m.y - pan_.y) * nz / zoom_);
        zoom_ = nz;
    }

    const float hour = static_cast<float>(f.minute_of_day) / 60.0f;
    const float day = std::clamp(std::sin(std::numbers::pi_v<float> * (hour - 5.5f) / 13.5f), 0.0f, 1.0f);
    light_ = 0.82f + 0.18f * std::sqrt(day);
    night_ = 1.0f - day;

    const auto tiles = static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_);
    building_at_.assign(tiles, -1);
    for (std::size_t b = 0; b < f.buildings.size(); ++b) {
        const auto& bd = f.buildings[b];
        if (bd.x >= 0 && bd.y >= 0 && bd.x < w_ && bd.y < h_)
            building_at_[static_cast<std::size_t>(bd.y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(bd.x)] = static_cast<std::int32_t>(b);
    }
    update_motion(f, ImGui::GetTime(), move_seconds);
    bucket_start_.assign(tiles + 1, 0);
    std::vector<std::size_t> tile_of(f.agents.size(), tiles);
    for (std::size_t a = 0; a < f.agents.size(); ++a) {
        if (!f.agents[a].alive) continue;
        const int tx = std::clamp(static_cast<int>(std::floor(shown_[a].x)), 0, w_ - 1);
        const int ty = std::clamp(static_cast<int>(std::floor(shown_[a].y)), 0, h_ - 1);
        tile_of[a] = static_cast<std::size_t>(ty) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(tx);
        ++bucket_start_[tile_of[a] + 1];
    }
    for (std::size_t i = 0; i < tiles; ++i) bucket_start_[i + 1] += bucket_start_[i];
    bucket_items_.assign(static_cast<std::size_t>(bucket_start_[tiles]), 0);
    std::vector<int> fill(bucket_start_.begin(), bucket_start_.end() - 1);
    for (std::size_t a = 0; a < f.agents.size(); ++a)
        if (tile_of[a] < tiles) bucket_items_[static_cast<std::size_t>(fill[tile_of[a]]++)] = static_cast<int>(a);

    labels_.clear();
    hits_.clear();
    dl_->PushClipRect(origin_, ImVec2(origin_.x + size.x, origin_.y + size.y), true);

    const int rw = rot_ % 2 ? h_ : w_, rh = rot_ % 2 ? w_ : h_;
    const float hx = kTW * 0.5f * zoom_, hy = kTH * 0.5f * zoom_;
    const int dmin = static_cast<int>(std::floor(-pan_.x / hx)) - 2, dmax = static_cast<int>(std::ceil((size.x - pan_.x) / hx)) + 2;
    const int smin = std::max(0, static_cast<int>(std::floor((-pan_.y - 5 * kEH * zoom_) / hy)) - 2);
    const int smax = std::min(rw + rh - 2, static_cast<int>(std::ceil((size.y - pan_.y - kBase * kEH * zoom_) / hy)) + 2);
    for (int s = smin; s <= smax; ++s) {
        const int ulo = std::max({0, s - (rh - 1), static_cast<int>(std::ceil((s + dmin) * 0.5))});
        const int uhi = std::min({rw - 1, s, static_cast<int>(std::floor((s + dmax) * 0.5))});
        for (int u = ulo; u <= uhi; ++u) tile(f, u, s - u, style);
    }

    if (hovered_) {
        float best = 1e9f;
        for (const auto& h : hits_) {
            const float dx = mouse_.x - h.at.x, dy = mouse_.y - h.at.y, d2 = dx * dx + dy * dy;
            if (d2 < h.r * h.r * 1.6f && d2 < best) {
                best = d2;
                hovered_agent_ = h.id;
            }
        }
    }
    for (const auto& l : labels_) {
        const ImVec2 ts = ImGui::CalcTextSize(l.text.c_str());
        const ImVec2 p0(l.at.x - ts.x * 0.5f - 9, l.at.y - ts.y - 8), p1(l.at.x + ts.x * 0.5f + 9, l.at.y);
        dl_->AddRectFilled(p0, p1, l.selected ? hex(0x1F6FEB) : IM_COL32(20, 32, 26, 220), (p1.y - p0.y) * 0.5f);
        dl_->AddText(ImVec2(l.at.x - ts.x * 0.5f, p0.y + 4), IM_COL32(255, 255, 255, 255), l.text.c_str());
    }
    dl_->PopClipRect();
}

bool Diorama::project(float tile_x, float tile_y, ImVec2& out) const {
    if (w_ <= 0) return false;
    const ImVec2 r = rotated(tile_x + 0.5f, tile_y + 0.5f);
    out = proj(r.x, r.y, 1.0f);
    return true;
}

void Diorama::look_at(float tile_x, float tile_y) {
    ImVec2 p;
    if (!project(tile_x, tile_y, p)) return;
    pan_.x += origin_.x + size_.x * 0.5f - p.x;
    pan_.y += origin_.y + size_.y * 0.5f - p.y;
}

}  // namespace ase::viewer
