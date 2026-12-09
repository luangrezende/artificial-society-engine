#include <algorithm>
#include <vector>

#include "actions/actions.hpp"
#include "brain/mind.hpp"
#include "core/rng.hpp"
#include "modern/establishments.hpp"
#include "modern/housing.hpp"
#include "modern/internal.hpp"
#include "psyche/psyche.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

constexpr float kSeekFrom = 18.0f, kSeekUntil = 40.0f;

bool seeks_partner(const WorldState& s, AgentId a) {
    const auto& pop = s.pop;
    const float age = pop.age_years[a];
    return pop.alive[a] && pop.partner[a] == kNoAgent && pop.home[a] != kNoBuilding && age >= kSeekFrom && age <= kSeekUntil &&
           residents(s, pop.home[a], pop.flat[a]) < home_capacity(s, pop.home[a]);
}

AgentId arrive_as_partner(WorldState& s, AgentId local, Rng& rng) {
    auto& pop = s.pop;
    auto& m = s.modern;
    const Tick now = s.now();
    const Sex other = pop.sex[local] == Sex::Female ? Sex::Male : Sex::Female;
    const Attraction wants = pop.attraction[local];
    const Sex sex = wants == Attraction::Same ? pop.sex[local] : wants == Attraction::Both && rng.chance(0.5f) ? pop.sex[local] : other;
    const float age = std::clamp(pop.age_years[local] + static_cast<float>(rng.range(-4, 4)), kSeekFrom, 50.0f);
    const BuildingId home = pop.home[local];
    const Vec2i at = s.world.building(home)->pos;

    const AgentId a = pop.add(random_name(rng, sex), at, age, random_personality(rng, s.cfg.population.similar_personalities), sex, kNever);
    pop.home[a] = home;
    pop.flat[a] = pop.flat[local];
    pop.partner[a] = local;
    pop.partner[local] = a;
    auto& n = pop.needs[a];
    n.hunger = n.thirst = n.fatigue = 25.0f;
    n.loneliness = 10.0f;

    s.memory.resize(pop.size());
    s.social.resize(pop.size());
    s.groups.resize(pop.size());
    s.commons_balance.push_back(0);
    mind_init_founder(s, a, rng);
    if (pop.attraction[a] != Attraction::Both) pop.attraction[a] = sex == pop.sex[local] ? Attraction::Same : Attraction::Opposite;
    psyche_birth(s, a);
    s.memory.observe_place(a, KnownPlace{at, PlaceKind::Home, Resource::Count, 0, now, kNoAgent, 1.0f});

    m.people.resize(pop.size());
    auto& c = m.people[a];
    c.culture = outside_culture(rng, age);
    c.core = c.culture;
    // Like the founders' homes, a couple mostly shares one religion; who cares little about religion has none.
    const Faith own = census_faith(rng);
    const Faith partners = m.people[local].faith;
    if (c.culture[static_cast<std::size_t>(CultureDim::Religiosity)] >= kBelongsToReligion)
        c.faith = partners != Faith::None && rng.chance(0.85f) ? partners : own;
    c.education = std::clamp(normal(rng, 0.5f, 0.18f), 0.0f, 1.0f);
    c.money = rng.range(500, 4000);
    m.ledger.inflow += c.money;
    c.devices |= device_bit(Item::Phone);
    if (rng.chance(0.4f)) c.devices |= device_bit(Item::Computer);

    const Interaction bond{0.9f, 0.7f, 0.7f, true, false};
    s.social.interact(a, local, bond, now);
    s.social.interact(local, a, bond, now);
    s.memory.record(local, MemoryItem{now, MemoryKind::PairedUp, a, Resource::Count, 0, pop.pos[local], 0.95f, 0.9f});
    s.memory.record(a, MemoryItem{now, MemoryKind::PairedUp, local, Resource::Count, 0, at, 0.95f, 0.9f});
    pop.needs[local].loneliness = std::max(0.0f, pop.needs[local].loneliness - 40.0f);
    mind_reward(s, local, RewardVector{}.with(Drive::Family, 0.8f).with(Drive::Belonging, 0.2f));
    ++s.counters.pair_bonds;
    s.emit(SimEvent{now, EventKind::PairBond, local, a, Resource::Count, 0, pop.pos[local], 0, kArrivedFromOutside});
    return a;
}

constexpr float kStarving = 60.0f;
constexpr const char* kMovedAway = "could not make a living here";

// Hungry, and the couple together cannot pay for a day's food: work, pension and benefits are not feeding them.
bool cannot_make_a_living(const WorldState& s, AgentId a) {
    const auto& pop = s.pop;
    if (!pop.alive[a] || pop.stage(a) != LifeStage::Adult || pop.age_years[a] < kSeekFrom || pop.needs[a].hunger < kStarving) return false;
    const auto& m = s.modern;
    std::int64_t cash = m.people[a].money;
    if (AgentId p = pop.partner[a]; p != kNoAgent && pop.alive[p]) cash += m.people[p].money;
    return cash < m.districts[district_index(s, a)].food_price;
}

std::vector<AgentId> household_of(const WorldState& s, AgentId a) {
    const auto& pop = s.pop;
    std::vector<AgentId> out{a};
    const AgentId p = pop.partner[a];
    if (p != kNoAgent && pop.alive[p]) out.push_back(p);
    for (AgentId k = 0; k < pop.size(); ++k) {
        if (!pop.alive[k] || pop.age_years[k] >= kSeekFrom || pop.home[k] != pop.home[a] || pop.flat[k] != pop.flat[a]) continue;
        const bool ours = pop.mother[k] == a || pop.father[k] == a || (p != kNoAgent && (pop.mother[k] == p || pop.father[k] == p));
        if (ours) out.push_back(k);
    }
    return out;
}

// Like a death for the village's books, without grief or an estate: money and the person go elsewhere.
void move_away(WorldState& s, AgentId a) {
    auto& pop = s.pop;
    auto& m = s.modern;
    close_establishments_of(s, a, Closure::MovedAway);
    write_off_carried(s, a);
    hand_over_blocks(s, a, kNoAgent);
    auto& c = m.people[a];
    m.ledger.outflow += c.money;
    c.money = 0;
    c.workplace = kNoBuilding;
    if (m.town.mayor == a) m.town.mayor = kNoAgent;
    mind_death(s, a, false);
    pop.alive[a] = 0;
    pop.died_at[a] = s.now();
    pop.left_at[a] = s.now();
    pop.awaiting[a] = 0;
    pop.pregnant_since[a] = kNever;
    pop.path[a].clear();
    s.groups.remove_agent(a);
    // What they carried stays in the house, so the resource ledger holds.
    if (Building* home = pop.home[a] != kNoBuilding ? s.world.building(pop.home[a]) : nullptr)
        for (std::size_t r = 0; r < kResourceCount; ++r) {
            home->storage[r] = static_cast<std::uint16_t>(std::min(65535, home->storage[r] + pop.inventory[a][r]));
            pop.inventory[a][r] = 0;
        }
    ++m.counters.departures;
    s.emit(SimEvent{s.now(), EventKind::Departure, a, kNoAgent, Resource::Count, 0, pop.pos[a], 0, kMovedAway});
}

}  // namespace

void modern_departures(WorldState& s) {
    const float yearly = s.cfg.modern.departure;
    if (!s.modern.active() || yearly <= 0.0f) return;
    const float daily = std::min(1.0f, yearly / std::max(0.01f, s.cfg.life.days_per_year));
    Rng rng(mix_seed(s.cfg.simulation.seed, 0xDE9A), s.now());
    for (AgentId a = 0; a < s.pop.size(); ++a) {
        if (!cannot_make_a_living(s, a) || !rng.chance(daily)) continue;
        for (AgentId x : household_of(s, a)) move_away(s, x);
    }
}

void modern_arrivals(WorldState& s) {
    const float yearly = s.cfg.modern.partner_arrival;
    if (!s.modern.active() || yearly <= 0.0f) return;
    const float daily = std::min(1.0f, yearly / std::max(0.01f, s.cfg.life.days_per_year));
    Rng rng(mix_seed(s.cfg.simulation.seed, 0xA77E), s.now());
    const auto before = static_cast<AgentId>(s.pop.size());
    for (AgentId a = 0; a < before; ++a)
        if (seeks_partner(s, a) && rng.chance(daily)) arrive_as_partner(s, a, rng);
}

}  // namespace ase
