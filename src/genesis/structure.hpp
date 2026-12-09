#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/types.hpp"
#include "genesis/nature.hpp"

namespace ase::genesis {

// A placed piece stands (occupies the height band z..z+1 of its cell) or lies flat (a surface at height z). Roles
// such as post, wall, beam, roof or floor are never stored: they are read from where things are.
enum class Orientation : std::uint8_t { Upright, Flat };
std::string_view orientation_name(Orientation o);

inline constexpr int kMaxLevel = 3;
inline constexpr int kMaxLayers = 3;          // flats stacked in one slot
inline constexpr float kCapacityKg = 70.0f;   // load a piece with LoadCapacity 1 carries
inline constexpr float kBindKg = 12.0f;      // extra hold a fibre binding gives against wind and sliding
inline constexpr float kCanopyPass = 0.5f;   // share of rain a tree canopy lets through
// Rain kept off at which a spot counts as sheltered; a canopy alone reaches it on purpose.
inline constexpr float kShelteredRain = 0.5f;

struct Element {
    std::uint32_t id = 0;
    std::uint32_t piece = kNoPiece;
    Vec2i cell{};
    std::uint8_t z = 0;
    Orientation orientation = Orientation::Upright;
    std::uint8_t layer = 0;       // flats only: 0 lowest
    std::uint32_t bound_to = 0xFFFFFFFFu;  // element tied to this one with fibre
    std::uint32_t binding = kNoPiece;      // the fibre piece doing it
    AgentId builder = kNoAgent;
    Tick placed = 0;
};

// What a placement looks like to anyone who can see it; also the input of the individual's learned model.
struct PlacementView {
    Orientation orientation = Orientation::Upright;
    int z = 0;
    bool rests_on_upright = false;   // an upright directly below in the same cell
    bool rests_on_flat = false;      // a flat in the same slot below this layer, or under an upright
    int neighbours_level = 0;        // orthogonal cells holding something at this height
    bool bridges = false;            // neighbours on opposite sides at this height
    bool bound = false;
    float load_kg = 0.0f;            // what will rest on the supports below (own mass included)
};

enum class FailReason : std::uint8_t { None, NoSupport, Overload, Wind, Decay };
std::string_view fail_name(FailReason r);

// Horizontal push of the current wind on a piece, in kg-force: broad light sheets catch more than dense blocks.
float wind_push(const Environment& env, const Piece& p, Orientation o, int z);

struct Collapse {
    std::uint32_t element = 0;
    std::uint32_t piece = kNoPiece;
    FailReason reason = FailReason::None;
    float load_kg = 0.0f;       // load that broke an overloaded support
    float capacity_kg = 0.0f;
    AgentId builder = kNoAgent;
    Vec2i cell{};
};

// Shelter is computed from the elements, never from a label.
struct CellShelter {
    float rain = 0.0f;        // share of rain that does not reach someone lying here
    float wind = 0.0f;        // share of the current wind kept off
    float insulation = 0.0f;  // 0 open air .. 1 fully enclosed by good insulators
    int sides = 0;            // orthogonal sides closed at body height
    int covers = 0;           // flats overhead at z >= 1
    Matter cover_matter = Matter::Count;  // the outermost cover, Count if none or mixed
    bool canopy = false;                  // standing under trees
};

class Structures {
public:
    // Would the engine accept this placement at all (slot free, inside, not on water)? Stability is decided later.
    bool slot_free(const Nature& n, Vec2i cell, int z, Orientation o) const;
    PlacementView view(const Nature& n, Vec2i cell, int z, Orientation o, float own_kg) const;
    std::optional<std::uint32_t> place(Nature& n, std::uint32_t piece, Vec2i cell, int z, Orientation o,
                                       AgentId builder, Tick now);
    // Ties two touching elements with a fibre piece (consumed into the binding).
    bool bind(Nature& n, std::uint32_t a, std::uint32_t b, std::uint32_t fiber);
    // Removes an element on purpose; its piece drops on the cell. Whatever it held is re-checked.
    std::vector<Collapse> remove(Nature& n, std::uint32_t element, Tick now);

    // Settles everything: unsupported, overloaded, wind-blown and rotten elements fall, cascading, in a fixed order.
    std::vector<Collapse> settle(Nature& n, Tick now);

    CellShelter shelter(const Nature& n, Vec2i cell) const;
    // Rain reaching a loose piece lying in a cell (used by the weather on pieces).
    float cover_of(const Nature& n, Vec2i cell) const { return shelter(n, cell).rain; }

    const std::vector<Element>& elements() const { return elements_; }
    std::vector<Element>& elements() { return elements_; }
    const Element* find(std::uint32_t id) const;
    const Element* at(Vec2i cell, int z, Orientation o, int layer = -1) const;
    std::uint32_t next_id() const { return next_id_; }
    void set_next_id(std::uint32_t v) { next_id_ = v; }
    // Connected covered cells around `cell` with rain cover >= 0.5: how many people the shelter holds lying down.
    int capacity(const Nature& n, Vec2i cell) const;

private:
    float mass_kg(const Nature& n, const Element& e) const;
    float capacity_kg(const Nature& n, const Element& e) const;
    bool supported(const Nature& n, const Element& e) const;
public:
    bool tied(const Element& e) const;
private:
    std::vector<Collapse> drop(Nature& n, std::size_t index, FailReason why, float load, float cap);

    std::vector<Element> elements_;
    std::uint32_t next_id_ = 0;
};

}  // namespace ase::genesis
