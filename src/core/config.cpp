#include "core/config.hpp"

#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "core/types.hpp"
#include "motivation/motivation.hpp"

namespace ase {

const char* to_string(CognitionMode m) {
    switch (m) {
        case CognitionMode::Baseline: return "baseline";
        case CognitionMode::Hybrid: return "hybrid";
        case CognitionMode::PureLlm: return "pure_llm";
        case CognitionMode::Replay: return "replay";
    }
    return "?";
}

const char* to_string(UtilitySampling s) { return s == UtilitySampling::Softmax ? "softmax" : "best"; }

const char* to_string(SaturationPolicy p) {
    switch (p) {
        case SaturationPolicy::Barrier: return "barrier";
        case SaturationPolicy::SlowTime: return "slow_time";
        case SaturationPolicy::Fallback: return "fallback";
    }
    return "?";
}

namespace {

CognitionMode parse_mode(const std::string& s) {
    if (s == "baseline") return CognitionMode::Baseline;
    if (s == "hybrid") return CognitionMode::Hybrid;
    if (s == "pure_llm" || s == "llm") return CognitionMode::PureLlm;
    if (s == "replay") return CognitionMode::Replay;
    throw std::invalid_argument("unknown cognition.mode: " + s);
}

SaturationPolicy parse_policy(const std::string& s) {
    if (s == "barrier") return SaturationPolicy::Barrier;
    if (s == "slow_time") return SaturationPolicy::SlowTime;
    if (s == "fallback") return SaturationPolicy::Fallback;
    throw std::invalid_argument("unknown cognition.saturation: " + s);
}

UtilitySampling parse_sampling(const std::string& s) {
    if (s == "best") return UtilitySampling::Best;
    if (s == "softmax") return UtilitySampling::Softmax;
    throw std::invalid_argument("unknown cognition.utility.sampling: " + s);
}

ResourceLevel parse_level(const std::string& s) {
    if (s == "scarce") return ResourceLevel::Scarce;
    if (s == "normal") return ResourceLevel::Normal;
    if (s == "abundant") return ResourceLevel::Abundant;
    throw std::invalid_argument("unknown world.initial_resources: " + s);
}

const char* level_name(ResourceLevel l) {
    switch (l) {
        case ResourceLevel::Scarce: return "scarce";
        case ResourceLevel::Normal: return "normal";
        case ResourceLevel::Abundant: return "abundant";
    }
    return "?";
}

template <typename T>
void get_to(const nlohmann::json& j, const char* key, T& out) {
    if (auto it = j.find(key); it != j.end()) it->get_to(out);
}

}  // namespace

EngineConfig config_from_json(const nlohmann::json& j) {
    EngineConfig c;
    get_to(j, "name", c.name);
    get_to(j, "seed", c.simulation.seed);
    get_to(j, "population", c.population.size);
    if (auto w = j.find("world"); w != j.end()) {
        get_to(*w, "scenario", c.world.scenario);
        if (w->contains("size")) {
            c.world.width = c.world.height = (*w)["size"].get<int>();
        }
        get_to(*w, "width", c.world.width);
        get_to(*w, "height", c.world.height);
        if (w->contains("initial_resources")) c.world.resources = parse_level((*w)["initial_resources"]);
        get_to(*w, "unequal_distribution", c.world.unequal_distribution);
        get_to(*w, "houses_per_agent", c.world.houses_per_agent);
        get_to(*w, "law_change_day", c.world.law_change_day);
        get_to(*w, "law_change_resource", c.world.law_change_resource);
        get_to(*w, "street_plots", c.world.street_plots);
    }
    if (auto p = j.find("personality"); p != j.end()) c.population.similar_personalities = (*p == "similar");
    get_to(j, "twins", c.population.twins);
    if (auto m = j.find("communication"); m != j.end()) {
        if (m->contains("mode")) c.communication.limited = ((*m)["mode"] == "limited");
        get_to(*m, "max_messages_per_day", c.communication.max_messages_per_day);
        get_to(*m, "hearing_radius", c.communication.hearing_radius);
    }
    if (auto cg = j.find("cognition"); cg != j.end()) {
        if (cg->contains("mode")) c.cognition.mode = parse_mode((*cg)["mode"]);
        if (cg->contains("saturation")) c.cognition.saturation = parse_policy((*cg)["saturation"]);
        get_to(*cg, "max_queue", c.cognition.max_queue);
        get_to(*cg, "max_decision_lag_ticks", c.cognition.max_decision_lag_ticks);
        get_to(*cg, "memory_items", c.cognition.memory_items);
        get_to(*cg, "persistent_memory", c.cognition.persistent_memory);
        get_to(*cg, "prompt_inner", c.cognition.prompt_inner);
        get_to(*cg, "prompt_social_hints", c.cognition.prompt_social_hints);
        get_to(*cg, "prompt_format_line", c.cognition.prompt_format_line);
        if (auto u = cg->find("utility"); u != cg->end()) {
            if (u->contains("sampling")) c.cognition.utility.sampling = parse_sampling((*u)["sampling"]);
            get_to(*u, "strategy_weight", c.cognition.utility.strategy_weight);
            get_to(*u, "noise", c.cognition.utility.noise);
        }
        get_to(*cg, "max_output_tokens", c.cognition.inference.max_output_tokens);
        if (auto inf = cg->find("inference"); inf != cg->end()) {
            auto& i = c.cognition.inference;
            get_to(*inf, "backend", i.backend);
            get_to(*inf, "url", i.url);
            get_to(*inf, "model", i.model);
            get_to(*inf, "keep_alive", i.keep_alive);
            get_to(*inf, "slots", i.slots);
            get_to(*inf, "max_output_tokens", i.max_output_tokens);
            get_to(*inf, "context_tokens", i.context_tokens);
            get_to(*inf, "temperature", i.temperature);
            get_to(*inf, "timeout_ms", i.timeout_ms);
            get_to(*inf, "max_retries", i.max_retries);
            get_to(*inf, "native_lib_dir", i.native_lib_dir);
            get_to(*inf, "native_chat_format", i.native_chat_format);
            get_to(*inf, "native_grammar_top_k", i.native_grammar_top_k);
        }
    }
    if (auto l = j.find("life"); l != j.end()) {
        get_to(*l, "days_per_year", c.life.days_per_year);
        get_to(*l, "fertility", c.life.fertility);
        get_to(*l, "household_cap", c.life.household_cap);
    }
    if (auto m = j.find("motivation"); m != j.end()) {
        auto& mc = c.motivation;
        get_to(*m, "relax_rate", mc.relax_rate);
        get_to(*m, "salience_rate", mc.salience_rate);
        get_to(*m, "social_rate", mc.social_rate);
        get_to(*m, "upbringing_rate", mc.upbringing_rate);
        get_to(*m, "max_daily_change", mc.max_daily_change);
        get_to(*m, "body_weight", mc.body_weight);
        get_to(*m, "min_weight", mc.min_weight);
        get_to(*m, "max_weight", mc.max_weight);
        get_to(*m, "history_days", mc.history_days);
        if (auto b = m->find("initial_bias"); b != m->end())
            for (auto it = b->begin(); it != b->end(); ++it) {
                auto d = parse_drive(it.key());
                if (!d) throw std::invalid_argument("unknown drive in motivation.initial_bias: " + it.key());
                mc.initial_bias[idx(*d)] = it.value().get<float>();
            }
    }
    if (auto g = j.find("genetics"); g != j.end()) get_to(*g, "mutation", c.genetics.mutation);
    if (auto b = j.find("brain"); b != j.end()) {
        auto& bc = c.brain;
        get_to(*b, "enabled", bc.enabled);
        get_to(*b, "learning", bc.learning);
        get_to(*b, "hidden", bc.hidden);
        get_to(*b, "influence", bc.influence);
        get_to(*b, "half_life_hours", bc.half_life_hours);
        get_to(*b, "average_reward", bc.average_reward);
        get_to(*b, "max_target", bc.max_target);
        get_to(*b, "survival_reward_only", bc.survival_reward_only);
        get_to(*b, "vicarious", bc.vicarious);
        get_to(*b, "teaching", bc.teaching);
        get_to(*b, "action_heads", bc.action_heads);
        get_to(*b, "replay", bc.replay);
        get_to(*b, "init_scale", bc.init_scale);
        get_to(*b, "td_clip", bc.td_clip);
        get_to(*b, "weight_clip", bc.weight_clip);
        get_to(*b, "homeostatic", bc.homeostatic);
        get_to(*b, "history_days", bc.history_days);
    }
    if (auto p = j.find("psyche"); p != j.end()) {
        auto& pc = c.psyche;
        get_to(*p, "enabled", pc.enabled);
        get_to(*p, "world_model", pc.world_model);
        get_to(*p, "curiosity", pc.curiosity);
        get_to(*p, "metacognition", pc.metacognition);
        get_to(*p, "self_model", pc.self_model);
        get_to(*p, "theory_of_mind", pc.theory_of_mind);
        get_to(*p, "hypotheses", pc.hypotheses);
        get_to(*p, "imagination", pc.imagination);
        get_to(*p, "goals", pc.goals);
        get_to(*p, "workspace", pc.workspace);
        get_to(*p, "reflection", pc.reflection);
        get_to(*p, "learning_rate", pc.learning_rate);
        get_to(*p, "curiosity_gain", pc.curiosity_gain);
        get_to(*p, "bias_scale", pc.bias_scale);
        get_to(*p, "belief_weight", pc.belief_weight);
        get_to(*p, "min_experiences", pc.min_experiences);
        get_to(*p, "reflections_per_day", pc.reflections_per_day);
        get_to(*p, "reflection_max_tokens", pc.reflection_max_tokens);
        get_to(*p, "reflection_temperature", pc.reflection_temperature);
        get_to(*p, "reflection_model", pc.reflection_model);
        get_to(*p, "reflection_prompt", pc.reflection_prompt);
        get_to(*p, "aversive_days", pc.aversive_days);
        get_to(*p, "aversive_stop_fraction", pc.aversive_stop_fraction);
    }
    if (auto s = j.find("simulation"); s != j.end()) {
        get_to(*s, "duration_days", c.simulation.duration_days);
        get_to(*s, "autosave_every_days", c.simulation.autosave_every_days);
        get_to(*s, "ticks_per_second", c.simulation.ticks_per_second);
    }
    if (auto o = j.find("output_dir"); o != j.end()) c.output_dir = o->get<std::string>();
    else c.output_dir = std::filesystem::path("runs") / c.name;

    if (c.population.size < 1) throw std::invalid_argument("population must be >= 1");
    if (c.world.width < 16 || c.world.height < 16 || c.world.width > 4096 || c.world.height > 4096)
        throw std::invalid_argument("world size must be within [16, 4096]");
    if (c.cognition.inference.slots < 1) throw std::invalid_argument("inference.slots must be >= 1");
    if (const auto& b = c.cognition.inference.backend; b != "ollama" && b != "llama-server" && b != "native" && b != "mock")
        throw std::invalid_argument("inference.backend must be ollama, llama-server, native or mock");
    if (c.cognition.utility.strategy_weight < 0.0f || c.cognition.utility.strategy_weight > 10.0f)
        throw std::invalid_argument("cognition.utility.strategy_weight must be within [0, 10]");
    if (c.cognition.utility.noise < 0.0f || c.cognition.utility.noise > 10.0f)
        throw std::invalid_argument("cognition.utility.noise must be within [0, 10]");
    if (c.world.law_change_day < 0) throw std::invalid_argument("world.law_change_day must be >= 0");
    if (c.world.law_change_day > 0 && !parse_resource(c.world.law_change_resource))
        throw std::invalid_argument("world.law_change_resource must name a resource when world.law_change_day is set");
    if (c.life.days_per_year < 0.05f || c.life.days_per_year > 365.0f) throw std::invalid_argument("life.days_per_year must be within [0.05, 365]");
    if (c.life.fertility < 0.0f || c.life.fertility > 1.0f) throw std::invalid_argument("life.fertility must be within [0, 1]");
    if (c.life.household_cap < 2) throw std::invalid_argument("life.household_cap must be >= 2");
    const auto& mc = c.motivation;
    if (mc.min_weight <= 0.0f || mc.max_weight < mc.min_weight || mc.max_weight > 4.0f)
        throw std::invalid_argument("motivation weights must satisfy 0 < min_weight <= max_weight <= 4");
    if (mc.max_daily_change < 0.0f || mc.max_daily_change > 0.5f) throw std::invalid_argument("motivation.max_daily_change must be within [0, 0.5]");
    if (mc.body_weight < 0.0f || mc.body_weight > 20.0f) throw std::invalid_argument("motivation.body_weight must be within [0, 20]");
    if (mc.history_days < 0 || mc.history_days > 3650) throw std::invalid_argument("motivation.history_days must be within [0, 3650]");
    if (c.genetics.mutation < 0.0f || c.genetics.mutation > 1.0f) throw std::invalid_argument("genetics.mutation must be within [0, 1]");
    const auto& bc = c.brain;
    if (bc.hidden < 1 || bc.hidden > 4096) throw std::invalid_argument("brain.hidden must be within [1, 4096]");
    if (bc.replay < 0 || bc.replay > 64) throw std::invalid_argument("brain.replay must be within [0, 64]");
    if (bc.half_life_hours < 0.0f || bc.half_life_hours > 24.0f * 365.0f) throw std::invalid_argument("brain.half_life_hours must be within [0, 8760]");
    if (bc.vicarious < 0.0f || bc.vicarious > 10.0f || bc.teaching < 0.0f || bc.teaching > 10.0f)
        throw std::invalid_argument("brain.vicarious and brain.teaching must be within [0, 10]");
    if (bc.history_days < 0 || bc.history_days > 3650) throw std::invalid_argument("brain.history_days must be within [0, 3650]");
    const auto& pc = c.psyche;
    if (pc.learning_rate < 0.0f || pc.learning_rate > 1.0f) throw std::invalid_argument("psyche.learning_rate must be within [0, 1]");
    if (pc.bias_scale < 0.0f || pc.bias_scale > 2.0f) throw std::invalid_argument("psyche.bias_scale must be within [0, 2]");
    if (pc.min_experiences < 1 || pc.min_experiences > 100) throw std::invalid_argument("psyche.min_experiences must be within [1, 100]");
    if (pc.reflections_per_day < 0 || pc.reflections_per_day > 10000) throw std::invalid_argument("psyche.reflections_per_day must be within [0, 10000]");
    if (pc.reflection_max_tokens < 32 || pc.reflection_max_tokens > 2048) throw std::invalid_argument("psyche.reflection_max_tokens must be within [32, 2048]");
    if (pc.aversive_stop_fraction < 0.0f || pc.aversive_stop_fraction > 1.0f) throw std::invalid_argument("psyche.aversive_stop_fraction must be within [0, 1]");
    if (pc.belief_weight < 0.0f || pc.belief_weight > 5.0f) throw std::invalid_argument("psyche.belief_weight must be within [0, 5]");
    if (pc.reflection_prompt != "facts" && pc.reflection_prompt != "phrased") throw std::invalid_argument("psyche.reflection_prompt must be \"facts\" or \"phrased\"");
    // A modern village has weather unless its file turns it off (DECISIONS 2026-12-06).
    c.weather.enabled = c.world.scenario == "modern_village";
    if (auto wt = j.find("weather"); wt != j.end()) {
        auto& w = c.weather;
        get_to(*wt, "enabled", w.enabled);
        get_to(*wt, "season_days", w.season_days);
        get_to(*wt, "mean_c", w.mean_c);
        get_to(*wt, "season_c", w.season_c);
        get_to(*wt, "day_c", w.day_c);
        get_to(*wt, "wetness", w.wetness);
        get_to(*wt, "persistence", w.persistence);
        get_to(*wt, "chill_per_hour", w.chill_per_hour);
        if (w.season_days < 1 || w.season_days > 100000) throw std::invalid_argument("weather.season_days must be within [1, 100000]");
        if (w.mean_c < -40.0f || w.mean_c > 45.0f) throw std::invalid_argument("weather.mean_c must be within [-40, 45]");
        if (w.season_c < 0.0f || w.season_c > 40.0f) throw std::invalid_argument("weather.season_c must be within [0, 40]");
        if (w.day_c < 0.0f || w.day_c > 25.0f) throw std::invalid_argument("weather.day_c must be within [0, 25]");
        for (float v : {w.wetness, w.persistence, w.chill_per_hour})
            if (v < 0.0f || v > 1.0f) throw std::invalid_argument("weather.wetness, persistence and chill_per_hour must be within [0, 1]");
    }
    if (auto md = j.find("modern"); md != j.end()) {
        auto& m = c.modern;
        get_to(*md, "start_treasury", m.start_treasury);
        get_to(*md, "tax_pct", m.tax_pct);
        get_to(*md, "benefit", m.benefit);
        get_to(*md, "first_election_years", m.first_election_years);
        get_to(*md, "term_years", m.term_years);
        get_to(*md, "campaign_years", m.campaign_years);
        get_to(*md, "law_vote_years", m.law_vote_years);
        get_to(*md, "food_price", m.food_price);
        get_to(*md, "water_price", m.water_price);
        get_to(*md, "wholesale_pct", m.wholesale_pct);
        get_to(*md, "wood_price", m.wood_price);
        get_to(*md, "stone_price", m.stone_price);
        get_to(*md, "brick_price", m.brick_price);
        get_to(*md, "material_import_pct", m.material_import_pct);
        get_to(*md, "material_markup_pct", m.material_markup_pct);
        get_to(*md, "production", m.production);
        get_to(*md, "housing", m.housing);
        get_to(*md, "rent_payback_days", m.rent_payback_days);
        get_to(*md, "evict_after_days", m.evict_after_days);
        get_to(*md, "pension", m.pension);
        get_to(*md, "mayor_salary", m.mayor_salary);
        get_to(*md, "utilities", m.utilities);
        get_to(*md, "fuel", m.fuel);
        get_to(*md, "transfer_per_capita", m.transfer_per_capita);
        get_to(*md, "disease", m.disease);
        get_to(*md, "disease_arrival", m.disease_arrival);
        get_to(*md, "disease_contact", m.disease_contact);
        get_to(*md, "disease_household", m.disease_household);
        get_to(*md, "disease_damage", m.disease_damage);
        get_to(*md, "disease_recovery", m.disease_recovery);
        get_to(*md, "disease_immunity_days", m.disease_immunity_days);
        get_to(*md, "conversion", m.conversion);
        get_to(*md, "faith_switch", m.faith_switch);
        get_to(*md, "culture_anchor", m.culture_anchor);
        get_to(*md, "partner_arrival", m.partner_arrival);
        get_to(*md, "departure", m.departure);
        get_to(*md, "infant_death", m.infant_death);
        get_to(*md, "start_money", m.start_money);
        get_to(*md, "rich_count", m.rich_count);
        get_to(*md, "rich_money", m.rich_money);
        get_to(*md, "price_rule", m.price_rule);
        get_to(*md, "markup_pct", m.markup_pct);
        get_to(*md, "plan_review_years", m.plan_review_years);
        get_to(*md, "plan_margin_pct", m.plan_margin_pct);
        get_to(*md, "informal_legal", m.informal_legal);
        get_to(*md, "informal_detection", m.informal_detection);
        get_to(*md, "informal_fine_days", m.informal_fine_days);
        get_to(*md, "innovation", m.innovation);
        get_to(*md, "learning_ratio", m.learning_ratio);
        get_to(*md, "invest_rate", m.invest_rate);
        get_to(*md, "invest_share", m.invest_share);
        get_to(*md, "invest_step", m.invest_step);
        get_to(*md, "invest_success_max", m.invest_success_max);
        get_to(*md, "diffusion", m.diffusion);
        get_to(*md, "corruption", m.corruption);
        get_to(*md, "graft_rate", m.graft_rate);
        get_to(*md, "graft_share", m.graft_share);
        get_to(*md, "audit", m.audit);
        get_to(*md, "whistle", m.whistle);
        get_to(*md, "public_after", m.public_after);
        get_to(*md, "commerce", m.commerce);
        get_to(*md, "clothes_price", m.clothes_price);
        get_to(*md, "household_price", m.household_price);
        get_to(*md, "regime", m.regime);
        if (m.regime == "modern_socialism") {
            m.public_markets = m.cooperatives = m.job_guarantee = m.tax_brackets = m.public_fund = m.social_housing = true;
            m.pay_band = 3.0f;
            m.inheritance_cap = 50000;
        }
        get_to(*md, "regime_locked", m.regime_locked);
        get_to(*md, "public_markets", m.public_markets);
        get_to(*md, "cooperatives", m.cooperatives);
        get_to(*md, "job_guarantee", m.job_guarantee);
        get_to(*md, "pay_band", m.pay_band);
        get_to(*md, "tax_brackets", m.tax_brackets);
        get_to(*md, "inheritance_cap", m.inheritance_cap);
        get_to(*md, "public_fund", m.public_fund);
        get_to(*md, "social_housing", m.social_housing);
        get_to(*md, "guarantee_wage", m.guarantee_wage);
        get_to(*md, "shop_wage", m.shop_wage);
        get_to(*md, "fund_tax_share", m.fund_tax_share);
        get_to(*md, "fund_return", m.fund_return);
        get_to(*md, "dividend_share", m.dividend_share);
        get_to(*md, "social_rent_pct", m.social_rent_pct);
        get_to(*md, "coop_reserve_pct", m.coop_reserve_pct);
    }
    const auto& mo = c.modern;
    if (mo.tax_pct < 0 || mo.tax_pct > 40) throw std::invalid_argument("modern.tax_pct must be within [0, 40]");
    if (mo.benefit < 0 || mo.benefit > 100) throw std::invalid_argument("modern.benefit must be within [0, 100]");
    if (mo.wholesale_pct < 1 || mo.wholesale_pct > 100) throw std::invalid_argument("modern.wholesale_pct must be within [1, 100]");
    if (mo.food_price < 1 || mo.water_price < 1) throw std::invalid_argument("modern prices must be at least 1");
    if (mo.wood_price < 1 || mo.stone_price < 1 || mo.brick_price < 1) throw std::invalid_argument("modern material prices must be at least 1");
    if (mo.material_import_pct < 100 || mo.material_import_pct > 1000) throw std::invalid_argument("modern.material_import_pct must be within [100, 1000]");
    if (mo.material_markup_pct < 0 || mo.material_markup_pct > 500) throw std::invalid_argument("modern.material_markup_pct must be within [0, 500]");
    if (mo.rent_payback_days < 1 || mo.rent_payback_days > 10000) throw std::invalid_argument("modern.rent_payback_days must be within [1, 10000]");
    if (mo.evict_after_days < 1 || mo.evict_after_days > 1000) throw std::invalid_argument("modern.evict_after_days must be within [1, 1000]");
    for (float p : {mo.disease_arrival, mo.disease_contact, mo.disease_household, mo.disease_recovery, mo.conversion, mo.faith_switch,
                    mo.culture_anchor, mo.partner_arrival, mo.infant_death, mo.departure})
        if (p < 0.0f || p > 1.0f) throw std::invalid_argument("modern disease, faith, culture and arrival rates must be within [0, 1]");
    if (mo.disease_damage < 0.0f || mo.disease_damage > 100.0f) throw std::invalid_argument("modern.disease_damage must be within [0, 100]");
    if (mo.disease_immunity_days < 0 || mo.disease_immunity_days > 250) throw std::invalid_argument("modern.disease_immunity_days must be within [0, 250]");
    if (mo.term_years <= 0.0f || mo.campaign_years <= 0.0f || mo.first_election_years <= 0.0f || mo.law_vote_years <= 0.0f)
        throw std::invalid_argument("modern times must be positive");
    if (c.world.scenario == "modern_village" && c.population.size < 1) throw std::invalid_argument("modern_village needs people");
    if (mo.start_money < -1 || mo.rich_money < 0) throw std::invalid_argument("modern start and rich money must not be negative");
    if (mo.rich_count < 0 || mo.rich_count > c.population.size) throw std::invalid_argument("modern.rich_count must be within [0, population]");
    if (mo.price_rule != "market" && mo.price_rule != "administered") throw std::invalid_argument("modern.price_rule must be \"market\" or \"administered\"");
    if (mo.markup_pct < 0 || mo.markup_pct > 1000) throw std::invalid_argument("modern.markup_pct must be within [0, 1000]");
    if (mo.clothes_price < 1 || mo.household_price < 1) throw std::invalid_argument("modern.clothes_price and household_price must be at least 1");
    if (mo.plan_review_years <= 0.0f) throw std::invalid_argument("modern.plan_review_years must be positive");
    if (mo.plan_margin_pct < -50 || mo.plan_margin_pct > 500) throw std::invalid_argument("modern.plan_margin_pct must be within [-50, 500]");
    if (mo.informal_detection < 0.0f || mo.informal_detection > 1.0f) throw std::invalid_argument("modern.informal_detection must be within [0, 1]");
    if (mo.informal_fine_days < 0 || mo.informal_fine_days > 1000) throw std::invalid_argument("modern.informal_fine_days must be within [0, 1000]");
    if (mo.learning_ratio <= 0.0f || mo.learning_ratio > 1.0f) throw std::invalid_argument("modern.learning_ratio must be within (0, 1]");
    for (float p : {mo.invest_rate, mo.invest_share, mo.invest_success_max, mo.diffusion})
        if (p < 0.0f || p > 1.0f) throw std::invalid_argument("modern investment and diffusion rates must be within [0, 1]");
    if (mo.invest_step < 0.0f || mo.invest_step > 1.0f) throw std::invalid_argument("modern.invest_step must be within [0, 1]");
    for (float p : {mo.graft_rate, mo.graft_share, mo.audit, mo.whistle})
        if (p < 0.0f || p > 1.0f) throw std::invalid_argument("modern corruption rates must be within [0, 1]");
    if (mo.public_after < 1 || mo.public_after > 10000) throw std::invalid_argument("modern.public_after must be within [1, 10000]");
    if (mo.regime != "market" && mo.regime != "modern_socialism") throw std::invalid_argument("modern.regime must be \"market\" or \"modern_socialism\"");
    if (mo.pay_band != 0.0f && (mo.pay_band < 1.0f || mo.pay_band > 10.0f)) throw std::invalid_argument("modern.pay_band must be 0 or within [1, 10]");
    if (mo.inheritance_cap < 0) throw std::invalid_argument("modern.inheritance_cap must not be negative");
    if (mo.guarantee_wage < 0 || mo.guarantee_wage > 200 || mo.shop_wage < 0 || mo.shop_wage > 1000) throw std::invalid_argument("modern guarantee and shop wages out of range");
    for (float p : {mo.fund_tax_share, mo.fund_return, mo.dividend_share})
        if (p < 0.0f || p > 1.0f) throw std::invalid_argument("modern fund shares and return must be within [0, 1]");
    if (mo.social_rent_pct < 0 || mo.social_rent_pct > 100 || mo.coop_reserve_pct < 0 || mo.coop_reserve_pct > 100)
        throw std::invalid_argument("modern social rent and cooperative reserve must be within [0, 100]");
    return c;
}

nlohmann::json config_to_json(const EngineConfig& c) {
    const auto& i = c.cognition.inference;
    nlohmann::json bias = nlohmann::json::object();
    for (std::size_t d = 0; d < kDriveCount; ++d)
        if (c.motivation.initial_bias[d] != 0.0f) bias[std::string(drive_name(static_cast<Drive>(d)))] = c.motivation.initial_bias[d];
    nlohmann::json out = {
        {"name", c.name},
        {"seed", c.simulation.seed},
        {"population", c.population.size},
        {"personality", c.population.similar_personalities ? "similar" : "diverse"},
        {"twins", c.population.twins},
        {"world",
         {{"scenario", c.world.scenario},
          {"width", c.world.width},
          {"height", c.world.height},
          {"initial_resources", level_name(c.world.resources)},
          {"unequal_distribution", c.world.unequal_distribution},
          {"houses_per_agent", c.world.houses_per_agent},
          {"law_change_day", c.world.law_change_day},
          {"law_change_resource", c.world.law_change_resource},
          {"street_plots", c.world.street_plots}}},
        {"communication",
         {{"mode", c.communication.limited ? "limited" : "free"},
          {"max_messages_per_day", c.communication.max_messages_per_day},
          {"hearing_radius", c.communication.hearing_radius}}},
        {"cognition",
         {{"mode", to_string(c.cognition.mode)},
          {"saturation", to_string(c.cognition.saturation)},
          {"max_queue", c.cognition.max_queue},
          {"max_decision_lag_ticks", c.cognition.max_decision_lag_ticks},
          {"memory_items", c.cognition.memory_items},
          {"persistent_memory", c.cognition.persistent_memory},
          {"prompt_inner", c.cognition.prompt_inner},
          {"prompt_social_hints", c.cognition.prompt_social_hints},
          {"prompt_format_line", c.cognition.prompt_format_line},
          {"utility",
           {{"sampling", to_string(c.cognition.utility.sampling)},
            {"strategy_weight", c.cognition.utility.strategy_weight},
            {"noise", c.cognition.utility.noise}}},
          {"inference",
           {{"backend", i.backend},
            {"url", i.url},
            {"model", i.model},
            {"keep_alive", i.keep_alive},
            {"slots", i.slots},
            {"max_output_tokens", i.max_output_tokens},
            {"context_tokens", i.context_tokens},
            {"temperature", i.temperature},
            {"timeout_ms", i.timeout_ms},
            {"max_retries", i.max_retries}}}}},
        {"life",
         {{"days_per_year", c.life.days_per_year},
          {"fertility", c.life.fertility},
          {"household_cap", c.life.household_cap}}},
        {"motivation",
         {{"relax_rate", c.motivation.relax_rate},
          {"salience_rate", c.motivation.salience_rate},
          {"social_rate", c.motivation.social_rate},
          {"upbringing_rate", c.motivation.upbringing_rate},
          {"max_daily_change", c.motivation.max_daily_change},
          {"body_weight", c.motivation.body_weight},
          {"min_weight", c.motivation.min_weight},
          {"max_weight", c.motivation.max_weight},
          {"history_days", c.motivation.history_days},
          {"initial_bias", bias}}},
        {"genetics", {{"mutation", c.genetics.mutation}}},
        {"brain",
         {{"enabled", c.brain.enabled},
          {"learning", c.brain.learning},
          {"hidden", c.brain.hidden},
          {"influence", c.brain.influence},
          {"half_life_hours", c.brain.half_life_hours},
          {"average_reward", c.brain.average_reward},
          {"max_target", c.brain.max_target},
          {"survival_reward_only", c.brain.survival_reward_only},
          {"vicarious", c.brain.vicarious},
          {"teaching", c.brain.teaching},
          {"action_heads", c.brain.action_heads},
          {"replay", c.brain.replay},
          {"init_scale", c.brain.init_scale},
          {"td_clip", c.brain.td_clip},
          {"weight_clip", c.brain.weight_clip},
          {"homeostatic", c.brain.homeostatic},
          {"history_days", c.brain.history_days}}},
        {"psyche",
         {{"enabled", c.psyche.enabled},
          {"world_model", c.psyche.world_model},
          {"curiosity", c.psyche.curiosity},
          {"metacognition", c.psyche.metacognition},
          {"self_model", c.psyche.self_model},
          {"theory_of_mind", c.psyche.theory_of_mind},
          {"hypotheses", c.psyche.hypotheses},
          {"imagination", c.psyche.imagination},
          {"goals", c.psyche.goals},
          {"workspace", c.psyche.workspace},
          {"reflection", c.psyche.reflection},
          {"learning_rate", c.psyche.learning_rate},
          {"curiosity_gain", c.psyche.curiosity_gain},
          {"bias_scale", c.psyche.bias_scale},
          {"belief_weight", c.psyche.belief_weight},
          {"min_experiences", c.psyche.min_experiences},
          {"reflections_per_day", c.psyche.reflections_per_day},
          {"reflection_max_tokens", c.psyche.reflection_max_tokens},
          {"reflection_temperature", c.psyche.reflection_temperature},
          {"reflection_model", c.psyche.reflection_model},
          {"reflection_prompt", c.psyche.reflection_prompt},
          {"aversive_days", c.psyche.aversive_days},
          {"aversive_stop_fraction", c.psyche.aversive_stop_fraction}}},
        {"simulation",
         {{"duration_days", c.simulation.duration_days},
          {"autosave_every_days", c.simulation.autosave_every_days},
          {"ticks_per_second", c.simulation.ticks_per_second}}},
        {"output_dir", c.output_dir.generic_string()},
    };
    if (i.backend == "native") {
        auto& inf = out["cognition"]["inference"];
        inf["native_lib_dir"] = i.native_lib_dir;
        inf["native_chat_format"] = i.native_chat_format;
        inf["native_grammar_top_k"] = i.native_grammar_top_k;
    }
    if (c.weather.enabled || c.world.scenario == "modern_village") {
        const auto& w = c.weather;
        out["weather"] = {{"enabled", w.enabled}, {"season_days", w.season_days}, {"mean_c", w.mean_c}, {"season_c", w.season_c},
                          {"day_c", w.day_c}, {"wetness", w.wetness}, {"persistence", w.persistence},
                          {"chill_per_hour", w.chill_per_hour}};
    }
    if (c.world.scenario == "modern_village") {
        const auto& m = c.modern;
        out["modern"] = {{"start_treasury", m.start_treasury}, {"tax_pct", m.tax_pct}, {"benefit", m.benefit},
                         {"first_election_years", m.first_election_years}, {"term_years", m.term_years},
                         {"campaign_years", m.campaign_years}, {"law_vote_years", m.law_vote_years},
                         {"food_price", m.food_price}, {"water_price", m.water_price}, {"wholesale_pct", m.wholesale_pct},
                         {"wood_price", m.wood_price}, {"stone_price", m.stone_price}, {"brick_price", m.brick_price},
                         {"material_import_pct", m.material_import_pct}, {"material_markup_pct", m.material_markup_pct},
                         {"production", m.production}, {"housing", m.housing}, {"rent_payback_days", m.rent_payback_days},
                         {"evict_after_days", m.evict_after_days}, {"pension", m.pension}, {"mayor_salary", m.mayor_salary}, {"utilities", m.utilities},
                         {"fuel", m.fuel}, {"transfer_per_capita", m.transfer_per_capita}, {"disease", m.disease},
                         {"disease_arrival", m.disease_arrival}, {"disease_contact", m.disease_contact},
                         {"disease_household", m.disease_household}, {"disease_damage", m.disease_damage},
                         {"disease_recovery", m.disease_recovery}, {"disease_immunity_days", m.disease_immunity_days},
                         {"conversion", m.conversion}, {"faith_switch", m.faith_switch},
                         {"culture_anchor", m.culture_anchor}, {"partner_arrival", m.partner_arrival}, {"departure", m.departure}, {"infant_death", m.infant_death},
                         {"start_money", m.start_money}, {"rich_count", m.rich_count}, {"rich_money", m.rich_money},
                         {"price_rule", m.price_rule}, {"markup_pct", m.markup_pct}, {"plan_review_years", m.plan_review_years},
                         {"plan_margin_pct", m.plan_margin_pct}, {"informal_legal", m.informal_legal},
                         {"informal_detection", m.informal_detection}, {"informal_fine_days", m.informal_fine_days},
                         {"innovation", m.innovation}, {"learning_ratio", m.learning_ratio}, {"invest_rate", m.invest_rate},
                         {"invest_share", m.invest_share}, {"invest_step", m.invest_step},
                         {"invest_success_max", m.invest_success_max}, {"diffusion", m.diffusion},
                         {"corruption", m.corruption}, {"graft_rate", m.graft_rate}, {"graft_share", m.graft_share},
                         {"audit", m.audit}, {"whistle", m.whistle}, {"public_after", m.public_after},
                         {"commerce", m.commerce}, {"clothes_price", m.clothes_price}, {"household_price", m.household_price},
                         {"regime", m.regime}, {"regime_locked", m.regime_locked}, {"public_markets", m.public_markets},
                         {"cooperatives", m.cooperatives}, {"job_guarantee", m.job_guarantee}, {"pay_band", m.pay_band},
                         {"tax_brackets", m.tax_brackets}, {"inheritance_cap", m.inheritance_cap}, {"public_fund", m.public_fund},
                         {"social_housing", m.social_housing}, {"guarantee_wage", m.guarantee_wage}, {"shop_wage", m.shop_wage},
                         {"fund_tax_share", m.fund_tax_share}, {"fund_return", m.fund_return}, {"dividend_share", m.dividend_share},
                         {"social_rent_pct", m.social_rent_pct}, {"coop_reserve_pct", m.coop_reserve_pct}};
    }
    return out;
}

EngineConfig load_config(const std::filesystem::path& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open config: " + path.string());
    return config_from_json(nlohmann::json::parse(f, nullptr, true, true));
}

}  // namespace ase
