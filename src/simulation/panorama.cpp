#include "simulation/panorama.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>

#include "modern/modern.hpp"

namespace ase {

namespace {

constexpr float kReligious = 0.5f;
constexpr float kGiniStep = 0.05f;
constexpr float kHealthStep = 5.0f;
constexpr float kHappinessStep = 0.05f;
constexpr float kLeanHigh = 0.6f, kLeanLow = 0.4f;

view::Spread spread_of(float gini) {
    if (gini < 0.25f) return view::Spread::Equal;
    if (gini < 0.40f) return view::Spread::Moderate;
    if (gini < 0.55f) return view::Spread::Concentrated;
    return view::Spread::Extreme;
}

view::Share share_of(std::uint32_t part, std::uint32_t whole) {
    if (part == 0 || whole == 0) return view::Share::None;
    if (part >= whole) return view::Share::All;
    const float f = static_cast<float>(part) / static_cast<float>(whole);
    if (f < 0.4f) return view::Share::Minority;
    if (f <= 0.6f) return view::Share::Divided;
    return view::Share::Majority;
}

view::Trend trend_of(float from, float to, float step) {
    if (to - from >= step) return view::Trend::Up;
    if (from - to >= step) return view::Trend::Down;
    return view::Trend::Flat;
}

view::Spreading spreading_of(std::uint32_t sick, std::uint32_t alive) {
    if (sick == 0 || alive == 0) return view::Spreading::None;
    if (sick * 5 >= alive * 2) return view::Spreading::Epidemic;
    if (sick >= 2 && sick * 5 >= alive) return view::Spreading::Outbreak;
    return view::Spreading::Isolated;
}

view::Lean lean_of(float v) {
    if (v >= kLeanHigh) return view::Lean::High;
    if (v <= kLeanLow) return view::Lean::Low;
    return view::Lean::Middle;
}

float gini_of(std::vector<double> v) {
    if (v.size() < 2) return 0;
    std::ranges::sort(v);
    double cum = 0, total = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        cum += static_cast<double>(i + 1) * v[i];
        total += v[i];
    }
    if (total <= 0) return 0;
    const double n = static_cast<double>(v.size());
    return static_cast<float>((2.0 * cum) / (n * total) - (n + 1.0) / n);
}

void wealth_readings(std::vector<double> w, view::Panorama& out) {
    out.holders = static_cast<std::uint32_t>(w.size());
    out.without = static_cast<std::uint32_t>(std::ranges::count_if(w, [](double v) { return v <= 0; }));
    out.gini = gini_of(w);
    out.spread = spread_of(out.gini);
    std::ranges::sort(w, std::greater<>());
    const double total = std::accumulate(w.begin(), w.end(), 0.0);
    if (w.empty() || total <= 0) return;
    out.top_count = static_cast<std::uint32_t>(std::max<std::size_t>(1, (w.size() + 9) / 10));
    out.top_share = static_cast<float>(std::accumulate(w.begin(), w.begin() + out.top_count, 0.0) / total);
    double cum = 0;
    for (const double v : w) {
        cum += v;
        ++out.half_count;
        if (cum * 2 >= total) break;
    }
}

int day_of_tick(std::uint64_t tick) { return static_cast<int>(tick / kTicksPerDay); }

}  // namespace

void build_panorama(const WorldState& s, view::Society& o, std::span<const SimEvent> housing) {
    const auto& p = s.pop;
    auto& out = o.panorama;
    const int bucket = std::max(1, static_cast<int>(std::lround(s.cfg.life.days_per_year)));
    const auto year_of = [bucket](int day) { return day / bucket; };
    out.days_per_year = s.cfg.life.days_per_year;
    out.year = year_of(s.world.clock.day());
    out.deaths = s.counters.deaths;
    out.old_age_deaths = s.counters.old_age_deaths;
    out.infant_deaths = s.counters.infant_deaths;

    const auto& m = s.modern;
    const bool modern = m.active();
    std::vector<double> wealth;
    double health = 0, religiosity = 0;
    for (AgentId a = 0; a < p.size(); ++a) {
        if (!p.alive[a]) continue;
        ++out.alive;
        const auto stage = p.stage(a);
        if (stage == LifeStage::Elder) ++out.elders;
        else if (stage == LifeStage::Adult) ++out.adults;
        else ++out.children;
        health += p.health[a];
        const auto& nd = p.needs[a];
        out.critical += nd.hunger >= 80 || nd.thirst >= 80 || nd.fatigue >= 80 || p.health[a] < 30;
        out.couples += p.partner[a] != kNoAgent && p.partner[a] > a;
        if (modern) {
            const auto& c = m.of(a);
            const float r = c.culture[static_cast<std::size_t>(CultureDim::Religiosity)];
            religiosity += r;
            out.religious += r >= kReligious;
            out.phones += (c.devices & device_bit(Item::Phone)) != 0;
            if (stage >= LifeStage::Adult) wealth.push_back(static_cast<double>(std::max<std::int64_t>(0, c.money)));
        } else {
            std::uint32_t w = 0;
            for (const auto v : p.inventory[a]) w += v;
            wealth.push_back(w);
        }
    }
    const double k = out.alive ? 1.0 / out.alive : 0.0;
    out.health = static_cast<float>(health * k);
    if (out.health < 40 || (out.alive && out.critical * 4 >= out.alive)) out.condition = view::Condition::Crisis;
    else if (out.health < 65 || out.critical > 0) out.condition = view::Condition::Strained;

    out.money = modern;
    wealth_readings(wealth, out);
    std::int64_t best = -1;
    for (AgentId a = 0; a < p.size(); ++a) {
        if (!p.alive[a]) continue;
        std::int64_t w = 0;
        if (modern) {
            if (p.stage(a) < LifeStage::Adult) continue;
            w = m.of(a).money;
        } else {
            for (const auto v : p.inventory[a]) w += v;
        }
        if (w > best && w > 0) {
            best = w;
            out.richest = static_cast<std::int32_t>(a);
        }
    }

    out.friendships = s.social.count_if_affinity(0.35f, 1.0f);
    out.hostilities = s.social.count_if_affinity(-1.0f, -0.25f);
    if (out.friendships + out.hostilities == 0) out.climate = view::Climate::Isolated;
    else if (out.hostilities > out.friendships) out.climate = view::Climate::Tense;
    else if (out.friendships >= 3 * out.hostilities) out.climate = view::Climate::Friendly;
    else out.climate = view::Climate::Mixed;

    out.group_count = static_cast<std::uint32_t>(o.groups.size());
    for (const auto& g : o.groups)
        if (g.members > out.largest_group_members) {
            out.largest_group_members = g.members;
            out.largest_group = g.name;
            out.largest_group_purpose = g.purpose;
        }

    const auto& t = o.town;
    if (t.on) {
        out.tax_pct = t.tax_pct;
        out.benefit = t.benefit;
        if (!t.market_open) out.regime = view::Regime::MarketClosed;
        else if (t.benefit > 0) out.regime = view::Regime::MarketWelfare;
        else if (t.tax_pct > 0) out.regime = view::Regime::MarketTaxed;
        else out.regime = view::Regime::FreeMarket;
        out.mayor = t.mayor;
        out.elections = static_cast<int>(t.elections.size());
        for (const auto& e : t.elections)
            if (e.winner >= 0 && e.winner == t.mayor) {
                ++out.mayor_terms;
                if (out.mayor_since_year < 0) out.mayor_since_year = year_of(e.day);
            } else {
                out.mayor_terms = 0;
                out.mayor_since_year = -1;
            }
        out.faith = true;
        out.religious_share = share_of(out.religious, out.alive);
        out.religiosity = static_cast<float>(religiosity * k);
        for (const auto& a : t.activity)
            if (a.name == "worship") out.worship = a.value;
        for (const auto& f : t.faiths)
            if (f.name != "none" && f.value > 0) out.faiths.push_back(f);
        std::ranges::stable_sort(out.faiths, [](const view::Score& x, const view::Score& y) { return x.value > y.value; });
        if (!out.faiths.empty()) {
            out.main_faith = out.faiths.front().name;
            out.main_faith_count = static_cast<std::uint32_t>(out.faiths.front().value);
            out.main_faith_share = share_of(out.main_faith_count, out.alive);
        }
        for (const auto& f : t.faiths)
            if (f.name == "none" && f.value > 0) out.faiths.push_back(f);
        out.disease = s.cfg.modern.disease;
        out.sick = static_cast<std::uint32_t>(t.sick);
        out.spreading = spreading_of(out.sick, out.alive);
        const auto& counted = s.modern.counters;
        out.cases = static_cast<std::int64_t>(counted.illnesses);
        out.illness_deaths = static_cast<std::int64_t>(counted.illness_deaths);
        out.treated = static_cast<std::int64_t>(counted.treated);
        out.conversions = static_cast<std::int64_t>(counted.conversions);
        out.work = true;
        if (!t.history.empty()) {
            out.employed = t.history.back().employed;
            out.working_age = t.history.back().adults;
        }
        out.education = t.education;
        for (const auto& c : t.culture)
            if (c.name != kCultureNames[static_cast<std::size_t>(CultureDim::Religiosity)]) {
                out.culture.push_back(c);
                out.culture_lean.push_back(lean_of(c.value));
            }
    }

    // A year starts where the previous one ended, so a one-day year still shows how it moved.
    for (const auto& d : o.history) {
        if (out.years.empty() || out.years.back().year != year_of(d.day)) {
            view::PanoramaYear e;
            e.year = year_of(d.day);
            e.first_day = d.day;
            const auto* prev = out.years.empty() ? nullptr : &out.years.back();
            e.health_from = prev ? prev->health_to : d.health;
            e.happiness_from = prev ? prev->happiness_to : d.happiness;
            out.years.push_back(std::move(e));
        }
        auto& e = out.years.back();
        if (out.years.size() > 1) e.alive_change = static_cast<int>(d.alive) - static_cast<int>(out.years[out.years.size() - 2].alive);
        e.last_day = d.day;
        e.births += d.births;
        e.deaths += d.deaths;
        e.alive = d.alive;
        e.health_to = d.health;
        e.happiness_to = d.happiness;
    }
    auto find_year = [&](int day) -> view::PanoramaYear* {
        const int y = year_of(day);
        for (auto& e : out.years)
            if (e.year == y) return &e;
        return nullptr;
    };
    float last_gini = t.history.empty() ? 0.0f : t.history.front().gini;
    for (const auto& d : t.history)
        if (auto* e = find_year(d.day)) {
            if (!e->money) e->gini_from = last_gini;
            e->money = true;
            e->gini_to = last_gini = d.gini;
            e->employed = d.employed;
            e->adults = d.adults;
            e->new_cases += d.new_cases;
            e->illness_deaths += d.illness_deaths;
            e->conversions += d.conversions;
            if (d.sick > e->peak_sick) {
                e->peak_sick = d.sick;
                e->peak = spreading_of(static_cast<std::uint32_t>(d.sick), e->alive ? e->alive : out.alive);
            }
        }
    for (const auto& el : t.elections)
        if (auto* e = find_year(el.day)) e->elections.push_back(el);
    for (const auto& l : t.laws)
        if (auto* e = find_year(l.day)) e->laws.push_back(l);
    for (const auto& g : o.groups)
        if (auto* e = find_year(day_of_tick(g.formed))) e->groups_formed.push_back(g);
    for (const auto& b : t.establishments) {
        if (auto* e = find_year(b.opened_day)) e->establishments_opened.push_back(b);
        if (b.closed_day >= 0)
            if (auto* e = find_year(b.closed_day)) e->establishments_closed.push_back(b);
    }
    auto id = [](AgentId a) { return a == kNoAgent ? -1 : static_cast<std::int32_t>(a); };
    for (const SimEvent& h : housing) {
        const int day = day_of_tick(h.tick);
        if (auto* e = find_year(day))
            (h.kind == EventKind::Evicted ? e->evictions : e->blocks_built).push_back({day, id(h.a), id(h.b), static_cast<std::int64_t>(h.extra)});
    }
    for (auto& e : out.years) {
        e.gini_trend = e.money ? trend_of(e.gini_from, e.gini_to, kGiniStep) : view::Trend::Flat;
        e.health_trend = trend_of(e.health_from, e.health_to, kHealthStep);
        e.happiness_trend = trend_of(e.happiness_from, e.happiness_to, kHappinessStep);
    }
    if (!out.years.empty() && out.years.back().year == out.year) {
        out.births_this_year = out.years.back().births;
        out.deaths_this_year = out.years.back().deaths;
    }
}

}  // namespace ase
