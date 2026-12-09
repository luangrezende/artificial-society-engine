#include "ase/population_query.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <numeric>

namespace ase::view {

namespace {

bool contains_nocase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > hay.size()) return false;
    const auto low = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        std::size_t k = 0;
        while (k < needle.size() && low(hay[i + k]) == low(needle[k])) ++k;
        if (k == needle.size()) return true;
    }
    return false;
}

bool critical(const PersonRow& r) {
    return r.hunger >= 80 || r.thirst >= 80 || r.fatigue >= 80 || r.health < 30;
}

}  // namespace

bool matches(const Census& c, const PersonRow& r, const PopulationFilter& f) {
    const bool alive = r.alive();
    if (!(f.vital & (alive ? PopulationFilter::Alive : PopulationFilter::Dead))) return false;
    if (!(f.stages & (1u << r.stage))) return false;
    if (f.generation >= 0 && r.generation != f.generation) return false;
    if (f.household >= 0 && (r.home != f.household || (f.flat >= 0 && r.flat != f.flat))) return false;
    if (f.group >= 0 && r.group != f.group) return false;
    if (f.action >= 0 && r.action != f.action) return false;
    if (f.source >= 0 && r.last_source != f.source) return false;
    if (f.critical && (!alive || !critical(r))) return false;
    if (f.pregnant && !(r.flags & PersonRow::Pregnant)) return false;
    if (f.region && (r.x < f.x0 || r.x > f.x1 || r.y < f.y0 || r.y > f.y1)) return false;
    if (!f.text.empty()) {
        if (f.text[0] == '#') {
            std::uint32_t id = 0;
            const auto* b = f.text.data() + 1;
            const auto* e = f.text.data() + f.text.size();
            if (std::from_chars(b, e, id).ec != std::errc{} || id != r.id) return false;
        } else if (!contains_nocase(c.name(r.id), f.text)) {
            return false;
        }
    }
    return true;
}

double column_value(const Census& c, const PersonRow& r, PersonColumn col) {
    (void)c;
    switch (col) {
        case PersonColumn::Age: return r.age;
        case PersonColumn::Generation: return r.generation;
        case PersonColumn::Vital: return r.alive() ? 1 : 0;
        case PersonColumn::Household: return r.home * 256.0 + r.flat;
        case PersonColumn::Group: return r.group;
        case PersonColumn::Activity: return r.action;
        case PersonColumn::Location: return static_cast<double>(r.y) * 65536.0 + r.x;
        case PersonColumn::Health: return r.health;
        case PersonColumn::Energy: return 100 - r.fatigue;
        case PersonColumn::Hunger: return r.hunger;
        case PersonColumn::Thirst: return r.thirst;
        case PersonColumn::Mood: return r.happiness;
        case PersonColumn::Stress: return r.stress;
        case PersonColumn::Wealth: return r.wealth;
        case PersonColumn::Skill: return r.best_skill;
        case PersonColumn::Ties: return r.ties;
        case PersonColumn::Friends: return r.friends;
        case PersonColumn::Hostile: return r.hostile;
        case PersonColumn::Memories: return r.memories;
        case PersonColumn::Places: return r.places;
        case PersonColumn::Decisions: return r.decisions;
        case PersonColumn::Learning: return r.brain_updates;
        case PersonColumn::Cognition: return r.last_source;
        case PersonColumn::Name:
        case PersonColumn::Id:
        case PersonColumn::Count: break;
    }
    return r.id;
}

std::vector<std::uint32_t> query_population(const Census& c, const PopulationQuery& q) {
    std::vector<std::uint32_t> ids;
    ids.reserve(c.rows.size());
    for (const auto& r : c.rows)
        if (matches(c, r, q.filter)) ids.push_back(r.id);
    if (q.sort == PersonColumn::Id) {
        if (q.descending) std::ranges::reverse(ids);
        return ids;
    }
    if (q.sort == PersonColumn::Name) {
        std::ranges::stable_sort(ids, [&](std::uint32_t a, std::uint32_t b) {
            const auto& x = c.name(a);
            const auto& y = c.name(b);
            return q.descending ? y < x : x < y;
        });
        return ids;
    }
    // Key once per row, then sort pairs: cheaper than re-reading rows in the comparator at a million rows.
    std::vector<std::pair<double, std::uint32_t>> keyed;
    keyed.reserve(ids.size());
    for (const auto id : ids) keyed.emplace_back(column_value(c, c.rows[id], q.sort), id);
    std::ranges::stable_sort(keyed, [&](const auto& a, const auto& b) { return q.descending ? b.first < a.first : a.first < b.first; });
    for (std::size_t i = 0; i < keyed.size(); ++i) ids[i] = keyed[i].second;
    return ids;
}

}  // namespace ase::view
