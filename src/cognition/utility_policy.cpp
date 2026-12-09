#include "cognition/utility_policy.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "actions/actions.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"

namespace ase {

namespace {

const SeenPlace* nearest_place(const AgentObservation& o, PlaceKind k, Resource r = Resource::Count) {
    const SeenPlace* best = nullptr;
    for (const auto& p : o.places)
        if (p.kind == k && (r == Resource::Count || p.resource == r) && (!best || p.distance < best->distance)) best = &p;
    return best;
}

float need_value(const AgentObservation& o, Resource r) {
    switch (r) {
        case Resource::Food: return o.needs.hunger / 100.0f + (o.inventory[idx(r)] == 0 ? 0.3f : 0.0f);
        case Resource::Water: return o.needs.thirst / 100.0f + (o.inventory[idx(r)] == 0 ? 0.3f : 0.0f);
        case Resource::Wood: case Resource::Stone: {
            if (o.homeless) return 0.5f;
            const bool site_needs = std::any_of(o.sites.begin(), o.sites.end(), [r](const SeenSite& s) {
                return (r == Resource::Wood ? s.need_wood : s.need_stone) > 0;
            });
            if (site_needs) return 0.45f;
            return o.household >= o.household_cap - 2 ? 0.35f : 0.15f;
        }
        case Resource::Fiber: return 0.05f;
        default: return 0.0f;
    }
}

// Bread and meals stand in for food and water from the market when they cost no more; clothes and household goods are
// bought with money above the living reserve, more by the outgoing and the less careful.
void good_options(const AgentObservation& o, std::vector<Option>& out) {
    constexpr float kHungry = 40.0f;
    const auto& v = o.modern;
    const auto& n = o.needs;
    auto at = [](Good g) { return static_cast<std::size_t>(g); };
    auto on_offer = [&](Good g) {
        const int d = v.seller_distance[at(g)], price = v.price[at(g)];
        return d >= 0 && d <= kServiceReach && price > 0 && v.spendable >= price;
    };
    auto add = [&](float score, Good g, int amount) {
        Decision d;
        d.action = ActionType::Buy;
        d.item = good_item(g);
        d.amount = static_cast<std::uint16_t>(amount);
        d.source = DecisionSource::Utility;
        out.push_back({score, std::move(d)});
    };
    const int food = o.inventory[idx(Resource::Food)];
    const float nothing_to_eat = food == 0 && v.bread == 0 ? 0.25f : 0.0f;
    const bool hungry = n.hunger > kHungry, thirsty = n.thirst > kHungry;
    if (hungry && on_offer(Good::Bread) && v.price[at(Good::Bread)] <= v.food_price && v.bread < kBreadCarry && food + v.bread < 4) {
        const auto afford = static_cast<int>(std::min<std::int64_t>(kBreadCarry - v.bread, v.spendable / v.price[at(Good::Bread)]));
        // Just above the market's food option, which it replaces.
        add(0.27f + 1.1f * n.hunger / 100.0f + nothing_to_eat, Good::Bread, afford);
    }
    if (hungry && thirsty && on_offer(Good::Meal) && v.price[at(Good::Meal)] <= 1.7 * v.food_price + v.water_price)
        add(0.25f + 1.1f * std::max(n.hunger, n.thirst) / 100.0f + nothing_to_eat, Good::Meal, 1);
    if (o.stage != LifeStage::Adult && o.stage != LifeStage::Elder) return;
    const auto& p = o.personality;
    const float propensity = 0.2f + 0.4f * p.get(Trait::Extraversion) + 0.2f * (1.0f - p.get(Trait::Conscientiousness));
    for (Good g : {Good::Clothes, Good::Household}) {
        const int price = v.price[at(g)];
        if (!on_offer(g) || v.spare_money < price) continue;
        const int condition = g == Good::Clothes ? v.clothes : v.household;
        const float means = std::min(1.0f, static_cast<float>(v.spare_money) / static_cast<float>(4 * price));
        const float score = propensity * means * (1.0f - static_cast<float>(condition) / 100.0f);
        if (score > 0.0f) add(score, g, 1);
    }
}

}  // namespace

float motive_bias(const DriveArray& weights, ActionType a) {
    const auto& e = expected_reward(a);
    float b = 0.0f;
    for (std::size_t d = 0; d < kDriveCount; ++d) b += (weights[d] - kMeanWeight) * e.v[d];
    return b;
}

bool needs_deliberation(const AgentObservation& o, Tick last_llm_tick, int reflect_every_ticks) {
    switch (o.trigger) {
        case Trigger::Proposal: case Trigger::Stranger: case Trigger::Failure: case Trigger::NewInfo:
            return true;
        case Trigger::Critical:
            return o.inventory[idx(Resource::Food)] == 0 && o.inventory[idx(Resource::Water)] == 0;
        default:
            return o.tick >= last_llm_tick + static_cast<Tick>(reflect_every_ticks);
    }
}

std::vector<Option> instinct_options(const AgentObservation& o) {
    const auto& p = o.personality;
    const auto& n = o.needs;
    const auto& inv = o.inventory;
    float extra = p.get(Trait::Extraversion), agree = p.get(Trait::Agreeableness), curious = p.get(Trait::Curiosity);
    float ambition = p.get(Trait::Ambition), empathy = p.get(Trait::Empathy);

    std::vector<Option> cands;
    auto add = [&](float score, Decision d) {
        d.source = DecisionSource::Utility;
        cands.push_back({score, std::move(d)});
    };
    auto best_agent = [&](bool prefer_friend) -> const SeenAgent* {
        const SeenAgent* best = nullptr;
        float bs = -1e9f;
        for (const auto& a : o.agents) {
            if (a.asleep) continue;
            float s = prefer_friend ? a.affinity + a.trust : (a.known ? a.affinity : 0.2f * curious) - 0.02f * a.distance;
            if (s > bs) { bs = s; best = &a; }
        }
        return best;
    };

    for (ActionType t : affordances(o)) {
        Decision d;
        d.action = t;
        switch (t) {
            case ActionType::Eat:
                add(n.hunger / 100.0f * 1.3f, d);
                break;
            case ActionType::Drink:
                add(n.thirst / 100.0f * 1.35f, d);
                break;
            case ActionType::Gather:
                for (Resource r : o.gatherable) {
                    Decision g = d;
                    g.resource = r;
                    const int enough = r == Resource::Wood || r == Resource::Stone ? 14 : 6;
                    float carry_penalty = inv[idx(r)] >= enough ? 0.35f : 0.0f;
                    add(need_value(o, r) * 0.9f + 0.15f * p.get(Trait::Conscientiousness) - carry_penalty, g);
                }
                break;
            case ActionType::Take:
                for (Resource r : {Resource::Food, Resource::Water, Resource::Wood, Resource::Stone}) {
                    if (o.storehouse[idx(r)] == 0) continue;
                    Decision g = d;
                    g.resource = r;
                    g.amount = static_cast<std::uint16_t>(r == Resource::Food || r == Resource::Water ? 2 : 4);
                    add(need_value(o, r) * (0.95f - 0.3f * agree) - (inv[idx(r)] >= 3 ? 0.5f : 0.0f), g);
                }
                break;
            case ActionType::Deposit:
                for (std::size_t r = 0; r < kResourceCount; ++r) {
                    if (inv[r] < 6) continue;
                    Decision g = d;
                    g.resource = static_cast<Resource>(r);
                    g.amount = static_cast<std::uint16_t>(inv[r] - 3);
                    add(0.25f + 0.3f * agree, g);
                }
                break;
            case ActionType::Sleep:
                add(n.fatigue / 100.0f * 1.1f + (o.night ? 0.45f : -0.2f), d);
                break;
            case ActionType::Rest:
                add(n.fatigue / 100.0f * 0.5f, d);
                break;
            case ActionType::Talk:
                if (const auto* a = best_agent(false)) {
                    d.target = a->id;
                    add(n.loneliness / 100.0f * (0.5f + extra) + (a->known ? 0.0f : 0.1f * curious), d);
                }
                break;
            case ActionType::ShareInfo:
                if (const auto* a = best_agent(true); a && a->known && a->affinity > 0.1f) {
                    d.target = a->id;
                    add(0.15f + 0.25f * agree * empathy + 0.1f * a->affinity, d);
                }
                break;
            case ActionType::AcceptTrade: case ActionType::RejectTrade: {
                if (!o.pending) break;
                const auto& pp = *o.pending;
                const SeenAgent* from = nullptr;
                for (const auto& a : o.agents)
                    if (a.id == pp.from) from = &a;
                float trust = from ? from->trust : 0.0f;
                bool can_pay = inv[idx(pp.request_resource)] >= pp.request_amount;
                float give_cost = need_value(o, pp.request_resource) * pp.request_amount;
                float gain = pp.kind == ProposalKind::Trade ? need_value(o, pp.offer_resource) * pp.offer_amount : (0.3f * empathy + 0.2f * agree + 0.3f * trust) * 3.0f;
                float accept = can_pay ? (gain - give_cost) / 3.0f + 0.3f * trust + 0.2f * agree : -1.0f;
                if (can_pay && pp.kind == ProposalKind::HelpRequest)
                    accept += o.motives[idx(Drive::Altruism)] - o.motives[idx(Drive::Wealth)];
                add(t == ActionType::AcceptTrade ? 0.6f + accept : 0.6f - accept, d);
                break;
            }
            case ActionType::ProposeTrade: {
                const SeenAgent* a = best_agent(true);
                if (!a) break;
                Resource want = n.hunger >= n.thirst ? Resource::Food : Resource::Water;
                Resource give = Resource::Count;
                for (std::size_t r = 0; r < kResourceCount; ++r)
                    if (static_cast<Resource>(r) != want && inv[r] >= 3 && (give == Resource::Count || inv[r] > inv[idx(give)]))
                        give = static_cast<Resource>(r);
                if (give == Resource::Count || inv[idx(want)] > 0) break;
                d.target = a->id;
                d.offer_resource = give;
                d.offer_amount = static_cast<std::uint16_t>(std::min<int>(3, inv[idx(give)]));
                d.request_resource = want;
                d.request_amount = 2;
                add(need_value(o, want) * 0.7f + 0.1f * ambition, d);
                break;
            }
            case ActionType::AskHelp: {
                const SeenAgent* a = best_agent(true);
                if (!a || !a->known || a->trust < 0.05f) break;
                Resource want = n.hunger >= n.thirst ? Resource::Food : Resource::Water;
                if (inv[idx(want)] > 0) break;
                d.target = a->id;
                d.resource = want;
                d.amount = 2;
                add(need_value(o, want) * 0.6f + 0.1f * a->trust, d);
                break;
            }
            case ActionType::Give: {
                const float altruism = o.motives[idx(Drive::Altruism)];
                for (Resource r : {Resource::Food, Resource::Water}) {
                    const bool needy_self = (r == Resource::Food ? n.hunger : n.thirst) >= 50.0f;
                    if (inv[idx(r)] < 3 || needy_self) continue;
                    for (const auto& a : o.agents) {
                        if (!a.known || a.asleep || !(r == Resource::Food ? a.looks_hungry : a.looks_thirsty)) continue;
                        Decision g = d;
                        g.target = a.id;
                        g.resource = r;
                        g.amount = 1;
                        add(0.6f * altruism + 0.2f * empathy + 0.1f * a.affinity - 0.3f * o.motives[idx(Drive::Wealth)], g);
                    }
                }
                break;
            }
            case ActionType::FormGroup: {
                int friends = static_cast<int>(std::count_if(o.agents.begin(), o.agents.end(), [](const SeenAgent& a) { return a.known && a.affinity > 0.25f; }));
                if (friends < 2) break;
                d.purpose = o.homeless ? GroupPurpose::Building : GroupPurpose::MutualAid;
                add(0.1f + 0.3f * extra * ambition, d);
                break;
            }
            case ActionType::JoinGroup:
                for (const auto& g : o.groups) {
                    if (g.mine) continue;
                    float aff = 0.0f;
                    for (const auto& a : o.agents)
                        if (std::find(a.groups.begin(), a.groups.end(), g.id) != a.groups.end()) aff = std::max(aff, a.affinity);
                    Decision j = d;
                    j.group = g.id;
                    add(0.1f + 0.4f * aff * (0.5f + agree), j);
                }
                break;
            case ActionType::LeaveGroup:
                break;
            case ActionType::Build: {
                const float consc = p.get(Trait::Conscientiousness);
                const SeenSite* site = nullptr;
                for (const auto& st : o.sites)
                    if (st.workable && (!site || st.distance < site->distance)) site = &st;
                if (site) {
                    Decision b = d;
                    b.build_kind = site->kind;
                    b.has_place = true;
                    b.place = site->pos;
                    const BuildingRow& row = row_of(site->kind);
                    const float own = row.family == Family::Housing && row.flats < 2 && o.homeless ? 0.4f : 0.0f;
                    add(0.45f + 0.3f * consc + 0.2f * agree + own - 0.01f * static_cast<float>(site->distance), b);
                }
                auto started = [&](BuildingKind k) {
                    return std::any_of(o.sites.begin(), o.sites.end(), [k](const SeenSite& st) { return st.kind == k; });
                };
                auto start = [&](BuildingKind k, float score) {
                    Decision b = d;
                    b.build_kind = k;
                    add(score, b);
                };
                auto lay_out = [&](BuildingKind k, float score) {
                    if (!started(k)) start(k, score);
                };
                if (o.modern.on) {
                    // Someone else's site, stalled or not, does not hold back a home: the world allows one own home site
                    // per person and one fundable block at a time.
                    const bool crowded = !o.homeless && o.modern.crowded;
                    const auto& can = o.modern.can_build_home;
                    const auto block = static_cast<std::size_t>(std::ranges::find(kHomeKinds, BuildingKind::Apartment) - kHomeKinds.begin());
                    bool can_home = false;
                    for (std::size_t i = 0; i < can.size(); ++i) can_home = can_home || (i != block && can[i]);
                    if (can_home && o.homeless) start(o.modern.home_choice, 0.9f);
                    else if (can_home && crowded) start(o.modern.home_choice, 0.3f + 0.3f * ambition);
                    if (can[block]) start(BuildingKind::Apartment, 0.3f + 0.4f * ambition);
                } else {
                    const bool crowded = !o.homeless && o.household >= o.household_cap - 2 && o.grown_at_home > 0;
                    if (o.homeless) lay_out(BuildingKind::House, 0.9f);
                    else if (crowded) lay_out(BuildingKind::House, 0.3f + 0.3f * ambition);
                }
                if (!o.storehouse_known && inv[idx(Resource::Wood)] >= 8) lay_out(BuildingKind::Storehouse, 0.2f + 0.3f * ambition);
                if (!o.water_reachable && inv[idx(Resource::Stone)] >= 6) lay_out(BuildingKind::Well, 0.45f);
                if (o.modern.on)
                    for (std::size_t i = 0; i < kProductionKinds.size(); ++i) {
                        const std::size_t m = static_cast<std::size_t>(row_of(kProductionKinds[i]).recipe.out);
                        const int price = o.modern.material_price[m], base = o.modern.material_base[m];
                        if (!o.modern.can_open[i] || o.modern.sites_started[i] > 0 || static_cast<std::int64_t>(price) * 100 <= static_cast<std::int64_t>(base) * 115) continue;
                        const float score = 0.15f + 0.35f * ambition + 0.2f * p.get(Trait::Openness) +
                                            0.3f * (static_cast<float>(price) / static_cast<float>(base) - 1.15f);
                        lay_out(kProductionKinds[i], score / static_cast<float>(1 + o.modern.open_count[i]));
                    }
                if (o.modern.on)
                    for (BuildingKind k : kCommerceKinds) {
                        const std::size_t i = *enterprise_index(k);
                        if (!o.modern.can_open[i] || o.modern.sites_started[i] > 0) continue;
                        const auto g = static_cast<std::size_t>(service_good(k));
                        const float unmet = o.modern.service_distance[g] < 0 ? 1.0f : std::min(1.0f, o.modern.service_load[g] - 1.0f + 0.5f);
                        lay_out(k, (0.10f + 0.35f * ambition + 0.20f * extra + 0.30f * unmet) / static_cast<float>(1 + o.modern.open_count[i]));
                    }
                break;
            }
            case ActionType::BuildRoad:
                if (o.road_here == kTrack && inv[idx(Resource::Stone)] >= 4) add(0.25f + 0.3f * p.get(Trait::Conscientiousness), d);
                break;
            case ActionType::Plant: {
                const bool lacks_food = std::find(o.gatherable.begin(), o.gatherable.end(), Resource::Food) == o.gatherable.end();
                const bool spare = inv[idx(Resource::Food)] >= 2 && n.hunger < 60.0f;
                add(0.05f + 0.25f * p.get(Trait::Conscientiousness) + (lacks_food ? 0.2f : 0.0f) - (spare ? 0.0f : 0.4f), d);
                break;
            }
            case ActionType::PairUp: {
                const SeenAgent* best = nullptr;
                for (const auto& a : o.agents)
                    if (a.can_pair && (!best || a.affinity > best->affinity)) best = &a;
                if (best) {
                    d.target = best->id;
                    add(0.35f + 0.4f * best->affinity + 0.3f * n.loneliness / 100.0f, d);
                }
                break;
            }
            case ActionType::Explore: {
                bool lacks_food = std::find(o.gatherable.begin(), o.gatherable.end(), Resource::Food) == o.gatherable.end();
                add(0.15f + 0.3f * curious + (lacks_food ? 0.35f : 0.0f), d);
                break;
            }
            case ActionType::MoveTo:
                if (o.night && o.home_known && !o.homeless) {
                    const SeenPlace* h = nearest_place(o, PlaceKind::Home);
                    if (h && h->distance > 1) {
                        d.has_place = true;
                        d.place = h->pos;
                        add(0.3f + n.safety / 100.0f, d);
                    }
                }
                break;
            case ActionType::Idle:
                add(0.05f, d);
                break;
            default:
                if (modern_action(t)) modern_options(o, t, cands);
                if (t == ActionType::Buy && o.modern.on) good_options(o, cands);
                break;
        }
    }

    return cands;
}

Decision utility_decide(const AgentObservation& o, Rng& rng, const UtilityChoiceConfig& cfg) {
    const float impulsive = o.personality.get(Trait::Impulsivity);
    auto cands = instinct_options(o);
    for (auto& c : cands) {
        const auto& st = o.strategy[static_cast<std::size_t>(c.decision.action)];
        if (st.tries >= 2) c.instinct += cfg.strategy_weight * std::clamp(st.value, -1.0f, 1.0f);
        c.instinct += motive_bias(o.motives, c.decision.action);
        c.instinct += cfg.noise * (rng.unit() - 0.5f) * (0.05f + 0.2f * impulsive);
    }
    if (cands.empty()) {
        Decision idle;
        idle.source = DecisionSource::Utility;
        return idle;
    }
    const auto best = std::max_element(cands.begin(), cands.end(), [](const Option& x, const Option& y) { return x.instinct < y.instinct; });
    if (cfg.sampling == UtilitySampling::Best) return best->decision;
    const float tau = std::max(0.005f, o.exploration);
    std::vector<double> p(cands.size());
    double total = 0.0;
    for (std::size_t i = 0; i < cands.size(); ++i) total += p[i] = std::exp(static_cast<double>((cands[i].instinct - best->instinct) / tau));
    double pick = static_cast<double>(rng.unit()) * total;
    for (std::size_t i = 0; i < cands.size(); ++i) {
        pick -= p[i];
        if (pick <= 0.0) return cands[i].decision;
    }
    return cands.back().decision;
}

}  // namespace ase
