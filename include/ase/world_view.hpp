#pragma once

// Read-only, copy-out view of the simulation for front-ends (ImGui viewer, Godot GDExtension).
// Consumers never touch engine internals and never drive the simulation clock.
// Coordinates are tile units; a renderer maps them to its own world space.

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ase::view {

// Index = value stored in Frame::terrain.
inline constexpr std::array<std::string_view, 6> kTerrainNames = {"grass", "water", "forest", "field", "rock", "berry_bushes"};

// Names in fixed chunks shared between snapshots of the same world: only the chunk that grows is copied again.
inline constexpr std::size_t kNameChunk = 4096;
using NameChunks = std::vector<std::shared_ptr<const std::vector<std::string>>>;
inline const std::string& chunk_name(const NameChunks& chunks, std::uint32_t id) {
    static const std::string none;
    const std::size_t c = id / kNameChunk, i = id % kNameChunk;
    return c < chunks.size() && chunks[c] && i < chunks[c]->size() ? (*chunks[c])[i] : none;
}

struct Agent {
    std::uint32_t id = 0;
    std::int16_t x = 0, y = 0;
    bool alive = true;
    bool thinking = false;     // a decision was requested and is not applied yet
    std::string_view action;   // current action name (static storage), drives animation state
    std::int16_t dest_x = 0, dest_y = 0;
    bool approaching = false;  // walking to dest; otherwise dest is stale
    float health = 100;
    float hunger = 0, thirst = 0, fatigue = 0, loneliness = 0, safety = 0;  // 0..100, higher = more urgent
    float happiness = 0, stress = 0;                                        // 0..1
    std::int32_t home = -1;  // building id
    float age = 30;          // years
    bool female = false;
    bool pregnant = false;
    std::int32_t partner = -1;
};

struct Building {
    std::uint32_t id = 0;
    std::string kind;
    std::int16_t x = 0, y = 0;
    std::int32_t owner = -1;
    bool complete = true;
    float progress = 1;  // share of the labour done, 0..1
};

struct Event {
    std::uint64_t tick = 0;
    std::string kind;
    std::int32_t a = -1, b = -1;
    std::int16_t x = 0, y = 0;
    std::string note;
};

// A map layer that consecutive frames share while it does not change.
template <class T>
class Layer {
public:
    Layer() = default;
    explicit Layer(std::shared_ptr<const std::vector<T>> data) : data_(std::move(data)) {}
    const std::vector<T>& get() const {
        static const std::vector<T> empty;
        return data_ ? *data_ : empty;
    }
    operator const std::vector<T>&() const { return get(); }
    const T& operator[](std::size_t i) const { return (*data_)[i]; }
    std::size_t size() const { return get().size(); }
    bool empty() const { return get().empty(); }
    auto begin() const { return get().begin(); }
    auto end() const { return get().end(); }
    bool shares(const Layer& other) const { return data_ == other.data_; }

private:
    std::shared_ptr<const std::vector<T>> data_;
};

inline constexpr std::array<std::string_view, 5> kSkyNames{"clear", "cloudy", "rain", "snow", "fog"};
inline constexpr std::array<std::string_view, 4> kSeasonNames{"spring", "summer", "autumn", "winter"};

struct Frame {
    std::uint64_t tick = 0;
    int day = 0;
    int minute_of_day = 0;
    // Weather of the world: sky index into kSkyNames, -1 when the world has none.
    int sky = -1;
    int season = 0;  // index into kSeasonNames
    float temperature_c = 0;
    int width = 0, height = 0;
    Layer<std::uint8_t> terrain;          // row-major, index into kTerrainNames
    std::vector<std::uint16_t> amount;    // row-major, harvestable units left on the tile
    Layer<std::uint16_t> capacity;        // row-major, regrowth ceiling of the tile
    Layer<std::uint8_t> road;             // row-major: 0 none, 1 worn track, 2 paved
    std::vector<Agent> agents;
    NameChunks names;                     // by agent id
    std::vector<Building> buildings;
    std::vector<Event> events;            // events after the requested tick, oldest first
    const std::string& name(std::uint32_t id) const { return chunk_name(names, id); }
};

struct ResourceTotals {
    std::string name;
    std::int64_t on_land = 0, carried = 0, stored = 0;
};

struct Amount {
    std::string resource;
    int count = 0;
};

struct Score {
    std::string name;
    float value = 0;
};

struct DecisionRecord {
    std::uint64_t tick = 0;
    std::string source;  // utility, llm, fallback, replay
    std::string action;
    std::int32_t target = -1;
    bool has_place = false;
    std::int16_t x = 0, y = 0;
    std::string resource;
    int amount = 0;
    std::string reason;   // the model's own words; empty for rule-based decisions
    std::string outcome;  // engine text; empty while in progress, "failed: ..." on failure
};

struct MemoryRecord {
    std::uint64_t tick = 0;
    std::string kind;  // memory kind name, e.g. found_resource
    std::int32_t other = -1;
    std::string resource;
    int amount = 0;
    std::int16_t x = 0, y = 0;
    int repeats = 1;
    float score = 0;    // retrieval score now
    float valence = 0;  // -1..1
};

struct PlaceRecord {
    std::string kind;  // resource, home, storehouse, well, plaza, house
    std::string resource;
    std::int16_t x = 0, y = 0;
    int amount = 0;
    std::uint64_t seen = 0;
    float confidence = 0;
    std::int32_t told_by = -1;  // -1 = seen personally
};

struct StrategyRecord {
    std::string action;
    int tries = 0, successes = 0;
    float value = 0;
};

struct DriveRecord {
    std::string drive;  // survival, comfort, wealth, knowledge, belonging, family, altruism, achievement
    float weight = 0;     // current motivational weight
    float set_point = 0;  // where the weight relaxes to (temperament)
    float received = 0;   // running mean of reward actually received on this drive
};

struct MotiveSnapshot {
    std::uint32_t day = 0;
    std::vector<float> weights;  // same order as AgentDetail::motives
};

struct BrainRecord {
    bool active = false;  // false when this agent has no network (brain disabled)
    std::size_t params = 0;
    std::uint32_t updates = 0, decisions = 0;
    float norm = 0, drift = 0;  // L2 of the weights; L2 distance from the initial weights
    float td_error = 0, reward = 0;
    // The last choice the network weighed, explained unit by unit: value = out_bias + sum(activation * out_weight).
    // Empty until this agent has chosen once.
    struct Neuron {
        float activation = 0;  // after the ReLU
        float out_weight = 0;  // into the value of last_action
        float bias = 0;
        float in_norm = 0;     // L2 of the unit's input weights
    };
    std::vector<Neuron> neurons;
    std::string last_action;
    float last_value = 0, out_bias = 0;
    std::size_t heads = 1;
    std::size_t inputs = 0;
    std::vector<float> input_weights;  // hidden-major: input_weights[h * inputs + i]
};

struct BrainSnapshot {
    std::uint32_t day = 0;
    float norm = 0, drift = 0, td_error = 0, reward = 0;
    std::uint32_t updates = 0;
};

struct TieRecord {
    std::int32_t other = -1;
    std::string name;
    float familiarity = 0;     // 0..1
    float trust = 0, affinity = 0;  // -1..1
    int interactions = 0, cooperations = 0, conflicts = 0;
    std::uint64_t last = 0;
};

struct KinRecord {
    std::uint32_t id = 0;
    std::string name;
    std::string relation;  // partner, mother, father, child, sibling
    int age = 0;
    bool alive = true;
};

struct GroupRef {
    std::uint32_t id = 0;
    std::string name;
};

enum class EventCategory : std::uint8_t { Life, Social, Group, Construction, Economy, Knowledge, Failure, Count };
inline constexpr std::array<std::string_view, 7> kCategoryNames = {"life", "social", "group", "construction", "economy", "knowledge", "failure"};

struct TimelineItem {
    std::uint64_t seq = 0;  // chronicle order; also the stable identity of the event
    std::uint64_t tick = 0, last_tick = 0;
    std::string kind;
    EventCategory category = EventCategory::Social;
    std::int32_t a = -1, b = -1;
    std::int16_t x = 0, y = 0;
    std::string resource;
    int amount = 0;
    std::uint32_t extra = 0;
    std::string note;
    std::uint32_t repeats = 1;  // consecutive identical events folded into this one
    bool vital = false;         // births, deaths, couples, elections and law votes, never evicted
};

// One person in the modern village (scenario modern_village); `on` stays false in every other world. Money in whole reais.
struct CitizenInfo {
    bool on = false;
    std::string job;  // unemployed, farmer, shopkeeper, doctor, teacher, builder, remote_worker, retired, student
    std::int64_t money = 0, earned = 0;  // earned: lifetime pay before tax
    float education = 0;                 // 0..1
    std::vector<std::string> devices;    // phone, computer, car
    std::vector<Score> culture;          // religiosity, tradition, collectivism, technology; 0..1
    std::string faith;                   // none, catholic, evangelical, spiritist, afro_brazilian
    int sick_days = 0;                   // 0 = well
    int shifts_today = 0;
    bool mayor = false, candidate = false;
};

// Everything an inspector panel shows about one agent, as data rather than REPL text.
struct AgentDetail {
    std::uint32_t id = 0;
    std::string name;
    int age = 0;
    bool female = false;
    std::string stage;  // infant, child, adult, elder
    bool alive = true;
    bool left = false;  // moved away: not alive, and died_at is the day they left
    std::uint64_t died_at = 0;
    float pregnancy = -1;  // 0..1 of the term while expecting, else -1
    std::vector<KinRecord> family;
    std::vector<Score> personality;  // 0..100 per trait
    std::vector<Score> temperament;  // inherited starting personality, 0..100 per trait
    std::vector<Score> genome;       // plasticity, learning_rate, exploration, reward_sensitivity
    std::vector<DriveRecord> motives;
    std::vector<MotiveSnapshot> motive_history;  // oldest first
    BrainRecord brain;
    std::vector<BrainSnapshot> brain_history;    // oldest first
    std::vector<Score> emotions;     // 0..1
    std::vector<Score> skills;       // 0..1; food, water, wood, stone, building, social
    std::vector<Amount> inventory;
    int carry_capacity = 0;
    std::int32_t home = -1;
    std::int16_t home_x = 0, home_y = 0;
    std::vector<GroupRef> groups;
    std::string action;
    bool deciding = false;
    bool approaching = false;
    std::int16_t dest_x = 0, dest_y = 0;
    std::int32_t commons_balance = 0;  // deposited minus taken
    std::vector<DecisionRecord> decisions;  // oldest first
    std::vector<MemoryRecord> memories;     // newest first
    std::vector<PlaceRecord> places;
    std::vector<StrategyRecord> strategy;   // only actions tried at least once
    std::vector<TieRecord> ties;            // closest first
    std::string prompt_system, prompt_user;
    std::vector<std::string> allowed_actions;

    int generation = 0;  // founders are 0; a child is one more than its older-generation parent
    std::int16_t x = 0, y = 0;
    struct Step {
        std::int16_t x = 0, y = 0;
    };
    std::vector<Step> path;  // remaining walk to the destination, next step first
    // Decisions the world received for this agent, by source.
    std::uint32_t decided_utility = 0, decided_neural = 0, decided_llm = 0, decided_fallback = 0, decided_replay = 0;
    std::uint32_t decided_invalid = 0;
    // Model answers the world received for this agent; failed or unparseable attempts count only in the world total.
    std::uint32_t llm_calls = 0;
    std::uint64_t llm_prompt_tokens = 0, llm_gen_tokens = 0;
    double llm_latency_mean_ms = 0, llm_latency_max_ms = 0, llm_queue_mean_ms = 0;
    std::vector<TimelineItem> life;  // events this agent took part in, newest first
    bool life_truncated = false;            // older non-vital events were evicted from the chronicle
    CitizenInfo citizen;
};


inline constexpr std::array<std::string_view, 5> kSourceNames = {"utility", "llm", "fallback", "replay", "neural"};
inline constexpr std::array<std::string_view, 4> kStageNames = {"infant", "child", "adult", "elder"};

// One census row: numbers only, so copying a million of them stays cheap. Needs and moods are quantised to 0..100.
struct PersonRow {
    enum Flag : std::uint8_t { Alive = 1, Female = 2, Pregnant = 4, Deciding = 8, Critical = 16, Left = 32 };
    std::uint32_t id = 0;
    std::int16_t x = 0, y = 0;
    std::int32_t home = -1, partner = -1, mother = -1, father = -1;
    std::int32_t group = -1;  // first group joined, -1 = none
    std::uint64_t died_at = 0;
    float age = 0;
    std::int32_t wealth = 0;  // units carried, every resource
    std::uint32_t memories = 0, places = 0;
    std::uint32_t decisions = 0;      // decisions the world received for this agent
    std::uint32_t brain_updates = 0;  // gradient steps of the agent's own network
    float brain_drift = 0, reward = 0;
    std::uint16_t ties = 0, friends = 0, hostile = 0, generation = 0;
    std::uint8_t health = 0, hunger = 0, thirst = 0, fatigue = 0, loneliness = 0, safety = 0;  // 0..100
    std::uint8_t happiness = 0, stress = 0;                                                    // 0..100
    std::uint8_t best_skill = 0;  // 0..100
    std::uint8_t groups = 0;
    std::uint8_t stage = 0;        // index into kStageNames
    std::uint8_t action = 0;       // index into Census::actions
    std::uint8_t last_source = 255;  // index into kSourceNames, 255 = no decision yet
    std::uint8_t flags = 0;
    std::uint8_t flat = 0;  // household within `home`; a block of flats holds several
    bool alive() const { return flags & Alive; }
    bool left() const { return flags & Left; }
};

// One run read from its summary.json. Older engine versions wrote fewer fields: a missing count is -1, a missing
// rate or time is NaN, a missing text is empty.
struct RunRecord {
    std::string path;  // folder of the summary, relative to the folder that was read
    std::string name, scenario, mode, model, brain, state_hash;
    std::int64_t seed = -1, population = -1, day = -1, alive = -1, births = -1, deaths = -1, llm_decisions = -1,
                 prompt_tokens = -1, gen_tokens = -1;
    double valid_rate = std::numeric_limits<double>::quiet_NaN(), latency_p50_ms = std::numeric_limits<double>::quiet_NaN(),
           wall_seconds = std::numeric_limits<double>::quiet_NaN();
    int conservation_ok = -1;  // -1 unknown, 0 broken, 1 held
};

struct Census {
    std::uint64_t tick = 0;
    int day = 0;
    std::vector<PersonRow> rows;  // index = agent id
    NameChunks name_chunks;
    std::vector<std::string> actions;   // action names, indexed by PersonRow::action
    std::vector<std::string> groups;    // group names, indexed by group id
    double build_ms = 0;
    const std::string& name(std::uint32_t id) const { return chunk_name(name_chunks, id); }
};

struct TimelineQuery {
    std::uint32_t categories = (1u << static_cast<unsigned>(EventCategory::Count)) - 1;
    std::int32_t agent = -1;          // only events this agent took part in
    std::string text;                 // case-insensitive match on kind, note or a participant's name
    std::uint64_t before_seq = UINT64_MAX;  // page: events older than this
    std::size_t limit = 200;
    bool fold_repeats = true;
    bool operator==(const TimelineQuery&) const = default;
};

struct TimelinePage {
    std::uint64_t tick = 0;
    std::vector<TimelineItem> items;  // newest first
    std::array<std::uint64_t, static_cast<std::size_t>(EventCategory::Count)> totals{};  // every event ever recorded
    std::uint64_t recorded = 0;       // events kept by the chronicle now
    std::uint64_t oldest_kept_tick = 0;
    bool evicted = false;             // older non-vital events are no longer in memory
    bool more = false;                // older matches exist beyond this page
    double build_ms = 0;
};

struct Histogram {
    float lo = 0, hi = 1;
    std::vector<std::uint32_t> bins;
    std::uint64_t count = 0;
    double mean = 0;
};

struct GroupInfo {
    std::uint32_t id = 0;
    std::string name, purpose;
    std::int32_t founder = -1;
    std::uint32_t members = 0;
    std::uint64_t formed = 0;
};

inline constexpr std::size_t kAffinityBins = 20;  // equal bins over -1..1

struct DaySample {
    int day = 0;
    std::uint32_t alive = 0, births = 0, deaths = 0, couples = 0, groups = 0;
    std::uint64_t ties = 0, friendships = 0, hostilities = 0;
    float happiness = 0, health = 0, stress = 0;
    std::uint64_t decisions_utility = 0, decisions_neural = 0, decisions_llm = 0, decisions_fallback = 0;
    float brain_drift = 0, brain_reward = 0;  // means over agents with a network
    std::array<std::uint32_t, kAffinityBins> affinity{};  // ties with two or more interactions, by affinity
};

struct Tally {
    std::string name;
    std::int64_t value = 0;
};

struct LawInfo {
    int day = 0;
    std::string law;  // tax_rate (percent), benefit (reais per day)
    int previous = 0, value = 0;
    std::int32_t proposer = -1;
    int yes = 0, no = 0;
    bool passed = false;
};

struct ElectionInfo {
    int day = 0;
    std::int32_t winner = -1, incumbent = -1;
    int votes = 0, turnout = 0, electorate = 0, candidates = 0;
};

struct CandidateInfo {
    std::uint32_t id = 0;
    int votes = 0;  // ballots cast so far
};

struct TownDay {
    int day = 0;
    std::int64_t money_total = 0, treasury = 0, output = 0;
    int employed = 0, adults = 0, tax_pct = 0, benefit = 0, food_price = 0;
    float gini = 0;
    int sick = 0, new_cases = 0, illness_deaths = 0, conversions = 0;
};

// A production building that has opened; the site shows as construction until then.
struct EstablishmentInfo {
    std::int64_t building = -1;
    std::string kind, owner;  // owner empty when the building belongs to no one
    std::int64_t cash = 0;
    int workers = 0, stock = 0;  // stock: units of the building's output held for sale
    bool open = false;           // false once it has closed
    int opened_day = 0, closed_day = -1;
    // Commerce sites: per good (bread, meal, clothes, household goods), 0 where the kind sells none of it.
    bool commerce = false;
    std::array<int, 4> prices{}, shelf{}, target{};
    int served_yesterday = 0, serves = 0;  // serves: people it can serve in a day
    std::int64_t sales = 0;  // till takings so far today
};

// A finished home; a block of flats lets each flat at the same rent.
struct HomeInfo {
    std::int64_t building = -1;
    std::string kind, owner;  // owner empty when the home belongs to no one
    int capacity = 0, residents = 0, flats = 1, flats_let = 0;
    std::int64_t rent = 0;  // per flat and day; 0 for a house
};

// The modern village's town, market and money; `on` stays false in every other world.
struct TownInfo {
    bool on = false;
    std::int32_t mayor = -1;
    std::int64_t treasury = 0;
    int tax_pct = 0, benefit = 0;
    int election_day = 0;  // ballots are cast on this day and counted when it ends
    bool campaign_open = false;
    std::vector<CandidateInfo> candidates;
    bool proposal_open = false;
    std::string proposal_law;
    int proposal_from = 0, proposal_to = 0, proposal_closes = 0, proposal_yes = 0, proposal_no = 0;
    std::int32_t proposer = -1;
    std::vector<LawInfo> laws;            // oldest first
    std::vector<ElectionInfo> elections;  // oldest first
    bool market_open = false;             // someone runs the market
    int food_price = 0, water_price = 0, market_food = 0, market_water = 0;
    std::array<int, 3> material_price{}, material_import{};  // wood, stone, brick: market price and what an import costs
    std::vector<EstablishmentInfo> establishments;
    std::vector<HomeInfo> homes;
    int home_seekers = 0;   // homeless adults plus adults whose home is crowded
    int homeless = 0;       // living adults without a home
    int over_capacity = 0;  // people beyond what their home or flat holds, summed over homes and flats
    std::int64_t money_total = 0, ledger_initial = 0, inflow = 0, outflow = 0;  // inflow and outflow cross the village edge
    bool money_ok = true;
    float wealth_gini = 0;  // over living adults' money, at the last day sample
    float education = 0;    // mean over the living
    std::vector<Score> jobs;        // living people per occupation
    std::vector<Score> devices;     // living owners per item
    std::vector<Score> culture;     // means, 0..1
    std::vector<Score> culture_sd;  // spread around those means
    std::vector<Score> faiths;      // living people per religion, "none" included
    int sick = 0;                   // ill now
    std::vector<Tally> activity;    // totals since the start: shifts, purchases, calls...
    std::vector<Tally> flows;       // money totals since the start: wages, taxes, benefits...
    std::vector<TownDay> history;   // one sample per day, oldest first
};

// Readings of the panorama; the engine picks them with the thresholds in docs/ODD.md ("Panorama").
enum class Regime : std::uint8_t { Gathering, MarketClosed, FreeMarket, MarketTaxed, MarketWelfare };
enum class Spread : std::uint8_t { Equal, Moderate, Concentrated, Extreme };  // by the Gini of wealth
enum class Share : std::uint8_t { None, Minority, Divided, Majority, All };   // part of the people with a trait
enum class Condition : std::uint8_t { Good, Strained, Crisis };
enum class Climate : std::uint8_t { Isolated, Tense, Mixed, Friendly };
enum class Trend : std::int8_t { Down = -1, Flat = 0, Up = 1 };
enum class Lean : std::int8_t { Low = -1, Middle = 0, High = 1 };
enum class Spreading : std::uint8_t { None, Isolated, Outbreak, Epidemic };  // how far an illness has gone

// A block of flats finished, or a household evicted from its flat.
struct HousingEvent {
    int day = 0;
    std::int32_t person = -1;  // who finished the block, or the evicted tenant
    std::int32_t owner = -1;   // the block's owner
    std::int64_t building = -1;
};

struct PanoramaYear {
    int year = 0, first_day = 0, last_day = 0;
    std::uint32_t births = 0, deaths = 0, alive = 0;  // alive at the year's last day sample
    int alive_change = 0;                              // against the previous year's last sample
    std::vector<ElectionInfo> elections;
    std::vector<LawInfo> laws;  // votes closed in the year, passed or not
    std::vector<GroupInfo> groups_formed;
    std::vector<EstablishmentInfo> establishments_opened, establishments_closed;
    std::vector<HousingEvent> blocks_built, evictions;
    bool money = false;  // gini and work below are the modern village's money and jobs
    float gini_from = 0, gini_to = 0;
    Trend gini_trend = Trend::Flat;
    int employed = 0, adults = 0;
    float health_from = 0, health_to = 0;  // 0..100
    Trend health_trend = Trend::Flat;
    float happiness_from = 0, happiness_to = 0;  // 0..1
    Trend happiness_trend = Trend::Flat;
    int new_cases = 0, illness_deaths = 0, conversions = 0, peak_sick = 0;
    Spreading peak = Spreading::None;  // worst day of the year
};

// The society in a few readings for the observatory's side panel: what holds now and what each year changed.
struct Panorama {
    int year = 0;
    float days_per_year = 1;
    std::uint32_t alive = 0, children = 0, adults = 0, elders = 0;
    std::uint32_t births_this_year = 0, deaths_this_year = 0;
    std::uint64_t deaths = 0, old_age_deaths = 0, infant_deaths = 0;

    Regime regime = Regime::Gathering;
    int tax_pct = 0, benefit = 0;

    std::int32_t mayor = -1;
    int mayor_since_year = -1, mayor_terms = 0, elections = 0;
    std::uint32_t group_count = 0, largest_group_members = 0;
    std::string largest_group, largest_group_purpose;

    bool money = false;                // wealth below is money of living adults; otherwise units carried by the living
    std::uint32_t holders = 0;         // people the wealth readings count
    std::uint32_t top_count = 0;       // the richest tenth, at least one person
    float top_share = 0;               // their part of the total, 0..1
    std::uint32_t half_count = 0;      // fewest people who together hold half of it
    std::uint32_t without = 0;         // holding nothing
    std::int32_t richest = -1;
    float gini = 0;
    Spread spread = Spread::Equal;

    bool faith = false;  // religiosity and religions exist only in the modern village
    std::uint32_t religious = 0;  // religiosity at least 0.5
    Share religious_share = Share::None;
    float religiosity = 0;
    std::int64_t worship = 0;
    std::vector<Score> faiths;      // living people per religion, most followed first, "none" last
    std::string main_faith;         // most followed religion, empty when nobody has one
    std::uint32_t main_faith_count = 0;
    Share main_faith_share = Share::None;
    std::int64_t conversions = 0;

    bool disease = false;  // a contagious illness is modelled (modern village)
    std::uint32_t sick = 0;
    Spreading spreading = Spreading::None;
    std::int64_t cases = 0, illness_deaths = 0, treated = 0;

    float health = 0;  // mean, 0..100
    std::uint32_t critical = 0;  // same rule as PersonRow::Critical
    Condition condition = Condition::Good;

    std::uint32_t couples = 0;
    std::uint64_t friendships = 0, hostilities = 0;
    Climate climate = Climate::Isolated;

    bool work = false;
    int employed = 0, working_age = 0;
    float education = 0;
    std::uint32_t phones = 0;
    std::vector<Score> culture;  // tradition, collectivism, technology means, 0..1
    std::vector<Lean> culture_lean;

    std::vector<PanoramaYear> years;  // oldest first
};

struct Society {
    std::uint64_t tick = 0;
    std::uint32_t alive = 0;
    Histogram affinity, trust, ties_per_person, age, wealth, brain_drift, brain_reward;
    std::uint64_t directed_ties = 0, pairs = 0, mutual_friends = 0, negative_edges = 0;
    float min_affinity = 0, max_affinity = 0;
    std::vector<std::uint32_t> females_by_decade, males_by_decade;  // alive
    std::vector<std::uint32_t> alive_by_generation, dead_by_generation;
    std::vector<GroupInfo> groups;
    std::vector<Score> traits, temperament, motives, skills;  // population means; traits 0..100, others 0..1
    std::vector<Score> activities;                            // people per current action
    double wealth_gini = 0;
    std::uint32_t brains = 0;
    double brain_updates_mean = 0;
    std::vector<DaySample> history;  // one sample per simulated day, oldest first
    TownInfo town;
    Panorama panorama;
    double build_ms = 0;
};

// Society-level counters for a HUD; refreshed at a lower rate than frames.
struct Summary {
    std::uint64_t tick = 0;
    int day = 0, hour = 0, minute = 0;
    std::size_t alive = 0, total = 0;
    std::uint64_t births = 0, deaths = 0, old_age_deaths = 0, couples = 0;
    std::size_t buildings = 0, houses = 0;
    std::size_t groups = 0, relationships = 0, friendships = 0, hostilities = 0;
    std::vector<ResourceTotals> resources;
    std::string cognition;
    std::size_t awaiting = 0, queued = 0, in_flight = 0;
    std::uint64_t llm_decisions = 0, utility_decisions = 0, fallback_decisions = 0, applied = 0, invalid = 0;
    std::uint64_t neural_decisions = 0, replay_decisions = 0;
    double valid_rate = 1.0;
    bool valid_rate_known = false;  // false until the world validated at least one decision
    std::string cognition_mode;     // baseline, hybrid, pure_llm
    std::string model;              // inference model; meaningful only when the mode uses the LLM
    bool brain_enabled = false, brain_learning = false;
    std::size_t brain_params = 0;   // trainable parameters per agent
    float days_per_year = 1;        // simulated days per year of age
    std::size_t relationship_pairs = 0;  // people pairs with a tie in either direction
    double frame_ms = 0, census_ms = 0, society_ms = 0, detail_ms = 0;  // cost of the last publish on the simulation thread
    double frame_interval_ms = 0;   // current frame publish interval, widened when frames get expensive
    double latency_p50_ms = 0, latency_p95_ms = 0;
    double gen_tok_s = 0;
    double ticks_per_s = 0, sim_days_per_hour = 0, tick_ms_mean = 0;
    double gpu_used_mb = 0, gpu_total_mb = 0;
};

// What one building kind is built of, from the engine's building table: materials before it works, and flats.
struct BuildingMaterials {
    std::string kind;
    int wood = 0, stone = 0, brick = 0;
    int flats = 1;
};

}  // namespace ase::view
