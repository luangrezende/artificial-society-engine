#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "brain/network.hpp"
#include "genesis/mind.hpp"
#include "genesis/nature.hpp"
#include "genesis/structure.hpp"

namespace ase::genesis {

// Primitive acts. Each has preconditions checked against the world, a duration, an energy cost and observable
// results; plans are sequences of them chosen one at a time.
enum class Act : std::uint8_t {
    Idle, Explore, Look, Separate, Pick, Drop, Place, Bind, Test, Kindle, Mix, Eat, Drink, Rest, Sleep, Tell,
    Demonstrate, Teach, Count
};
inline constexpr std::size_t kActCount = static_cast<std::size_t>(Act::Count);
std::string_view act_name(Act a);

// Experiments a person can run on a piece in hand.
inline constexpr float kInitScale = 0.3f;  // spread of the innate network weights, also the baseline for drift

enum class Probe : std::uint8_t { Bend, Soak, Burn, Load, Count };
std::string_view probe_name(Probe p);

struct Intent {
    Act act = Act::Idle;
    Vec2i cell{};            // where it happens; the person walks there first
    std::uint32_t piece = kNoPiece, piece2 = kNoPiece;
    Matter matter = Matter::Count;
    Property property = Property::Count;
    Probe probe = Probe::Count;
    int z = 0;
    Orientation orientation = Orientation::Upright;
    AgentId other = kNoAgent;
    std::uint32_t element = 0xFFFFFFFFu, element2 = 0xFFFFFFFFu;
    float score = 0.0f;
    bool active = false;
    std::uint16_t walked = 0;  // ticks spent walking towards it
};

enum class DiscoveryKind : std::uint8_t { Property, Misconception, Cover, Bridge, Binding, Fire, Mixture, Count };
std::string_view discovery_name(DiscoveryKind k);

// A discovery is recorded by the engine from verifiable consequences, never from anyone's words.
struct Discovery {
    std::uint32_t id = 0;
    Tick tick = 0;
    AgentId author = kNoAgent;
    DiscoveryKind kind = DiscoveryKind::Count;
    Matter matter = Matter::Count;
    Property property = Property::Count;
    float believed = 0.0f, truth = 0.0f;  // Property / Misconception
    float consequence = 0.0f;             // measured effect (rain kept off, fire hours, permeability change)
    Provenance provenance = Provenance::Lived;
    bool verified = false;                // the belief or the effect matches the engine's truth
    std::vector<std::uint32_t> evidence;  // evidence ids of the author
    std::vector<std::uint32_t> elements;  // structure elements involved
};

struct LabEvent {
    Tick tick = 0;
    AgentId who = kNoAgent;
    Act act = Act::Idle;
    bool ok = true;
    std::string what;
};

struct LabConfig {
    int people = 10;
    Arm arm = Arm::Learning;
    bool social = true;
    NatureConfig nature{};
    int perception = 6;
    int walk = 20;              // cells per tick
    int hidden = 16;
    float influence = 0.5f;     // weight of the value network next to innate drives
    float brain_lr = 0.01f;
    float gamma = 0.9f;
    float model_lr = 0.3f;
    float temperature = 0.15f;  // spread of the choice noise
    std::size_t max_events = 4000;
};
LabConfig lab_config_from_json(const nlohmann::json& j);
// Applies one `key=value` override under root["genesis_lab"]; the "genesis_lab." prefix is optional and the
// value is read as JSON, else as a string. Throws without '='.
void apply_setting(nlohmann::json& root, std::string_view key_value);
nlohmann::json to_json(const LabConfig& c);

// What wears a body down in one tick, by source; health falls by their sum. A dead body keeps the state it died in,
// so this also names what killed it.
struct Harm {
    float cold = 0.0f, hunger = 0.0f, thirst = 0.0f;
    float total() const { return cold + hunger + thirst; }
};
Harm harm_of(const Body& b);

// The First Ten laboratory: a small natural world, its structures and a handful of minds. Deterministic per seed.
class Lab {
public:
    void init(const LabConfig& cfg, std::uint64_t seed);
    void step();
    void run_days(int days);

    Tick tick() const { return tick_; }
    const LabConfig& config() const { return cfg_; }
    Nature& nature() { return nature_; }
    const Nature& nature() const { return nature_; }
    Structures& structures() { return structures_; }
    const Structures& structures() const { return structures_; }
    std::vector<Individual>& people() { return people_; }
    const std::vector<Individual>& people() const { return people_; }
    const std::vector<Discovery>& discoveries() const { return discoveries_; }
    const std::vector<LabEvent>& events() const { return events_; }
    const BrainSystem& brain() const { return brain_; }
    std::uint64_t seed() const { return seed_; }

    // Executes one intent now for person `a` (tests and tools); returns whether the world accepted it.
    bool execute(AgentId a, const Intent& in);
    Intent decide(AgentId a);
    // What a person sees about a cell's shelter, valued with its own beliefs.
    ShelterFeatures perceived_shelter(const Individual& p, Vec2i cell) const;
    StructFeatures placement_features(const Individual& p, const PlacementView& v, Matter m, Vec2i cell) const;

    nlohmann::json save() const;
    void load(const nlohmann::json& j);
    std::uint64_t state_hash() const;
    nlohmann::json summary() const;
    nlohmann::json person_json(const Individual& p) const;

private:
    bool learns() const { return cfg_.arm != Arm::Frozen; }
    void perceive(Individual& p);
    void body(Individual& p);
    void settle_structures();
    void daily();
    void observe(Individual& p, std::uint32_t piece, Property q, float noise, Method m, AgentId source = kNoAgent,
                 Provenance prov = Provenance::Lived, float value_override = -1.0f);
    void after_belief(Individual& p, Matter m, Property q, std::uint32_t evidence_id);
    void check_told(Individual& p, Matter m, Property q, float lived_value);
    void record(Individual& p, DiscoveryKind k, Matter m, Property q, float believed, float truth, float consequence,
                bool verified, std::vector<std::uint32_t> elements = {});
    void open_transition(Individual& p, Act act);
    void close_transition(Individual& p);
    BrainInput brain_input(const Individual& p, Act act) const;
    void log(const Individual& p, Act act, bool ok, std::string what);
    std::vector<Individual*> near(const Individual& p, int radius);
    Vec2i nearest_source(const Individual& p, Matter m) const;
    std::uint32_t nearest_loose(const Individual& p, Matter m) const;
    Vec2i nearest_water_edge(const Individual& p) const;
    float believed_kg(const Individual& p, Matter m) const;
    void add_build_options(Individual& p, std::vector<Intent>& out);
    void add_recipe_options(Individual& p, std::vector<Intent>& out);
    void add_test_options(Individual& p, std::vector<Intent>& out);
    void add_social_options(Individual& p, std::vector<Intent>& out);
    bool walk_towards(Individual& p, Vec2i target);
    bool drop_one(Individual& p);

    LabConfig cfg_{};
    std::uint64_t seed_ = 0;
    Tick tick_ = 0;
    Nature nature_;
    Structures structures_;
    std::vector<Individual> people_;
    std::vector<Intent> plans_;
    BrainSystem brain_;
    std::vector<Discovery> discoveries_;
    std::vector<LabEvent> events_;
    std::uint32_t next_discovery_ = 0;
};

}  // namespace ase::genesis
