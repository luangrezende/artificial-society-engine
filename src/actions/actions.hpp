#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "actions/decision.hpp"
#include "simulation/state.hpp"

namespace ase {

inline constexpr int kPerceptionRadius = 10;
inline constexpr int kResourceSightRadius = 4;
inline constexpr int kMoveSpeed = 3;
inline constexpr int kCarryCap = 30;
inline constexpr int kBuildSession = 12;    // ticks of one work session on a site
inline constexpr int kSiteSpacing = 8;      // a new site needs no unfinished site of its kind this close
inline constexpr int kRoadStone = 2;
inline constexpr int kRoadTicks = 6;
inline constexpr int kPlantTicks = 6;
inline constexpr int kProposalTtl = 12;

struct Validation {
    bool ok = true;
    std::string why;
};

// Preconditions only; never mutates. Rejections become feedback for the agent.
Validation validate(const WorldState& s, AgentId a, const Decision& d);
void begin_action(WorldState& s, AgentId a, const Decision& d);

void tick_needs(WorldState& s);
// Advances movement and timed actions; appends agents that need a new decision.
void tick_actions(WorldState& s, std::vector<std::pair<AgentId, Trigger>>& ready);
void perceive(WorldState& s, AgentId a);
void raise_trigger(Population& pop, AgentId a, Trigger t);

std::optional<Vec2i> nearest_source(const WorldState& s, AgentId a, Resource r);
// The finished storehouse nearest to `from`; with `holding`, the nearest one that has some of it.
std::optional<Vec2i> storehouse_pos(const WorldState& s, Vec2i from, Resource holding = Resource::Count);
inline constexpr int kVillageKnowledgeRadius = 20;
inline constexpr int kStrangerNoticeCooldownTicks = 24;
std::optional<Vec2i> nearest_tile(const WorldState& s, Vec2i from, Resource r, int radius);
// Words for a position as the agent would name it ("the well", "your home", "the forest").
std::string place_name(const WorldState& s, AgentId a, Vec2i p);
int inventory_total(const Inventory& inv);

inline constexpr float kPairAffinity = 0.35f;
inline constexpr float kPairTrust = 0.2f;
// Parents, children and siblings never pair.
bool close_family(const Population& pop, AgentId a, AgentId b);
// Both unpaired adults with enough affinity and trust in each other's eyes.
bool pair_allowed(const WorldState& s, AgentId a, AgentId b);
int residents(const WorldState& s, BuildingId home, std::uint8_t flat = 0);
// People one household's home holds: in the modern village the building's residents shared among its flats, else
// life.household_cap.
int home_capacity(const WorldState& s, BuildingId home);
// Index of each building's first counter when residents are counted per (building, flat); the last entry is the total.
std::vector<std::uint32_t> flat_slots(const World& w);
// Who moves with `a`: itself, its partner and its young children, those sharing its home and flat.
std::vector<AgentId> who_moves_with(const WorldState& s, AgentId a);
// Moves who_moves_with(a) into `home`, which `a` then heads; a flat in a block of flats is let, so the block keeps its
// owner.
std::vector<AgentId> move_household(WorldState& s, AgentId a, BuildingId home, std::uint8_t flat = 0);
// Ends a life: belongings go to the home's storage or the storehouse, witnesses remember, the partner is widowed.
void die(WorldState& s, AgentId a, Resource cause, std::string note);
bool visible(const WorldState& s, AgentId a, AgentId b);

// Unfinished site of `kind` within `radius` of `p`, nearest first.
const Building* site_near(const WorldState& s, Vec2i p, BuildingKind kind, int radius);
int still_needed(const Building& b, Resource r);
// Marks the site complete and records the memory, counter and event of a finished building. A finished home other than
// a block of flats gets its household (assign_new_home); someone `hired` for the work has no claim on it. Returns who
// moved in.
AgentId finish_site(WorldState& s, AgentId by, Building& site, Tick now, bool hired = false);
// Labour can go on only as far as the materials already built in allow.
int labour_allowed(const Building& b);
// The builder can add something: a material the site lacks, or work the delivered materials allow.
bool site_workable(const Building& b, const Inventory& carried);
// Free open ground near `p`, preferring spots beside roads and other buildings.
std::optional<Vec2i> free_spot_near(const WorldState& s, Vec2i p, int radius);
bool pavable(const WorldState& s, Vec2i p);
bool plantable(const WorldState& s, Vec2i p);
std::optional<BuildingKind> parse_building_kind(std::string_view s);  // defined with the building table
// Cheapest 8-neighbour path from `from` until within `reach` of `to`; steps in reverse order (next step last).
std::vector<Vec2i> find_path(const World& w, Vec2i from, Vec2i to, int reach);
bool interruptible(ActionType t);
// Ends the running action; used by action handlers outside this file (modern village).
void action_failed(WorldState& s, AgentId a, std::string why);
void action_succeeded(WorldState& s, AgentId a, const RewardVector& r, std::string outcome);

}  // namespace ase
