#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "actions/decision.hpp"
#include "core/config.hpp"
#include "core/rng.hpp"
#include "core/types.hpp"
#include "brain/genome.hpp"
#include "motivation/motivation.hpp"
#include "population/personality.hpp"

namespace ase {

// 0 = satisfied, 100 = critical.
struct Needs {
    float hunger = 20, thirst = 20, fatigue = 20, loneliness = 30, safety = 10;
    float max() const;
};

// Computational abstractions used to bias choices; not claims about inner experience.
struct Emotions {
    float happiness = 0.5f, fear = 0.0f, stress = 0.1f, anger = 0.0f, frustration = 0.0f, satisfaction = 0.5f;
};

struct Skills {
    std::array<float, kResourceCount> gather{};
    float building = 0.0f;
    float social = 0.0f;
};

enum class Sex : std::uint8_t { Female, Male };
// Whom a person can fall for; drawn once at birth or arrival, never changed by experience.
enum class Attraction : std::uint8_t { Opposite, Same, Both };

enum class LifeStage : std::uint8_t { Infant, Child, Adult, Elder };
inline constexpr float kChildAge = 4.0f;
inline constexpr float kAdultAge = 16.0f;
inline constexpr float kElderAge = 60.0f;
inline LifeStage stage_of(float age) {
    return age < kChildAge ? LifeStage::Infant : age < kAdultAge ? LifeStage::Child : age < kElderAge ? LifeStage::Adult : LifeStage::Elder;
}
const char* to_string(LifeStage s);

enum class ActionPhase : std::uint8_t { None, Approach, Perform };

struct ActionState {
    ActionType type = ActionType::Idle;
    ActionPhase phase = ActionPhase::None;
    AgentId target = kNoAgent;
    Vec2i dest{};
    Resource resource = Resource::Count;
    std::uint16_t amount = 0;
    std::uint16_t ticks_left = 0;
    std::uint32_t proposal = 0xFFFFFFFFu;
    Tick started = 0;
    Decision decision;
};

struct DecisionTrace {
    Tick tick = 0;
    DecisionSource source = DecisionSource::Utility;
    std::string action;
    std::string reason;
    std::string outcome;
};

enum class Trigger : std::uint8_t { None, Idle, Proposal, Stranger, Failure, NewInfo, Morning, Critical };
const char* to_string(Trigger t);

// Structure of arrays. Hot per-tick fields are contiguous; names and traces are cold.
class Population {
public:
    std::size_t size() const { return alive.size(); }
    std::size_t alive_count() const;
    AgentId add(std::string name, Vec2i pos, float age_years, const Personality& p, Sex sex, Tick born_at);
    LifeStage stage(AgentId a) const { return stage_of(age_years[a]); }
    bool can_decide(AgentId a) const { return alive[a] && stage(a) != LifeStage::Infant; }

    std::vector<std::uint8_t> alive;
    std::vector<Vec2i> pos;
    std::vector<Needs> needs;
    std::vector<float> health;
    std::vector<Emotions> emotions;
    std::vector<Personality> personality;
    std::vector<Inventory> inventory;
    std::vector<Skills> skills;
    std::vector<BuildingId> home;
    std::vector<std::uint8_t> flat;  // which flat of the home; 0 unless the home has several
    std::vector<float> age_years;
    std::vector<ActionState> action;
    std::vector<std::uint8_t> awaiting;   // decision requested, not yet applied
    std::vector<Trigger> pending_trigger;
    std::vector<Tick> last_decision;
    std::vector<std::uint16_t> messages_today;
    std::vector<Tick> died_at;
    std::vector<Tick> left_at;  // kNever unless the person moved away; then alive is 0 and died_at is the day they left
    std::vector<Sex> sex;
    std::vector<Attraction> attraction;
    std::vector<AgentId> partner;
    std::vector<AgentId> mother;
    std::vector<AgentId> father;
    std::vector<Tick> born_at;          // kNever for the founding population, whose age is set directly
    std::vector<Tick> pregnant_since;   // kNever when not pregnant
    std::vector<std::vector<Vec2i>> path;  // remaining steps to the current destination, next step last
    std::vector<Genome> genome;            // predispositions; never written by experience
    std::vector<Motives> motives;

    std::vector<std::string> names;
    std::vector<std::deque<DecisionTrace>> traces;
    std::vector<std::deque<MotiveSample>> motive_history;

    void trace(AgentId a, DecisionTrace t);
};

Personality random_personality(Rng& rng, bool similar);
// Brazilian given name for the sex plus a surname; `family` (a parent's surname) replaces the drawn one.
std::string random_name(Rng& rng, Sex sex, std::string_view family = {});
std::string_view surname_of(std::string_view full_name);
// Shares among Brazilian adults who stated one (IBGE, PNS 2019): 1.24% homosexual, 0.72% bisexual.
Attraction drawn_attraction(std::uint64_t seed, AgentId a);
bool attracted(const Population& pop, AgentId a, AgentId to);

}  // namespace ase
