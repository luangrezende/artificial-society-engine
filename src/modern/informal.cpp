#include "modern/economy.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "actions/actions.hpp"
#include "cognition/observation.hpp"
#include "core/rng.hpp"
#include "modern/internal.hpp"
#include "modern/modern.hpp"
#include "simulation/state.hpp"
#include "world/world.hpp"

namespace ase {

namespace {

constexpr int kKeepForSelf = 2;
constexpr int kMaxUnits = 5;
constexpr int kFarFromMarket = 30;
constexpr int kReach = 2;
constexpr float kStreetNeed = 40.0f;  // below this nobody looks around for someone selling food or water
constexpr std::size_t kStreetPeers = 4;

std::size_t slot(Resource r) { return r == Resource::Water ? 1 : 0; }

float need(const WorldState& s, AgentId a, Resource r) {
    return (r == Resource::Water ? s.pop.needs[a].thirst : s.pop.needs[a].hunger) / 100.0f;
}

int official_retail(const WorldState& s, AgentId a, Resource r) {
    const District& d = district_of(s, a);
    return r == Resource::Water ? d.water_price : d.food_price;
}

// Whether the buyer's market has a keeper, as of the start of this tick; holder_at scans everyone, so it is done for
// all districts at once and once per tick.
bool market_open(const WorldState& s, AgentId buyer) {
    const auto& eco = s.modern.economy;
    const std::size_t n = s.modern.districts.size();
    if (eco.open_tick != static_cast<std::int64_t>(s.now()) || eco.open_by_district.size() != n) {
        eco.open_by_district.assign(n, 0);
        for (AgentId a = 0; a < s.pop.size(); ++a)
            if (s.pop.alive[a] && s.modern.people[a].job == Occupation::Shopkeeper)
                eco.open_by_district[n <= 1 ? 0 : district_index(s, a)] = 1;
        eco.open_tick = static_cast<std::int64_t>(s.now());
    }
    const std::size_t d = district_index(s, buyer);
    return d < n && eco.open_by_district[d] != 0;
}

// The buyer cannot get it at the market: empty shelf, nobody running it, or too far to walk.
bool market_out_of_reach(const WorldState& s, AgentId buyer, Resource r, bool open) {
    const Building* mk = market_of(s, buyer);
    if (!mk || !open) return true;
    return mk->storage[idx(r)] == 0 || chebyshev(s.pop.pos[buyer], mk->pos) > kFarFromMarket;
}

bool market_out_of_reach(const WorldState& s, AgentId buyer, Resource r) { return market_out_of_reach(s, buyer, r, market_open(s, buyer)); }

int reservation(const WorldState& s, AgentId seller, Resource r) {
    return static_cast<int>(std::ceil(official_retail(s, seller, r) * (1.0 + need(s, seller, r))));
}

int ask_given(const WorldState& s, AgentId seller, AgentId buyer, Resource r, bool out_of_reach) {
    const double ambition = s.pop.personality[seller].get(Trait::Ambition);
    const double ask = official_retail(s, buyer, r) * (1.0 + (out_of_reach ? 0.5 : 0.0) + 0.3 * ambition);
    return std::max(reservation(s, seller, r), static_cast<int>(std::lround(ask)));
}

int units(const Decision& d) { return std::clamp<int>(d.amount, 1, kMaxUnits); }

bool street_good(Resource r) { return r == Resource::Food || r == Resource::Water; }

struct Parties {
    AgentId seller, buyer;
};

Parties parties(AgentId a, const Decision& d) {
    return d.action == ActionType::Sell ? Parties{a, d.target} : Parties{d.target, a};
}

int agreed_price(const WorldState& s, const Decision& d, Parties p) {
    return d.offer_amount > 0 ? d.offer_amount : informal_ask(s, p.seller, p.buyer, d.resource);
}

std::string reais(std::int64_t v) { return std::format("R${}", v); }

}  // namespace

bool informal_buyer_accepts(const WorldState& s, AgentId buyer, Resource r, int amount, int price) {
    const double urgency = need(s, buyer, r);
    const double willing = official_retail(s, buyer, r) * (1.0 + 2.0 * urgency) * (market_out_of_reach(s, buyer, r) ? 1.5 : 1.0);
    if (price > willing) return false;
    if (inventory_total(s.pop.inventory[buyer]) + amount > kCarryCap) return false;
    return family_payer(s, buyer, static_cast<std::int64_t>(price) * amount) != kNoAgent;
}

bool informal_seller_accepts(const WorldState& s, AgentId seller, Resource r, int amount, int price) {
    return s.pop.inventory[seller][idx(r)] >= amount + kKeepForSelf && price >= reservation(s, seller, r);
}

int informal_ask(const WorldState& s, AgentId seller, AgentId buyer, Resource r) {
    return ask_given(s, seller, buyer, r, market_out_of_reach(s, buyer, r));
}

int informal_spare(const WorldState& s, AgentId seller, Resource r) {
    return std::max(0, static_cast<int>(s.pop.inventory[seller][idx(r)]) - kKeepForSelf);
}

void informal_observe(const WorldState& s, AgentId a, std::vector<StreetPeer>& sellers, std::vector<StreetPeer>& buyers) {
    const auto& pop = s.pop;
    const bool wants = std::max(pop.needs[a].hunger, pop.needs[a].thirst) >= kStreetNeed;
    const bool has = informal_spare(s, a, Resource::Food) > 0 || informal_spare(s, a, Resource::Water) > 0;
    if (!wants && !has) return;
    s.grid.for_each_in_radius(pop.pos[a], kPerceptionRadius, [&](AgentId b) {
        if (b == a || !pop.alive[b] || pop.action[b].type == ActionType::Sleep) return;
        StreetPeer p;
        p.id = b;
        p.distance = chebyshev(pop.pos[a], pop.pos[b]);
        if (p.distance > kPerceptionRadius) return;
        if (wants) {
            StreetPeer q = p;
            q.food = static_cast<std::uint16_t>(informal_spare(s, b, Resource::Food));
            q.water = static_cast<std::uint16_t>(informal_spare(s, b, Resource::Water));
            if (q.food > 0 || q.water > 0) sellers.push_back(q);
        }
        if (has) {
            StreetPeer q = p;
            q.food = pop.needs[b].hunger >= kVisibleDistress && informal_spare(s, a, Resource::Food) > 0;
            q.water = pop.needs[b].thirst >= kVisibleDistress && informal_spare(s, a, Resource::Water) > 0;
            if (q.food || q.water) buyers.push_back(q);
        }
    });
    auto nearest = [](std::vector<StreetPeer>& v) {
        std::sort(v.begin(), v.end(), [](const StreetPeer& x, const StreetPeer& y) { return x.distance != y.distance ? x.distance < y.distance : x.id < y.id; });
        if (v.size() > kStreetPeers) v.resize(kStreetPeers);
    };
    nearest(sellers);
    nearest(buyers);
    auto out_of_reach = [&](AgentId buyer, Resource r) { return market_out_of_reach(s, buyer, r, market_open(s, buyer)); };
    for (StreetPeer& q : sellers) {
        if (q.food > 0) q.ask_food = ask_given(s, q.id, a, Resource::Food, out_of_reach(a, Resource::Food));
        if (q.water > 0) q.ask_water = ask_given(s, q.id, a, Resource::Water, out_of_reach(a, Resource::Water));
    }
    for (StreetPeer& q : buyers) {
        if (q.food) q.ask_food = ask_given(s, a, q.id, Resource::Food, out_of_reach(q.id, Resource::Food));
        if (q.water) q.ask_water = ask_given(s, a, q.id, Resource::Water, out_of_reach(q.id, Resource::Water));
    }
}

Validation informal_validate(const WorldState& s, AgentId a, const Decision& d) {
    const AgentId b = d.target;
    if (b == a) return {false, "cannot trade with yourself"};
    if (b >= s.pop.size() || !s.pop.alive[b]) return {false, "nobody to trade with"};
    if (!street_good(d.resource)) return {false, "only food and water change hands on the street"};
    const Parties p = parties(a, d);
    const int n = units(d);
    if (s.pop.inventory[p.seller][idx(d.resource)] < n + kKeepForSelf)
        return {false, p.seller == a ? "not that much to spare" : "they do not have that much to spare"};
    if (p.buyer == a) {
        if (inventory_total(s.pop.inventory[a]) + n > kCarryCap) return {false, "carrying too much"};
        if (family_payer(s, a, static_cast<std::int64_t>(agreed_price(s, d, p)) * n) == kNoAgent) return {false, "not enough money"};
    }
    return {};
}

void informal_complete(WorldState& s, AgentId a, const Decision& d) {
    auto& pop = s.pop;
    auto& m = s.modern;
    const AgentId b = d.target;
    if (!pop.alive[b]) { action_failed(s, a, "they are gone"); return; }
    if (chebyshev(pop.pos[a], pop.pos[b]) > kReach) { action_failed(s, a, "they had walked away"); return; }
    if (pop.action[b].type == ActionType::Sleep) { action_failed(s, a, "they are asleep"); return; }
    const Parties p = parties(a, d);
    const Resource r = d.resource;
    const int n = units(d);
    const int price = agreed_price(s, d, p);
    const std::int64_t cost = static_cast<std::int64_t>(price) * n;
    if (pop.inventory[p.seller][idx(r)] < n + kKeepForSelf) { action_failed(s, a, "not that much to spare"); return; }
    if (a == p.seller && !informal_buyer_accepts(s, p.buyer, r, n, price)) {
        action_failed(s, a, std::format("#{} would not pay {} each", p.buyer, reais(price)));
        return;
    }
    if (a == p.buyer && !informal_seller_accepts(s, p.seller, r, n, price)) {
        action_failed(s, a, std::format("#{} would not sell for {} each", p.seller, reais(price)));
        return;
    }
    if (inventory_total(pop.inventory[p.buyer]) + n > kCarryCap) { action_failed(s, a, "carrying too much"); return; }
    const AgentId payer = family_payer(s, p.buyer, cost);
    if (payer == kNoAgent) { action_failed(s, a, "not enough money"); return; }
    const int retail = official_retail(s, p.buyer, r);
    auto& counters = m.economy.informal;
    if (!informal_legal_now(s) && Rng(mix_seed(s.cfg.simulation.seed, 0x1F0ull ^ a), s.now()).chance(s.cfg.modern.informal_detection)) {
        if (Building* mk = market_of(s, p.buyer)) {
            pop.inventory[p.seller][idx(r)] = static_cast<std::uint16_t>(pop.inventory[p.seller][idx(r)] - n);
            mk->storage[idx(r)] = static_cast<std::uint16_t>(mk->storage[idx(r)] + n);
        }
        auto& seller = m.people[p.seller];
        const std::int64_t fine = std::min(std::max<std::int64_t>(0, seller.money),
                                           static_cast<std::int64_t>(s.cfg.modern.informal_fine_days) * retail * n);
        seller.money -= fine;
        m.town.treasury += fine;
        ++counters.fines;
        action_failed(s, a, a == p.seller ? std::format("fined for selling on the street: {}", reais(fine))
                                          : std::format("the street sale was stopped; #{} was fined for selling on the street", p.seller));
        return;
    }
    pop.inventory[p.seller][idx(r)] = static_cast<std::uint16_t>(pop.inventory[p.seller][idx(r)] - n);
    pop.inventory[p.buyer][idx(r)] = static_cast<std::uint16_t>(pop.inventory[p.buyer][idx(r)] + n);
    m.people[payer].money -= cost;
    m.people[p.seller].money += cost;
    m.people[p.seller].earned += cost;
    ++counters.sales;
    counters.units[slot(r)] += n;
    counters.value[slot(r)] += cost;
    counters.official_value[slot(r)] += static_cast<std::int64_t>(retail) * n;
    pop.action[a].amount = static_cast<std::uint16_t>(n);
    s.social.interact(a, b, Interaction{0.05f, 0.02f, 0.01f, true, false}, s.now());
    s.social.interact(b, a, Interaction{0.05f, 0.02f, 0.01f, true, false}, s.now());
    if (a == p.seller)
        action_succeeded(s, a, RewardVector{}.with(Drive::Wealth, 0.1f * static_cast<float>(n)),
                         std::format("sold {} {} to #{} for {} on the street", n, resource_name(r), p.buyer, reais(cost)));
    else
        action_succeeded(s, a, RewardVector{}.with(Drive::Survival, 0.3f).with(Drive::Wealth, -0.05f * static_cast<float>(n)),
                         std::format("bought {} {} from #{} for {} on the street", n, resource_name(r), p.seller, reais(cost)));
}

}  // namespace ase
