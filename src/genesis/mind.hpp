#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/rng.hpp"
#include "brain/network.hpp"
#include "core/types.hpp"
#include "genesis/matter.hpp"
#include "genesis/structure.hpp"
#include "psyche/psyche.hpp"

namespace ase::genesis {

// How a piece of evidence was obtained. Look and Heft are innate perception; the rest need an act or another person.
enum class Method : std::uint8_t { Look, Heft, Bend, Soak, Burn, Load, Structure, Exposure, Told, Watched, Count };
std::string_view method_name(Method m);

inline constexpr float kPriorVar = 1.0f / 12.0f;  // variance of a uniform guess on 0..1

// What one person believes about one property of one kind of matter. The engine's truth is elsewhere.
struct Belief {
    float mean = 0.5f;
    float var = kPriorVar;
    std::uint16_t n = 0;
    std::uint8_t provenance = 0;  // bit per Provenance that contributed
    Tick first = kNever, last = 0;
};

struct Evidence {
    std::uint32_t id = 0;
    Tick tick = 0;
    std::uint32_t piece = kNoPiece;
    Matter matter = Matter::Count;
    Property property = Property::Count;
    float value = 0.0f;
    float noise = 0.0f;  // variance the receiver gives it
    Method method = Method::Look;
    Provenance provenance = Provenance::Lived;
    AgentId source = kNoAgent;
    bool checked = false;  // a Told reading already compared with what the receiver later lived
};

// Logistic model of "what I place will stay up", trained only on placements the person made, saw fall or was taught.
inline constexpr std::size_t kStructFeatures = 11;
using StructFeatures = std::array<float, kStructFeatures>;
const char* struct_feature_name(std::size_t i);

struct StabilityModel {
    StructFeatures w{};
    std::uint32_t updates = 0;
    float loss_ema = 0.693f;  // log loss of its own predictions before each update
    float predict(const StructFeatures& x) const;
    void learn(const StructFeatures& x, float label, float weight, float lr);
};

// Linear model of how wet and how cold one gets resting in a spot, from what one can see of the spot.
inline constexpr std::size_t kShelterFeatures = 6;
using ShelterFeatures = std::array<float, kShelterFeatures>;
const char* shelter_feature_name(std::size_t i);

struct ShelterModel {
    ShelterFeatures w_wet{}, w_cold{};
    std::uint32_t updates = 0;
    float wet_err_ema = 0.25f, cold_err_ema = 0.25f;
    float wet(const ShelterFeatures& x) const;
    float cold(const ShelterFeatures& x) const;
    void learn(const ShelterFeatures& x, float wet_rate, float cold_level, float lr);
};

struct PlacementMemory {
    std::uint32_t element = 0;
    StructFeatures x{};
    Tick placed = 0;
    std::int8_t label = -1;  // -1 open, 0 fell, 1 stood a day
    AgentId builder = kNoAgent;
};

struct Personality {
    float openness = 0.5f, conscientiousness = 0.5f, extraversion = 0.5f, agreeableness = 0.5f, neuroticism = 0.5f;
};
// Motivational weights: what a person cares about. Drawn at birth; used to value every outcome.
struct Values {
    float safety = 0.5f, comfort = 0.5f, knowledge = 0.5f, belonging = 0.5f;
};
struct Body {
    float hunger = 0.2f, thirst = 0.2f, energy = 0.9f, warmth = 0.8f, wet = 0.0f, health = 1.0f;
};
struct Emotion {
    float valence = 0.0f, arousal = 0.2f, fear = 0.0f, joy = 0.0f, frustration = 0.0f;
};

enum class EpisodeKind : std::uint8_t {
    Discovery, Misconception, Collapse, Soaked, Cold, ToldBy, Taught, HypothesisHeld, ChangedMind, Fire, Mixed,
    Contradicted, Count
};
std::string_view episode_name(EpisodeKind k);

struct Episode {
    std::uint32_t id = 0;
    Tick tick = 0;
    EpisodeKind kind = EpisodeKind::Count;
    Provenance provenance = Provenance::Lived;
    AgentId other = kNoAgent;
    Matter matter = Matter::Count;
    Property property = Property::Count;
    float value = 0.0f;
    float importance = 0.5f;
    float valence = 0.0f;
    std::uint32_t ref = 0;
};

enum class GoalKind : std::uint8_t { StayDry, StayWarm, Count };
std::string_view goal_name(GoalKind g);
struct Goal {
    GoalKind kind = GoalKind::Count;
    Tick set = 0;
    float progress = 0.0f;
};

enum class HypothesisState : std::uint8_t { Open, Supported, Refuted };
// "I think <matter> has <property> about <predicted>": formed before a test, resolved by its result.
struct MatterHypothesis {
    std::uint32_t id = 0;
    Tick formed = 0, resolved = 0;
    Matter matter = Matter::Count;
    Property property = Property::Count;
    float predicted = 0.5f, predicted_sd = 0.3f, observed = 0.0f;
    HypothesisState state = HypothesisState::Open;
    std::uint32_t evidence = 0;
};

struct TrustIn {
    AgentId other = kNoAgent;
    float good = 1.0f, bad = 1.0f;
    std::array<std::uint64_t, 2> told_mask{};  // (matter, property) pairs I already told them
    std::uint16_t taught = 0;
    float trust() const { return good / (good + bad); }
};

struct PersonalitySample {
    std::uint32_t day = 0;
    Personality p{};
    float belief_error = 0.0f;  // mean |belief - truth| over pairs with evidence (developer-side measurement)
    float brain_drift = 0.0f;
};

enum class Arm : std::uint8_t { Learning, Frozen, Recipe };
std::string_view arm_name(Arm a);

// One inhabitant. Genome-like predispositions (temperament, values) are kept apart from what changes with life
// (current personality, beliefs, models, memories); the value network lives in the lab's BrainSystem.
struct Individual {
    AgentId id = 0;
    std::string name;
    Personality temperament{};  // at birth, never changed
    Personality personality{};  // drifts with experience, bounded around the temperament
    Values values{};
    Body body{};
    Emotion emotion{};
    bool alive = true;
    Vec2i pos{};
    Vec2i home{-1, -1};
    std::vector<std::uint32_t> hands;  // at most two pieces
    std::uint16_t busy = 0;            // ticks left of the current act
    std::uint8_t act = 0;              // current act (genesis::Act)
    std::uint32_t next_ids = 1;

    std::array<std::array<Belief, kPropertyCount>, kMatterCount> beliefs{};
    std::vector<Evidence> evidence;
    StabilityModel stability{};
    ShelterModel shelter{};
    std::vector<PlacementMemory> placements;
    std::vector<MatterHypothesis> hypotheses;
    std::vector<Goal> goals;
    std::vector<Episode> life;
    std::vector<TrustIn> trust;
    std::vector<std::uint8_t> map;  // ground seen per cell, Ground::Count when never seen
    std::vector<std::uint8_t> stripped;  // 1 where the cell was last seen with nothing left to separate
    std::vector<PersonalitySample> history;
    std::array<std::uint64_t, 2> discovered{};  // (matter, property) pairs already recorded as a discovery
    std::uint8_t firsts = 0;                    // bit per DiscoveryKind already recorded for this person

    // Value-network transition opened at the last decision.
    BrainInput pending_x{};
    bool pending = false;
    float pending_wellbeing = 0.0f;
    std::uint8_t pending_act = 0;

    // Running info gain and social success since the last decision, for the intrinsic part of the reward.
    float info_gain = 0.0f, social_gain = 0.0f;

    struct Counters {
        std::uint32_t decisions = 0, experiments = 0, placements = 0, collapses_own = 0, binds = 0, told = 0,
                      heard = 0, taught = 0, demonstrated = 0, watched = 0, fires = 0, mixes = 0, eaten = 0,
                      rain_ticks = 0, rain_ticks_sheltered = 0, cold_ticks = 0, failed_acts = 0;
        float wet_sum = 0.0f, warmth_sum = 0.0f;
        std::uint32_t lived_ticks = 0;
    } counters{};
    Rng rng{};

    Belief& belief(Matter m, Property p) { return beliefs[idx(m)][idx(p)]; }
    const Belief& belief(Matter m, Property p) const { return beliefs[idx(m)][idx(p)]; }
    TrustIn& trust_in(AgentId other);
    std::uint32_t new_id() { return next_ids++; }
    void remember(Tick now, EpisodeKind kind, Provenance prov, float importance, float valence, AgentId other = kNoAgent,
                  Matter m = Matter::Count, Property p = Property::Count, float value = 0.0f, std::uint32_t ref = 0);
};

using PairMask = std::array<std::uint64_t, 2>;
inline std::size_t pair_index(Matter m, Property q) { return idx(m) * kPropertyCount + idx(q); }
inline bool has_pair(const PairMask& mask, Matter m, Property q) {
    const std::size_t b = pair_index(m, q);
    return (mask[b / 64] >> (b % 64)) & 1u;
}
inline void set_pair(PairMask& mask, Matter m, Property q) {
    const std::size_t b = pair_index(m, q);
    mask[b / 64] |= std::uint64_t{1} << (b % 64);
}
inline bool told_before(const TrustIn& t, Matter m, Property q) { return has_pair(t.told_mask, m, q); }
inline void mark_told(TrustIn& t, Matter m, Property q) { set_pair(t.told_mask, m, q); }

// Bayesian update of a belief with one reading of known noise variance; returns how much the variance fell.
float update_belief(Belief& b, float value, float noise_var, Provenance prov, Tick now);
float wellbeing(const Individual& p);
float mean_belief_var(const Individual& p);
// Mean distance of known beliefs from the engine truth; `pairs` receives how many were known.
float belief_error(const Individual& p, int* pairs = nullptr);
// Pulls the current personality by `delta` on one trait, bounded to temperament +- 0.3.
void drift(Individual& p, float Personality::*trait, float delta);

}  // namespace ase::genesis
