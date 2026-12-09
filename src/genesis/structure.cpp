#include "genesis/structure.hpp"

#include <algorithm>
#include <cmath>

namespace ase::genesis {

namespace {

constexpr float kBridgeStiffness = 0.35f;
constexpr float kCantileverStiffness = 0.55f;
constexpr float kGaleKg = 30.0f;    // horizontal push of the strongest wind on a fully exposed piece, in kg-force
constexpr float kGroundKg = 10.0f;  // a post stood on the ground resists tipping by its footing

Vec2i step(Vec2i p, std::size_t d) {
    return {static_cast<std::int16_t>(p.x + kDirStep[d].x), static_cast<std::int16_t>(p.y + kDirStep[d].y)};
}

float prop(const Piece& p, Property q) { return wetted(p.props, p.wet)[idx(q)]; }

}  // namespace

float wind_push(const Environment& env, const Piece& p, Orientation o, int z) {
    const float area = o == Orientation::Flat ? 1.0f - 0.6f * p.props[idx(Property::Density)] : 0.5f + 0.25f * static_cast<float>(z);
    return env.wind * env.wind * kGaleKg * area;
}

std::string_view orientation_name(Orientation o) { return o == Orientation::Upright ? "upright" : "flat"; }

std::string_view fail_name(FailReason r) {
    switch (r) {
        case FailReason::None: return "none";
        case FailReason::NoSupport: return "no_support";
        case FailReason::Overload: return "overload";
        case FailReason::Wind: return "wind";
        case FailReason::Decay: return "decay";
    }
    return "?";
}

const Element* Structures::find(std::uint32_t id) const {
    for (const Element& e : elements_)
        if (e.id == id) return &e;
    return nullptr;
}

const Element* Structures::at(Vec2i cell, int z, Orientation o, int layer) const {
    const Element* best = nullptr;
    for (const Element& e : elements_) {
        if (!(e.cell == cell) || e.z != z || e.orientation != o) continue;
        if (layer >= 0 && e.layer != layer) continue;
        if (!best || e.layer < best->layer) best = &e;
    }
    return best;
}

bool Structures::slot_free(const Nature& n, Vec2i cell, int z, Orientation o) const {
    if (!n.inside(cell) || z < 0 || z > kMaxLevel || n.cell(cell).ground == Ground::Water) return false;
    if (o == Orientation::Upright) return at(cell, z, o) == nullptr;
    int layers = 0;
    for (const Element& e : elements_)
        if (e.cell == cell && e.z == z && e.orientation == Orientation::Flat) ++layers;
    return layers < kMaxLayers;
}

PlacementView Structures::view(const Nature& n, Vec2i cell, int z, Orientation o, float own_kg) const {
    PlacementView v;
    v.orientation = o;
    v.z = z;
    v.load_kg = own_kg;
    int layers = 0;
    for (const Element& e : elements_)
        if (e.cell == cell && e.z == z && e.orientation == Orientation::Flat) ++layers;
    if (o == Orientation::Upright) {
        v.rests_on_upright = z > 0 && at(cell, z - 1, Orientation::Upright) != nullptr;
        v.rests_on_flat = at(cell, z, Orientation::Flat) != nullptr;
    } else {
        v.rests_on_upright = z > 0 && at(cell, z - 1, Orientation::Upright) != nullptr;
        v.rests_on_flat = layers > 0;
    }
    std::array<bool, 4> holds{};
    for (std::size_t d = 0; d < 4; ++d) {
        const Vec2i nb = step(cell, d);
        if (!n.inside(nb)) continue;
        holds[d] = (z > 0 && at(nb, z - 1, Orientation::Upright)) || (z > 0 && at(nb, z, Orientation::Flat, 0));
        v.neighbours_level += holds[d] ? 1 : 0;
    }
    v.bridges = (holds[0] && holds[2]) || (holds[1] && holds[3]);
    return v;
}

float Structures::mass_kg(const Nature& n, const Element& e) const {
    const Piece& p = n.piece(e.piece);
    return p.props[idx(Property::Mass)] * kMaxPieceKg * (1.0f + 0.3f * p.wet * p.props[idx(Property::Permeability)]);
}

float Structures::capacity_kg(const Nature& n, const Element& e) const {
    const Piece& p = n.piece(e.piece);
    float cap = prop(p, Property::LoadCapacity) * kCapacityKg * (1.0f - p.wear);
    if (e.orientation == Orientation::Flat && e.z > 0 && !at(e.cell, e.z - 1, Orientation::Upright) && e.layer == 0)
        cap *= 0.5f * (0.5f + prop(p, Property::Stiffness));  // a spanning piece bends
    if (e.bound_to != 0xFFFFFFFFu) cap *= 1.25f;
    return cap;
}

bool Structures::tied(const Element& e) const {
    if (e.bound_to != 0xFFFFFFFFu) return true;
    for (const Element& x : elements_)
        if (x.bound_to == e.id) return true;
    return false;
}

bool Structures::supported(const Nature& n, const Element& e) const {
    if (e.orientation == Orientation::Upright) {
        if (e.z == 0) return true;
        return at(e.cell, e.z - 1, Orientation::Upright) != nullptr || at(e.cell, e.z, Orientation::Flat) != nullptr;
    }
    if (e.layer > 0) return at(e.cell, e.z, Orientation::Flat, e.layer - 1) != nullptr;
    if (e.z == 0) return true;
    const PlacementView v = view(n, e.cell, e.z, Orientation::Flat, 0.0f);
    // On a single post a flat tips over unless it is tied or something next to it holds it at the same height.
    if (at(e.cell, e.z - 1, Orientation::Upright)) return v.neighbours_level > 0 || tied(e);
    const float stiff = prop(n.piece(e.piece), Property::Stiffness);
    if (v.bridges && stiff >= kBridgeStiffness) return true;
    if (e.bound_to != 0xFFFFFFFFu && v.neighbours_level > 0 && stiff >= kCantileverStiffness) {
        const Element* other = find(e.bound_to);
        if (other && chebyshev(other->cell, e.cell) == 1) return true;
    }
    return false;
}

std::optional<std::uint32_t> Structures::place(Nature& n, std::uint32_t piece, Vec2i cell, int z, Orientation o,
                                               AgentId builder, Tick now) {
    if (!slot_free(n, cell, z, o)) return std::nullopt;
    Piece& p = n.piece(piece);
    if (p.gone || p.placed) return std::nullopt;
    Element e;
    e.id = next_id_++;
    e.piece = piece;
    e.cell = cell;
    e.z = static_cast<std::uint8_t>(z);
    e.orientation = o;
    e.builder = builder;
    e.placed = now;
    if (o == Orientation::Flat)
        for (const Element& x : elements_)
            if (x.cell == cell && x.z == z && x.orientation == Orientation::Flat) ++e.layer;
    p.placed = true;
    p.holder = kNoAgent;
    p.pos = cell;
    elements_.push_back(e);
    return e.id;
}

bool Structures::bind(Nature& n, std::uint32_t a, std::uint32_t b, std::uint32_t fiber) {
    Element* ea = nullptr;
    Element* eb = nullptr;
    for (Element& e : elements_) {
        if (e.id == a) ea = &e;
        if (e.id == b) eb = &e;
    }
    if (!ea || !eb || a == b || ea->bound_to != 0xFFFFFFFFu) return false;
    if (chebyshev(ea->cell, eb->cell) > 1 || std::abs(static_cast<int>(ea->z) - static_cast<int>(eb->z)) > 1) return false;
    Piece& f = n.piece(fiber);
    if (f.gone || f.matter != Matter::Fiber) return false;
    f.holder = kNoAgent;
    f.placed = true;
    f.pos = ea->cell;
    ea->bound_to = b;
    ea->binding = fiber;
    return true;
}

std::vector<Collapse> Structures::drop(Nature& n, std::size_t index, FailReason why, float load, float cap) {
    const Element e = elements_[index];
    Collapse c{e.id, e.piece, why, load, cap, e.builder, e.cell};
    Piece& p = n.piece(e.piece);
    p.placed = false;
    Vec2i land = e.cell;
    if (why == FailReason::Wind) {
        const Vec2i downwind = step(e.cell, (static_cast<std::size_t>(n.env().wind_from) + 2) % 4);
        if (n.walkable(downwind)) land = downwind;
    }
    p.pos = land;
    if (e.z > 0 || why == FailReason::Overload) p.wear = std::min(1.0f, p.wear + 0.25f * (1.0f - prop(p, Property::Flexibility)) * (1.0f - prop(p, Property::Strength) * 0.5f));
    if (e.binding != kNoPiece) {
        Piece& f = n.piece(e.binding);
        f.placed = false;
        f.pos = e.cell;
    }
    elements_.erase(elements_.begin() + static_cast<std::ptrdiff_t>(index));
    for (Element& x : elements_)
        if (x.bound_to == e.id) {
            x.bound_to = 0xFFFFFFFFu;
            if (x.binding != kNoPiece) {
                n.piece(x.binding).placed = false;
                n.piece(x.binding).pos = x.cell;
                x.binding = kNoPiece;
            }
        }
    return {c};
}

std::vector<Collapse> Structures::remove(Nature& n, std::uint32_t element, Tick now) {
    std::vector<Collapse> out;
    for (std::size_t i = 0; i < elements_.size(); ++i)
        if (elements_[i].id == element) {
            Collapse c = drop(n, i, FailReason::None, 0.0f, 0.0f).front();
            out.push_back(c);
            break;
        }
    auto more = settle(n, now);
    out.insert(out.end(), more.begin(), more.end());
    return out;
}

std::vector<Collapse> Structures::settle(Nature& n, Tick now) {
    std::vector<Collapse> out;
    const Environment& env = n.env();
    for (int guard = 0; guard < 64 && !elements_.empty(); ++guard) {
        bool changed = false;
        // Decay and support first, lowest elements first so a fall cascades upwards in one pass.
        std::vector<std::size_t> order(elements_.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const Element& x = elements_[a];
            const Element& y = elements_[b];
            if (x.z != y.z) return x.z < y.z;
            if (x.orientation != y.orientation) return x.orientation < y.orientation;
            if (x.layer != y.layer) return x.layer < y.layer;
            return x.id < y.id;
        });
        for (std::size_t k : order) {
            const Element& e = elements_[k];
            if (n.piece(e.piece).wear >= 1.0f) {
                auto c = drop(n, k, FailReason::Decay, 0, 0);
                out.insert(out.end(), c.begin(), c.end());
                changed = true;
                break;
            }
            if (!supported(n, e)) {
                auto c = drop(n, k, FailReason::NoSupport, 0, 0);
                out.insert(out.end(), c.begin(), c.end());
                changed = true;
                break;
            }
        }
        if (changed) continue;

        // Loads flow down from the top; each element passes its own mass plus what rests on it to its supports.
        std::vector<float> received(elements_.size(), 0.0f);
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const Element& x = elements_[a];
            const Element& y = elements_[b];
            if (x.z != y.z) return x.z > y.z;
            if (x.orientation != y.orientation) return x.orientation < y.orientation;  // an upright at z can stand on a flat at z
            if (x.layer != y.layer) return x.layer > y.layer;
            return x.id < y.id;
        });
        auto index_of = [&](const Element* p) -> std::ptrdiff_t { return p ? p - elements_.data() : -1; };
        for (std::size_t k : order) {
            const Element& e = elements_[k];
            const float total = received[k] + mass_kg(n, e);
            std::vector<std::ptrdiff_t> supports;
            if (e.orientation == Orientation::Flat) {
                if (e.layer > 0) supports.push_back(index_of(at(e.cell, e.z, Orientation::Flat, e.layer - 1)));
                else if (e.z > 0) {
                    if (const Element* u = at(e.cell, e.z - 1, Orientation::Upright)) supports.push_back(index_of(u));
                    else
                        for (std::size_t d = 0; d < 4; ++d) {
                            const Vec2i nb = step(e.cell, d);
                            if (const Element* post = at(nb, e.z - 1, Orientation::Upright)) supports.push_back(index_of(post));
                            else if (const Element* f = at(nb, e.z, Orientation::Flat, 0)) supports.push_back(index_of(f));
                        }
                }
            } else if (e.z > 0) {
                if (const Element* u = at(e.cell, e.z - 1, Orientation::Upright)) supports.push_back(index_of(u));
                else if (const Element* f = at(e.cell, e.z, Orientation::Flat)) supports.push_back(index_of(f));
            }
            std::erase(supports, -1);
            if (supports.empty()) continue;
            // A spanning piece rests half on each end; extra neighbours share.
            const float share = total / static_cast<float>(supports.size());
            for (auto s : supports) received[static_cast<std::size_t>(s)] += share;
        }
        for (std::size_t k : order) {
            const Element& e = elements_[k];
            const float cap = capacity_kg(n, e);
            // A layer lying on another layer only passes its load down; bending and crushing happen at spans and posts.
            const bool passes_load = e.orientation == Orientation::Flat && e.layer > 0;
            if (!passes_load && received[k] > cap) {
                auto c = drop(n, k, FailReason::Overload, received[k], cap);
                out.insert(out.end(), c.begin(), c.end());
                changed = true;
                break;
            }
            // Wind pushes on what stands up high or lies exposed; weight on top and bindings hold it.
            const bool exposed = e.orientation == Orientation::Flat ? e.z > 0 : e.z > 0 || received[k] > 0.0f;
            if (!exposed || env.wind <= 0.0f) continue;
            const float push = wind_push(env, n.piece(e.piece), e.orientation, e.z);
            float hold = mass_kg(n, e) * 1.5f + received[k] * 0.8f;
            if (e.orientation == Orientation::Upright && e.z == 0) hold += kGroundKg;
            if (e.bound_to != 0xFFFFFFFFu) hold += kBindKg;
            for (const Element& x : elements_)
                if (x.bound_to == e.id) hold += kBindKg;
            if (push > hold) {
                auto c = drop(n, k, FailReason::Wind, push, hold);
                out.insert(out.end(), c.begin(), c.end());
                changed = true;
                break;
            }
        }
        if (!changed) break;
    }
    return out;
}

CellShelter Structures::shelter(const Nature& n, Vec2i cell) const {
    CellShelter s;
    if (!n.inside(cell)) return s;
    float pass = 1.0f;
    float cover_insul = 0.0f;
    int top_z = -1, top_layer = -1;
    for (const Element& e : elements_) {
        if (!(e.cell == cell) || e.orientation != Orientation::Flat || e.z < 1) continue;
        const Piece& p = n.piece(e.piece);
        const float perm = p.props[idx(Property::Permeability)];
        pass *= perm + p.wear * (1.0f - perm);
        cover_insul = std::max(cover_insul, p.props[idx(Property::Insulation)] * (1.0f - p.wear));
        ++s.covers;
        if (e.z > top_z || (e.z == top_z && e.layer > top_layer)) {
            top_z = e.z;
            top_layer = e.layer;
            s.cover_matter = p.matter;
        }
    }
    // A tree canopy is a cover nobody built: leaves overhead, partly open.
    if (n.cell(cell).ground == Ground::Forest) {
        pass *= kCanopyPass;
        cover_insul = std::max(cover_insul, 0.3f);
        ++s.covers;
        if (top_z < 0) s.cover_matter = Matter::Leaves;
        s.canopy = true;
    }
    s.rain = s.covers > 0 ? 1.0f - pass : 0.0f;
    float wall_insul = 0.0f;
    std::array<bool, 4> closed{};
    for (std::size_t d = 0; d < 4; ++d) {
        const Vec2i nb = step(cell, d);
        if (!n.inside(nb)) continue;
        if (const Element* w = at(nb, 0, Orientation::Upright)) {
            closed[d] = true;
            ++s.sides;
            const Piece& p = n.piece(w->piece);
            wall_insul += p.props[idx(Property::Insulation)] * (1.0f - p.wear);
        }
    }
    const auto upwind = static_cast<std::size_t>(n.env().wind_from);
    float wind = closed[upwind] ? 0.6f : 0.0f;
    for (std::size_t d = 0; d < 4; ++d)
        if (d != upwind && closed[d]) wind += 0.1f;
    if (s.covers > 0) wind += 0.1f;
    if (s.canopy) wind += 0.2f;
    s.wind = std::min(1.0f, wind);
    s.insulation = std::min(1.0f, 0.5f * (s.covers > 0 ? cover_insul * s.rain : 0.0f) + 0.5f * wall_insul / 4.0f);
    return s;
}

int Structures::capacity(const Nature& n, Vec2i cell) const {
    if (shelter(n, cell).rain < kShelteredRain) return 0;
    std::vector<Vec2i> open{cell}, seen{cell};
    int count = 0;
    while (!open.empty()) {
        const Vec2i c = open.back();
        open.pop_back();
        ++count;
        for (std::size_t d = 0; d < 4; ++d) {
            const Vec2i nb = step(c, d);
            if (!n.inside(nb) || std::find(seen.begin(), seen.end(), nb) != seen.end()) continue;
            seen.push_back(nb);
            if (shelter(n, nb).rain >= kShelteredRain) open.push_back(nb);
        }
    }
    return count;
}

}  // namespace ase::genesis
