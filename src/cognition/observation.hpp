#pragma once

#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "simulation/state.hpp"

namespace ase {

struct SeenAgent {
    AgentId id = kNoAgent;
    std::string name;
    int distance = 0;
    bool known = false;
    float familiarity = 0, trust = 0, affinity = 0;
    std::vector<GroupId> groups;
    bool asleep = false;
    std::string family;     // "partner", "mother", "father", "child", "sibling" or empty
    bool can_pair = false;  // both feel enough affinity and trust to become a couple
    bool looks_hungry = false;   // distress anyone nearby can see
    bool looks_thirsty = false;
};

inline constexpr float kVisibleDistress = 70.0f;

struct SeenPlace {
    std::string label;  // stable short key the model must echo, e.g. "P3"
    Vec2i pos{};
    int distance = 0;
    PlaceKind kind = PlaceKind::Resource;
    Resource resource = Resource::Count;
    std::uint16_t amount = 0;
    int hours_ago = 0;
    AgentId source = kNoAgent;
    Inventory storage{};  // a storehouse's contents
};

struct SeenSite {
    std::string label;  // "S1", "S2"...
    BuildingKind kind = BuildingKind::House;
    Vec2i pos{};
    int distance = 0;
    int need_wood = 0, need_stone = 0;
    int progress = 0;  // percent of the labour done
    bool workable = false;  // this agent can add something now
};

struct SeenGroup {
    GroupId id = kNoGroup;
    std::string name;
    GroupPurpose purpose = GroupPurpose::Count;
    int members = 0;
    bool mine = false;
};

// Everything one agent may know right now. Built under the simulation lock, then read off-thread.
struct AgentObservation {
    AgentId self = kNoAgent;
    Tick tick = 0;
    Trigger trigger = Trigger::Idle;
    std::string name;
    int age = 0;
    LifeStage stage = LifeStage::Adult;
    Sex sex = Sex::Female;
    AgentId partner = kNoAgent;
    std::string partner_name;
    int children = 0;
    bool pregnant = false;
    Vec2i pos{};
    int day = 0, hour = 0;
    bool night = false;
    float temperature = 0;
    std::string weather;  // season and sky, empty when the world has no weather
    Personality personality;
    DriveArray motives{};
    float exploration = 0.08f;
    bool prompt_inner = false;
    bool prompt_social_hints = false;
    Needs needs;
    float health = 100;
    Emotions emotions;
    Inventory inventory{};
    bool homeless = false;
    bool home_known = false;
    std::vector<SeenAgent> agents;
    std::vector<SeenPlace> places;
    std::vector<SeenGroup> groups;
    std::vector<SeenSite> sites;
    std::uint8_t road_here = 0;
    bool can_pave_here = false;
    bool can_plant_here = false;
    int household = 0;  // people living in this agent's home, itself included
    int grown_at_home = 0;  // adults in the home besides this agent and its partner
    int household_cap = 8;
    std::optional<Proposal> pending;
    std::vector<MemoryItem> memories;
    std::vector<std::pair<AgentId, std::string>> names;  // people referenced by memories
    std::array<StrategyStat, kActionCount> strategy{};
    std::string last_outcome;
    std::vector<Resource> gatherable;
    bool water_reachable = false;
    bool storehouse_known = false;
    Inventory storehouse{};  // per resource, what the nearest storehouse holding it has: what Take can get
    int messages_left = 0;
    int open_proposals = 0;
    ModernView modern;  // on only in the modern village
    std::optional<Decision> neural;  // the agent's own network's choice, used when no LLM is asked
};

struct ObservationLimits {
    int max_agents = 6;
    int max_places = 8;
    int memory_items = 5;
    bool include_memory = true;
};

// Valid only while nobody is born, dies, ages or moves house and no building is added or finished: build once per
// batch of observations.
struct ObservationBatch {
    std::vector<int> children;  // living children per agent
    std::vector<std::uint32_t> slot;  // flat_slots(): a home's counter is slot[home] + flat
    std::vector<int> residents;  // living residents per (building, flat)
    std::vector<int> adults;  // living adult residents per (building, flat)
    std::vector<const Building*> sites;  // unfinished buildings, in building order
};

ObservationBatch observation_batch(const WorldState& s);

AgentObservation observe(const WorldState& s, AgentId a, Trigger trigger, const ObservationLimits& lim,
                         const ObservationBatch* batch = nullptr);

// The answer's shape comes from the schema the backend enforces; format_line also asks for it in words (control).
std::string_view system_prompt(bool format_line = false);
std::string render_prompt(const AgentObservation& o);
// Per-observation schema: anyOf per action, with only the targets, places and amounts this agent can use.
nlohmann::ordered_json decision_schema(const AgentObservation& o);
std::expected<Decision, std::string> parse_decision(std::string_view text, const AgentObservation& o);
// Actions whose preconditions hold from the agent's own point of view.
std::vector<ActionType> affordances(const AgentObservation& o);

std::string describe_memory(const MemoryItem& m, const std::function<std::string(AgentId)>& name_of);

}  // namespace ase
