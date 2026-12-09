#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

#include <nlohmann/json_fwd.hpp>

namespace ase {

enum class CognitionMode : std::uint8_t { Baseline, Hybrid, PureLlm, Replay };
enum class SaturationPolicy : std::uint8_t { Barrier, SlowTime, Fallback };
enum class ResourceLevel : std::uint8_t { Scarce, Normal, Abundant };
enum class UtilitySampling : std::uint8_t { Best, Softmax };

const char* to_string(CognitionMode m);
const char* to_string(SaturationPolicy p);
const char* to_string(UtilitySampling s);

struct WorldConfig {
    std::string scenario = "established_village";
    int width = 96;
    int height = 96;
    ResourceLevel resources = ResourceLevel::Normal;
    bool unequal_distribution = false;
    float houses_per_agent = 0.25f;
    // From this day on, gathering law_change_resource always fails (0 = the law never changes).
    int law_change_day = 0;
    std::string law_change_resource;
    // A new site goes to the best free tile within reach (beside a road, a lane apart from other houses) rather
    // than the nearest free one.
    bool street_plots = false;
};

struct PopulationConfig {
    int size = 10;
    bool similar_personalities = false;
    bool twins = false;  // founders come in pairs with the same sex, personality, genome and motives
};

struct CommunicationConfig {
    bool limited = false;
    int max_messages_per_day = 16;
    int hearing_radius = 3;
};

struct InferenceConfig {
    std::string backend = "ollama";
    std::string url = "http://127.0.0.1:11434";
    std::string model = "gemma4:e4b";
    std::string keep_alive = "5m";
    int slots = 2;
    int max_output_tokens = 96;
    int context_tokens = 2048;
    float temperature = 0.7f;
    int timeout_ms = 60000;
    int max_retries = 1;
    // backend "native": model is a GGUF path, run in-process through the prebuilt llama.cpp libraries.
    std::string native_lib_dir = "third_party/llama.cpp";
    std::string native_chat_format = "auto";
    bool native_grammar_top_k = true;
};

// Softmax draws at the genome's exploration temperature, as the neural policy does.
struct UtilityChoiceConfig {
    UtilitySampling sampling = UtilitySampling::Softmax;
    float strategy_weight = 0.0f;
    float noise = 0.0f;
};

struct CognitionConfig {
    CognitionMode mode = CognitionMode::Baseline;
    SaturationPolicy saturation = SaturationPolicy::SlowTime;
    int max_queue = 512;
    // Outside barrier mode, a decision requested at tick T must be applied by T + lag or the clock waits for it.
    int max_decision_lag_ticks = 3;
    int memory_items = 5;
    bool persistent_memory = true;
    bool prompt_inner = false;  // the LLM prompt shows the agent's own values and visible distress of people nearby
    bool prompt_social_hints = false;  // the LLM prompt says what giving, asking and trading do to the other person
    bool prompt_format_line = false;   // control: the decision prompt also asks for "a single JSON object" in words
    UtilityChoiceConfig utility;
    InferenceConfig inference;
};

struct LifeConfig {
    float days_per_year = 1.0f;  // simulated days per year of life; 365 is the real calendar
    float fertility = 0.35f;     // yearly chance of conception for a couple that meets every condition
    int household_cap = 8;       // residents a house holds before a couple stops having children
};

inline constexpr std::size_t kConfigDriveCount = 8;

struct MotiveConfig {
    float relax_rate = 0.05f;        // daily pull of each weight back to its set point
    float salience_rate = 0.04f;     // daily pull toward the drives that the day's outcomes touched
    float social_rate = 0.05f;       // per conversation, scaled by the listener's agreeableness and trust
    float upbringing_rate = 0.08f;   // daily pull of a child toward its parents' weights
    float max_daily_change = 0.03f;  // hard cap per drive per day
    float body_weight = 0.0f;        // fixed weight of the survival reward on top of personal utility, the same for everyone
    float min_weight = 0.05f;
    float max_weight = 1.0f;
    int history_days = 30;           // daily weight samples kept per agent; 0 keeps none
    std::array<float, kConfigDriveCount> initial_bias{};  // added to the founders' set points (experiment knob)
};

struct GeneticsConfig {
    float mutation = 0.1f;  // spread of the noise added to each inherited predisposition
};

struct BrainConfig {
    bool enabled = false;     // routine decisions go through each agent's own network on top of its instincts
    bool learning = true;     // false freezes every network at its initial weights (control condition)
    int hidden = 16;          // hidden units; parameters per agent grow linearly with it
    float influence = 0.25f;  // weight of the learned value against the instinct score
    float half_life_hours = 72.0f;  // simulated time after which the next decision's value counts half in the TD target
    bool average_reward = true;     // rewards are learned relative to the agent's own reward rate times the time elapsed
    bool max_target = false;        // bootstrap from the best next option (Q-learning) instead of the agent's own policy
    bool survival_reward_only = false;  // diagnostic ablation: the network learns only the survival part of each outcome
    float vicarious = 1.0f;   // learning-rate multiplier for lessons from the death of someone one knew (0 = off)
    float teaching = 1.0f;    // learning-rate multiplier for a child moving toward its parents' valuation (0 = off)
    bool action_heads = false;  // one output per action type on shared hidden features, instead of one shared output
    int replay = 4;           // past transitions kept per agent and replayed one per update
    float init_scale = 1.0f;  // multiplier on the fan-in initialisation of the first layer
    float td_clip = 2.0f;
    float weight_clip = 8.0f;
    float homeostatic = 1.0f;  // survival reward per unit of hunger + thirst relieved (negative when they grow) between decisions
    int history_days = 30;
};

// Each mechanism can be switched off on its own so experiments can compare architectures (ablation).
struct PsycheConfig {
    bool enabled = false;          // per-agent self model, world model and the mechanisms below; allocates nothing when off
    bool world_model = true;       // learned forward model of the agent's own actions and its prediction errors
    bool curiosity = true;         // intrinsic reward from learning progress and the option bias it creates
    bool metacognition = true;     // calibrated confidence, known unknowns, stakes-aware information seeking
    bool self_model = true;        // beliefs about own competence and conduct, contradictions with experience
    bool theory_of_mind = true;    // models of other agents built only from interactions and sightings
    bool hypotheses = true;        // conditional regularities the agent proposes and tests on its own outcomes
    bool imagination = true;       // counterfactual alternatives scored by the agent's own world model
    bool goals = true;             // self-set goals from interests and open questions
    bool workspace = false;        // experimental: one content wins attention and only its bias is broadcast
    bool reflection = false;       // budgeted language reflection through the shared local model
    float learning_rate = 0.15f;
    float curiosity_gain = 0.6f;   // Knowledge-drive reward per unit of learning progress
    float bias_scale = 0.3f;       // largest shift the psyche may add to an option's instinct score
    float belief_weight = 0.0f;    // > 0: supported hypotheses move the options they apply to (0 = they only explain)
    int min_experiences = 4;       // below this many outcomes the agent treats an action as unknown
    int reflections_per_day = 3;   // population budget for language reflection
    int reflection_max_tokens = 320;
    float reflection_temperature = 0.8f;
    std::string reflection_model;  // empty = cognition.inference.model
    std::string reflection_prompt = "facts";  // "facts": counts and times; "phrased": ready-made sentences (control)
    int aversive_days = 3;         // consecutive days of critical needs and high stress that flag an agent
    float aversive_stop_fraction = 0.0f;  // > 0: stop the run when this fraction of the living is flagged
};

// Modern village (scenario modern_village): money in whole reais, times in years of the life calendar.
struct ModernConfig {
    int start_treasury = 20000;
    int tax_pct = 15;              // income tax on pay
    int benefit = 0;               // per day to adults without pay or pension
    float first_election_years = 1.0f;
    float term_years = 4.0f;
    float campaign_years = 1.0f;   // candidacies open this long before the election
    float law_vote_years = 0.5f;   // a proposed law stays open at least one day
    int food_price = 12;           // retail per unit when the market is at its usual stock
    int water_price = 3;
    int wholesale_pct = 60;        // what the market pays producers and suppliers, as a share of retail
    int wood_price = 8;            // retail per unit of building material when the market is at its usual stock
    int stone_price = 10;
    int brick_price = 3;
    int material_import_pct = 140; // what the market pays suppliers outside, as a share of the base price
    int material_markup_pct = 20;  // retail floor over what the market's own stock cost
    bool production = true;        // villagers make building materials
    bool housing = true;           // families choose among home sizes; off, only `house` is built
    int rent_payback_days = 20;    // a block's flats repay its bill in this many days of rent
    int evict_after_days = 3;      // days of unpaid rent before a household loses its flat
    int pension = 70;              // per day, paid from outside the village
    int mayor_salary = 120;        // per day, from the town funds
    int utilities = 15;            // per home per day: water, power, internet
    int fuel = 10;                 // per car per day
    int transfer_per_capita = 40;  // per resident per day, from the state into the town funds
    bool disease = true;              // a contagious illness can reach the village
    float disease_arrival = 0.04f;    // daily chance that someone catches it outside the village
    float disease_contact = 0.12f;    // chance per face-to-face talk with someone ill
    float disease_household = 0.15f;  // daily chance per ill person living in the same home
    float disease_damage = 14.0f;     // health lost per day ill, before age; rest and food give some back
    float disease_recovery = 0.22f;   // daily chance of getting well after the second day
    int disease_immunity_days = 30;
    float conversion = 0.02f;         // chance per talk, scaled by the speaker's religiosity, of taking up their religion
    float faith_switch = 0.015f;      // daily chance that someone who cares about religion changes it under outside influence, less with tradition
    float culture_anchor = 0.05f;     // daily pull of each value back toward the person's family values
    float infant_death = 0.0125f;     // yearly chance a baby in its first year dies of illness (IBGE 2023: 12.5 per 1000)
    float partner_arrival = 0.1f;    // yearly chance that a single adult of 18-40 brings a partner from outside to live in the village
    float departure = 0.5f;           // yearly chance that a hungry household with no income and no money for food moves away
    std::int64_t start_money = -1;    // everyone's money on day 0; -1 = drawn by age
    int rich_count = 0;               // adults drawn by seed who start with rich_money instead
    std::int64_t rich_money = 0;
    std::string price_rule = "market";  // "market": shelf price follows the outside cost and scarcity; "administered": a plan set at each review
    int markup_pct = 67;                // retail over the outside cost at the usual stock, market rule
    float plan_review_years = 1.0f;     // administered prices are set again this often
    int plan_margin_pct = 0;            // administered price over last period's unit cost
    bool informal_legal = true;         // people may sell food and water to each other outside the market
    float informal_detection = 0.1f;    // chance an illegal street sale is caught
    int informal_fine_days = 5;         // fine = this many times the official retail of the goods
    bool innovation = true;             // output per shift grows with experience, investment and imitation
    float learning_ratio = 0.85f;       // Wright's law: cost per unit × this for each doubling of cumulative output
    float invest_rate = 0.3f;           // yearly chance an owner with spare cash invests, before openness and curiosity
    float invest_share = 0.1f;          // share of the spare cash put into one investment
    float invest_step = 0.05f;          // productivity gained by an investment that works
    float invest_success_max = 0.5f;
    float diffusion = 0.02f;            // share of the gap to the best of the same kind closed each year
    bool corruption = true;             // whoever holds public money may divert some of it
    float graft_rate = 0.2f;            // yearly chance of diverting at full temptation
    float graft_share = 0.01f;          // share of the pool taken at once, at most 10 mayor salaries
    float audit = 0.2f;                 // yearly chance an audit finds an open case
    float whistle = 0.02f;              // chance per face-to-face talk that the listener notices what the official did
    int public_after = 5;               // people who know before it is public
    bool commerce = true;               // bakeries, restaurants and shops may open
    int clothes_price = 60;             // what a shop pays outside for one unit
    int household_price = 90;
    std::string regime = "market";      // "modern_socialism" turns on every switch below that the config leaves out
    bool regime_locked = false;         // laws cannot move the regime's parameters
    bool public_markets = false;        // S1: the town runs the markets at cost and pays water, power and internet
    bool cooperatives = false;          // S2: establishments pass to their workers instead of closing; new ones open as such
    bool job_guarantee = false;         // S3: public work at guarantee_wage for adults with no vacancy
    float pay_band = 0.0f;              // S4: highest wage paid in the town at most this times the lowest; 0 = none
    bool tax_brackets = false;          // S5: progressive brackets on each pay instead of the flat rate
    std::int64_t inheritance_cap = 0;   // S5: estate above this goes to the public purse; 0 = none
    bool public_fund = false;           // S6: a fund fed by taxes and estates, earning outside, paying a dividend
    bool social_housing = false;        // S7: the town builds blocks and lets flats by need at a share of pay
    std::int64_t guarantee_wage = 60;
    std::int64_t shop_wage = 90;
    float fund_tax_share = 0.5f;        // share of every tax that goes to the fund
    float fund_return = 0.03f;          // yearly return of the fund's outside investments
    float dividend_share = 0.5f;        // share of the return paid out equally to adults
    int social_rent_pct = 25;           // rent of a social flat, percent of the household's pay
    int coop_reserve_pct = 20;          // share of a cooperative's surplus kept in the till
};

// Weather as world state: the sky changes every six hours from the seed, the season and the hour. A config file of a
// modern village turns it on unless it sets enabled false; the struct default stays off.
struct WeatherConfig {
    bool enabled = false;
    int season_days = 30;       // days from one spring to the next
    float mean_c = 12.0f;       // yearly mean air temperature
    float season_c = 9.0f;      // half the gap between mid-summer and mid-winter
    float day_c = 6.0f;         // half the gap between afternoon and pre-dawn on a clear day
    float wetness = 0.3f;       // share of new spells that bring rain or snow
    float persistence = 0.65f;  // chance a spell keeps the sky it had
    float chill_per_hour = 0.002f;  // chance per hour fully exposed of catching the illness (modern village)
};

struct SimulationConfig {
    std::uint64_t seed = 42;
    int duration_days = 1;
    int autosave_every_days = 1;
    double ticks_per_second = 0.0;
};

struct EngineConfig {
    std::string name = "default";
    WorldConfig world;
    PopulationConfig population;
    CommunicationConfig communication;
    CognitionConfig cognition;
    LifeConfig life;
    MotiveConfig motivation;
    GeneticsConfig genetics;
    BrainConfig brain;
    PsycheConfig psyche;
    ModernConfig modern;
    WeatherConfig weather;
    SimulationConfig simulation;
    std::filesystem::path output_dir = "runs/default";
};

EngineConfig config_from_json(const nlohmann::json& j);
nlohmann::json config_to_json(const EngineConfig& c);
EngineConfig load_config(const std::filesystem::path& path);

}  // namespace ase
