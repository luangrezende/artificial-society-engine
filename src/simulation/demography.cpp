#include "simulation/demography.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

#include "actions/actions.hpp"
#include "brain/mind.hpp"
#include "modern/housing.hpp"
#include "modern/modern.hpp"
#include "world/buildings.hpp"

namespace ase {

namespace {

constexpr float kInfantMeal = 35.0f;
constexpr float kInfantDrink = 40.0f;
constexpr float kInfantFeedAt = 45.0f;

// Per-agent, per-day stream: outcomes do not depend on how many other agents drew before.
Rng daily_rng(const WorldState& s, AgentId a, std::uint64_t purpose) {
    return Rng(mix_seed(s.cfg.simulation.seed, (purpose << 32) ^ a), static_cast<std::uint64_t>(s.world.clock.day()));
}

float annual_old_age_mortality(float age) {
    if (age < kElderAge) return 0.0f;
    return std::min(1.0f, 0.015f * std::exp(0.1f * (age - kElderAge)));
}

int household_food(const WorldState& s, BuildingId home, std::uint8_t flat) {
    int food = 0;
    for (AgentId m = 0; m < s.pop.size(); ++m)
        if (s.pop.alive[m] && s.pop.home[m] == home && s.pop.flat[m] == flat) food += s.pop.inventory[m][idx(Resource::Food)];
    // A block's storage belongs to no single flat; its households buy their food.
    if (const Building* h = s.world.building(home); h && row_of(h->kind).flats < 2) food += h->storage[idx(Resource::Food)];
    return food;
}

bool fed(const Needs& n) { return n.hunger < 60.0f && n.thirst < 60.0f; }


AgentId carrier_of(const Population& pop, AgentId child) {
    for (AgentId p : {pop.mother[child], pop.father[child]})
        if (p != kNoAgent && pop.alive[p] && pop.stage(p) != LifeStage::Infant && pop.stage(p) != LifeStage::Child) return p;
    return kNoAgent;
}

// Feeds one unit of `r` to the infant from the carrier, else from home storage or the home tap within reach.
bool feed(WorldState& s, AgentId child, AgentId carrier, Resource r) {
    auto& pop = s.pop;
    const auto i = idx(r);
    std::uint16_t* src = nullptr;
    if (carrier != kNoAgent && pop.inventory[carrier][i] > 0) src = &pop.inventory[carrier][i];
    if (!src)
        if (Building* h = s.world.building(pop.home[child]); h && row_of(h->kind).flats < 2 && h->storage[i] > 0 && chebyshev(h->pos, pop.pos[child]) <= 1)
            src = &h->storage[i];
    if (!src && r == Resource::Water && modern_tap_at(s, child)) {
        s.ledger.imported[i] += 1;
        s.ledger.consumed[i] += 1;
        return true;
    }
    if (!src) return false;
    --*src;
    s.ledger.consumed[i] += 1;
    return true;
}

}  // namespace

void settle_households(WorldState& s) {
    auto& pop = s.pop;
    const auto& bs = s.world.buildings();
    const std::vector<std::uint32_t> slot = flat_slots(s.world);
    std::vector<int> living(slot.back(), 0);
    for (AgentId a = 0; a < pop.size(); ++a)
        if (pop.alive[a] && pop.home[a] != kNoBuilding) ++living[slot[pop.home[a]] + pop.flat[a]];
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a] || pop.stage(a) < LifeStage::Adult) continue;
        const BuildingId old = pop.home[a];
        const std::uint8_t old_flat = pop.flat[a];
        if (old != kNoBuilding) {
            const AgentId head = flat_head(s, old, old_flat);
            const int crowded = std::max(2, home_capacity(s, old) - 2);
            const bool lodger = living[slot[old] + old_flat] >= crowded && a != head && (head == kNoAgent || a != pop.partner[head]);
            if (!lodger) continue;
        }
        BuildingId best = kNoBuilding;
        int best_d = 3 * kPerceptionRadius + 1;
        for (const auto& b : bs) {
            const bool home = s.modern.active() ? row_of(b.kind).family == Family::Housing && row_of(b.kind).flats < 2 : b.kind == BuildingKind::House;
            if (!b.complete || !home || living[slot[b.id]] > 0) continue;
            const int dist = chebyshev(b.pos, pop.pos[a]);
            if (dist < best_d) { best_d = dist; best = b.id; }
        }
        std::uint8_t flat = 0;
        const auto own = best == kNoBuilding ? own_flat(s, a, living, slot) : std::nullopt;
        const auto lease = best == kNoBuilding && !own ? free_flat(s, a, living, slot) : std::nullopt;
        if (const auto row = own ? own : lease) {
            best = leases(s)[*row].building;
            flat = leases(s)[*row].flat;
        }
        if (best == kNoBuilding) continue;
        for (AgentId m : move_household(s, a, best, flat)) {
            if (old != kNoBuilding) --living[slot[old] + old_flat];
            ++living[slot[best] + flat];
            (void)m;
        }
        if (lease) sign_lease(s, *lease, a);
    }
}

int wanted_children(std::uint64_t seed, AgentId a) {
    constexpr std::array<float, 4> kUpTo = {0.05f, 0.20f, 0.75f, 0.92f};  // 0, 1, 2, 3 children; the rest want 4
    const float u = Rng(mix_seed(seed, 0xC41D), a).unit();
    int n = 0;
    while (n < static_cast<int>(kUpTo.size()) && u >= kUpTo[static_cast<std::size_t>(n)]) ++n;
    return n;
}

ConceptionGate conception_gate(const WorldState& s, AgentId w, int children_born) {
    const auto& pop = s.pop;
    if (pop.sex[w] != Sex::Female) return ConceptionGate::NotFertile;
    if (pop.pregnant_since[w] != kNever) return ConceptionGate::Pregnant;
    if (pop.age_years[w] < kFertileFrom || pop.age_years[w] > kFertileUntil) return ConceptionGate::NotFertile;
    const AgentId m = pop.partner[w];
    if (m == kNoAgent || !pop.alive[m] || pop.stage(m) == LifeStage::Infant || pop.stage(m) == LifeStage::Child)
        return ConceptionGate::NoPartner;
    const BuildingId home = pop.home[w];
    if (home == kNoBuilding || pop.home[m] != home || pop.flat[m] != pop.flat[w]) return ConceptionGate::LivesApart;
    if (s.modern.active()) {
        if (children_born < 0) {
            children_born = 0;
            for (AgentId k = 0; k < pop.size(); ++k) children_born += pop.mother[k] == w;
        }
        if (children_born >= wanted_children(s.cfg.simulation.seed, w)) return ConceptionGate::EnoughChildren;
    }
    if (!fed(pop.needs[w]) || !fed(pop.needs[m])) return ConceptionGate::Hungry;
    if (household_food(s, home, pop.flat[w]) < kHouseholdFoodForChild) return ConceptionGate::NoFoodAtHome;
    if (residents(s, home, pop.flat[w]) >= home_capacity(s, home)) return ConceptionGate::HouseFull;
    return ConceptionGate::Ok;
}

float daily_chance(float yearly, float days_per_year) {
    if (yearly <= 0.0f) return 0.0f;
    if (yearly >= 1.0f) return 1.0f;
    return 1.0f - std::pow(1.0f - yearly, 1.0f / std::max(days_per_year, 1e-3f));
}

void tick_demography_daily(WorldState& s, ConceptionGateDays* gate_days) {
    auto& pop = s.pop;
    const float dpy = s.cfg.life.days_per_year;
    const std::size_t n = pop.size();
    for (AgentId a = 0; a < n; ++a) {
        if (!pop.alive[a]) continue;
        pop.age_years[a] += 1.0f / dpy;
        if (float m = annual_old_age_mortality(pop.age_years[a]); m > 0.0f) {
            Rng rng = daily_rng(s, a, 0x01D);
            if (rng.chance(daily_chance(m, dpy))) {
                ++s.counters.old_age_deaths;
                die(s, a, Resource::Count, "old age");
                continue;
            }
        }
    }
    settle_households(s);
    std::vector<int> born(s.modern.active() ? n : 0, 0);
    for (std::size_t k = 0; k < born.size(); ++k)
        if (pop.mother[k] != kNoAgent) ++born[pop.mother[k]];
    for (AgentId w = 0; w < n; ++w) {
        if (!pop.alive[w]) continue;
        const ConceptionGate gate = conception_gate(s, w, born.empty() ? -1 : born[w]);
        if (gate_days && gate != ConceptionGate::NotFertile) ++(*gate_days)[static_cast<std::size_t>(gate)];
        if (gate != ConceptionGate::Ok) continue;
        Rng rng = daily_rng(s, w, 0xC0C);
        if (rng.chance(daily_chance(s.cfg.life.fertility, dpy))) pop.pregnant_since[w] = s.now();
    }
}

void tick_births_and_care(WorldState& s) {
    auto& pop = s.pop;
    const auto term = static_cast<Tick>(kPregnancyYears * s.cfg.life.days_per_year * kTicksPerDay);
    const std::size_t n = pop.size();
    for (AgentId a = 0; a < n; ++a) {
        if (!pop.alive[a]) continue;
        if (pop.pregnant_since[a] != kNever && s.now() - pop.pregnant_since[a] >= std::max<Tick>(term, 1)) {
            give_birth(s, a, pop.partner[a]);
            continue;
        }
        if (pop.stage(a) != LifeStage::Infant) continue;
        AgentId carrier = carrier_of(pop, a);
        auto& need = pop.needs[a];
        if (carrier != kNoAgent) {
            pop.pos[a] = pop.pos[carrier];
            need.fatigue = std::min(need.fatigue, 20.0f);
            need.loneliness = std::min(need.loneliness, 20.0f);
            need.safety = std::min(need.safety, 10.0f);
        }
        if (need.hunger > kInfantFeedAt && feed(s, a, carrier, Resource::Food)) need.hunger = std::max(0.0f, need.hunger - kInfantMeal);
        if (need.thirst > kInfantFeedAt && feed(s, a, carrier, Resource::Water)) need.thirst = std::max(0.0f, need.thirst - kInfantDrink);
    }
}

AgentId give_birth(WorldState& s, AgentId mother, AgentId father) {
    auto& pop = s.pop;
    const Tick now = s.now();
    Rng rng(mix_seed(s.cfg.simulation.seed, 0xB1127ull << 32 ^ pop.size()), now);

    // Children inherit their parents' predispositions, never what the parents became through experience.
    const Genome genome = inherit_genome(pop.genome[mother], father != kNoAgent ? &pop.genome[father] : nullptr, rng, s.cfg.genetics);
    Sex sex = rng.chance(0.5f) ? Sex::Female : Sex::Male;
    std::string name = random_name(rng, sex, surname_of(pop.names[father != kNoAgent ? father : mother]));
    const Vec2i where = pop.pos[mother];

    AgentId child = pop.add(std::move(name), where, 0.0f, genome.temperament, sex, now);
    pop.mother[child] = mother;
    pop.father[child] = father;
    pop.home[child] = pop.home[mother];
    pop.flat[child] = pop.flat[mother];
    pop.pregnant_since[mother] = kNever;
    pop.needs[child].loneliness = 0.0f;

    s.memory.resize(pop.size());
    s.social.resize(pop.size());
    s.groups.resize(pop.size());
    s.commons_balance.push_back(0);
    mind_init_child(s, child, mother, father, genome, rng);
    modern_on_birth(s, child, mother, father);

    const Interaction bond{1.0f, 0.8f, 0.8f, true, false};
    for (AgentId parent : {mother, father}) {
        if (parent == kNoAgent) continue;
        s.social.interact(parent, child, bond, now);
        s.social.interact(child, parent, bond, now);
        if (pop.alive[parent]) {
            s.memory.record(parent, MemoryItem{now, MemoryKind::ChildBorn, child, Resource::Count, 0, where, 1.0f, 0.9f});
            mind_reward(s, parent, RewardVector{}.with(Drive::Family, 1.0f));
        }
    }
    ++s.counters.births;
    s.emit(SimEvent{now, EventKind::Birth, mother, child, Resource::Count, 0, where, father, pop.names[child]});
    return child;
}

}  // namespace ase
