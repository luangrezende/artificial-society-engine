#include "actions/actions.hpp"

#include <algorithm>
#include <limits>
#include <array>
#include <cassert>
#include <cmath>
#include <format>

#include "brain/mind.hpp"
#include "modern/commerce.hpp"
#include "modern/housing.hpp"

namespace ase {

namespace {

constexpr std::array<std::string_view, kActionCount> kActionNames = {
    "idle", "move_to", "explore", "gather", "eat", "drink", "rest", "sleep", "talk", "share_info",
    "propose_trade", "accept_trade", "reject_trade", "give", "ask_help", "deposit", "take",
    "form_group", "join_group", "leave_group", "build", "pair_up", "build_road", "plant",
    "work", "buy", "sell", "call", "vote", "vote_law", "run_for_office", "propose_law", "worship", "study", "see_doctor", "leisure"};

constexpr std::array<std::string_view, static_cast<std::size_t>(GroupPurpose::Count)> kPurposeNames = {
    "farming", "gathering", "building", "mutual_aid", "social"};

int trigger_rank(Trigger t) {
    switch (t) {
        case Trigger::None: return 0;
        case Trigger::Idle: return 1;
        case Trigger::Morning: return 2;
        case Trigger::Stranger: return 3;
        case Trigger::NewInfo: return 4;
        case Trigger::Failure: return 5;
        case Trigger::Proposal: return 6;
        case Trigger::Critical: return 7;
    }
    return 0;
}

bool needs_target(ActionType t) {
    switch (t) {
        case ActionType::Talk: case ActionType::ShareInfo: case ActionType::ProposeTrade:
        case ActionType::Give: case ActionType::AskHelp: case ActionType::PairUp:
            return true;
        default:
            return false;
    }
}

bool is_message(ActionType t) {
    return t == ActionType::Talk || t == ActionType::ShareInfo || t == ActionType::ProposeTrade ||
           t == ActionType::AskHelp;
}

float move_budget(const WorldState& s, AgentId a) {
    const bool drives = s.pop.stage(a) >= LifeStage::Adult && modern_has(s, a, Item::Car) && s.pop.path[a].size() > 8;
    if (drives) return static_cast<float>(kMoveSpeed) * 2.0f;
    return static_cast<float>(kMoveSpeed) * (weather_on(s) ? walking_pace(s.world.weather.sky) : 1.0f);
}

int reach_of(ActionType t) {
    return (t == ActionType::ProposeTrade || t == ActionType::AskHelp) ? 2 : 1;
}

int duration_of(ActionType t) {
    switch (t) {
        case ActionType::Gather: return 3;
        case ActionType::Rest: return 3;
        case ActionType::Sleep: return 48;
        case ActionType::Build: return kBuildSession;
        case ActionType::BuildRoad: return kRoadTicks;
        case ActionType::Plant: return kPlantTicks;
        case ActionType::Idle: return 2;
        case ActionType::MoveTo: return 0;
        default: return modern_action(t) ? modern_duration(t) : 1;
    }
}

Vec2i step_toward(Vec2i from, Vec2i to, int max_steps) {
    int dx = std::clamp(to.x - from.x, -max_steps, max_steps);
    int dy = std::clamp(to.y - from.y, -max_steps, max_steps);
    return Vec2i{static_cast<std::int16_t>(from.x + dx), static_cast<std::int16_t>(from.y + dy)};
}

// Walks the cached path, spending up to kMoveSpeed cost units this tick (always at least one step); feet wear the ground.
void advance(WorldState& s, AgentId a, Vec2i dest, int reach) {
    auto& path = s.pop.path[a];
    Vec2i pos = s.pop.pos[a];
    const bool usable = !path.empty() && chebyshev(path.front(), dest) <= reach && chebyshev(path.back(), pos) == 1;
    if (!usable) path = find_path(s.world, pos, dest, reach);
    float budget = move_budget(s, a);
    bool moved = false;
    while (!path.empty()) {
        const Vec2i next = path.back();
        const float cost = s.world.step_cost(next);
        if (moved && cost > budget) break;
        budget -= cost;
        pos = next;
        path.pop_back();
        moved = true;
        auto& t = s.world.at(pos);
        t.wear = static_cast<std::uint16_t>(std::min(0xFFFF, t.wear + 1));
        if (chebyshev(pos, dest) <= reach) { path.clear(); break; }
    }
    s.pop.pos[a] = pos;
}

void set_outcome(WorldState& s, AgentId a, std::string outcome) {
    auto& q = s.pop.traces[a];
    if (!q.empty() && q.back().outcome.empty()) q.back().outcome = std::move(outcome);
}

std::uint16_t clamp_amount(std::uint16_t requested, int available, int cap = 10) {
    int want = requested == 0 ? 1 : requested;
    return static_cast<std::uint16_t>(std::max(0, std::min({want, available, cap})));
}

float personality_compat(const Personality& x, const Personality& y) {
    float diff = 0.0f;
    for (std::size_t i = 0; i < 5; ++i) diff += std::abs(static_cast<float>(x.v[i]) - static_cast<float>(y.v[i]));
    return 1.0f - diff / 500.0f;  // 0..1, Big Five only
}

std::optional<Vec2i> best_tile_near(const WorldState& s, Vec2i c, Resource r, int radius) {
    std::optional<Vec2i> best;
    int best_d = 1 << 30;
    for (int y = c.y - radius; y <= c.y + radius; ++y)
        for (int x = c.x - radius; x <= c.x + radius; ++x) {
            Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (!s.world.in_bounds(p)) continue;
            const auto& t = s.world.at(p);
            if (t.amount == 0 || terrain_resource(t.terrain) != r) continue;
            int d = chebyshev(p, c);
            if (d < best_d) { best_d = d; best = p; }
        }
    return best;
}

void fail(WorldState& s, AgentId a, std::string why) {
    auto& st = s.pop.action[a];
    s.memory.record(a, MemoryItem{s.now(), MemoryKind::ActionFailed, st.target, st.resource, 0, s.pop.pos[a], 0.35f, -0.4f});
    s.memory.learn(a, st.type, false, -0.5f);
    mind_reward(s, a, RewardVector{}.with(Drive::Achievement, -0.3f));
    s.pop.emotions[a].frustration = std::min(1.0f, s.pop.emotions[a].frustration + 0.2f);
    ++s.counters.actions_failed;
    s.emit(SimEvent{s.now(), EventKind::ActionFailed, a, st.target, st.resource, 0, s.pop.pos[a],
                    static_cast<std::uint32_t>(st.type), why});
    set_outcome(s, a, "failed: " + why);
    st = ActionState{};
    raise_trigger(s.pop, a, Trigger::Failure);
}

void succeed(WorldState& s, AgentId a, const RewardVector& r, std::string outcome) {
    auto& st = s.pop.action[a];
    const float reward = lived_utility(s.pop.motives[a], r, s.cfg.motivation);
    s.memory.learn(a, st.type, true, reward);
    mind_reward(s, a, r);
    s.pop.emotions[a].satisfaction = std::clamp(s.pop.emotions[a].satisfaction + 0.05f * reward, 0.0f, 1.0f);
    ++s.counters.actions_completed;
    s.emit(SimEvent{s.now(), EventKind::ActionCompleted, a, st.target, st.resource, st.amount, s.pop.pos[a],
                    static_cast<std::uint32_t>(st.type), outcome});
    set_outcome(s, a, std::move(outcome));
    st = ActionState{};
    if (s.pop.pending_trigger[a] == Trigger::None) s.pop.pending_trigger[a] = Trigger::Idle;
}

void relate_both(WorldState& s, AgentId a, AgentId b, const Interaction& ab, const Interaction& ba) {
    s.social.interact(a, b, ab, s.now());
    s.social.interact(b, a, ba, s.now());
}

void transfer(Inventory& from, Inventory& to, Resource r, std::uint16_t n) {
    from[idx(r)] = static_cast<std::uint16_t>(from[idx(r)] - n);
    to[idx(r)] = static_cast<std::uint16_t>(to[idx(r)] + n);
}

void complete(WorldState& s, AgentId a);

}  // namespace

std::string_view action_name(ActionType a) { return kActionNames[static_cast<std::size_t>(a)]; }

std::optional<ActionType> parse_action(std::string_view s) {
    for (std::size_t i = 0; i < kActionCount; ++i)
        if (kActionNames[i] == s) return static_cast<ActionType>(i);
    return std::nullopt;
}

const char* to_string(DecisionSource s) {
    switch (s) {
        case DecisionSource::Utility: return "utility";
        case DecisionSource::Llm: return "llm";
        case DecisionSource::Fallback: return "fallback";
        case DecisionSource::Replay: return "replay";
        case DecisionSource::Neural: return "neural";
    }
    return "?";
}

std::string_view purpose_name(GroupPurpose p) {
    auto i = static_cast<std::size_t>(p);
    return i < kPurposeNames.size() ? kPurposeNames[i] : "?";
}

std::optional<GroupPurpose> parse_purpose(std::string_view s) {
    for (std::size_t i = 0; i < kPurposeNames.size(); ++i)
        if (kPurposeNames[i] == s) return static_cast<GroupPurpose>(i);
    return std::nullopt;
}

const char* to_string(EventKind k) {
    static constexpr const char* names[] = {
        "action_started", "action_completed", "action_failed", "decision_invalid", "talk", "info_shared",
        "trade_proposed", "trade_accepted", "trade_rejected", "trade_expired", "gift", "help_requested",
        "help_given", "help_refused", "group_formed", "group_joined", "group_left", "building_built", "death",
        "discovery", "pair_bond", "birth", "candidacy", "election", "law_proposed", "law_decided", "job_changed",
        "fell_ill", "recovered", "converted", "establishment_opened", "establishment_closed", "departure",
        "lease_signed", "evicted"};
    auto i = static_cast<std::size_t>(k);
    return i < std::size(names) ? names[i] : "?";
}

int inventory_total(const Inventory& inv) {
    int n = 0;
    for (auto v : inv) n += v;
    return n;
}

bool visible(const WorldState& s, AgentId a, AgentId b) {
    return b < s.pop.size() && b != a && s.pop.alive[b] && chebyshev(s.pop.pos[a], s.pop.pos[b]) <= kPerceptionRadius;
}

bool interruptible(ActionType t) {
    return t == ActionType::Idle || t == ActionType::Rest || t == ActionType::MoveTo || t == ActionType::Explore ||
           t == ActionType::Leisure;
}

void action_failed(WorldState& s, AgentId a, std::string why) { fail(s, a, std::move(why)); }
void action_succeeded(WorldState& s, AgentId a, const RewardVector& r, std::string outcome) { succeed(s, a, r, std::move(outcome)); }

void raise_trigger(Population& pop, AgentId a, Trigger t) {
    if (trigger_rank(t) > trigger_rank(pop.pending_trigger[a])) pop.pending_trigger[a] = t;
}

std::optional<Vec2i> nearest_tile(const WorldState& s, Vec2i from, Resource r, int radius) {
    return best_tile_near(s, from, r, radius);
}

std::string place_name(const WorldState& s, AgentId a, Vec2i p) {
    if (const Building* b = s.world.building_at(p)) {
        switch (b->kind) {
            case BuildingKind::House:
            case BuildingKind::HouseSmall:
            case BuildingKind::Townhouse:
            case BuildingKind::Apartment:
                if (a < s.pop.size() && s.pop.home[a] != kNoBuilding && s.world.building(s.pop.home[a])->pos == p) return "your home";
                return b->kind == BuildingKind::House        ? "a house"
                       : b->kind == BuildingKind::HouseSmall ? "a small house"
                       : b->kind == BuildingKind::Townhouse  ? "a townhouse"
                                                             : "a block of flats";
            case BuildingKind::Storehouse: return "the village storehouse";
            case BuildingKind::Well: return "the well";
            case BuildingKind::Plaza: return "the plaza";
            case BuildingKind::Market: return "the market";
            case BuildingKind::TownHall: return "the town hall";
            case BuildingKind::Clinic: return "the clinic";
            case BuildingKind::School: return "the school";
            case BuildingKind::Church: return "the church";
            case BuildingKind::Sawmill: return "the sawmill";
            case BuildingKind::Quarry: return "the quarry";
            case BuildingKind::Brickworks: return "the brickworks";
            case BuildingKind::Bakery: return "the bakery";
            case BuildingKind::Restaurant: return "the restaurant";
            case BuildingKind::Shop: return "the shop";
        }
    }
    switch (s.world.at(p).terrain) {
        case Terrain::Water: return "the river";
        case Terrain::Forest: return "the forest";
        case Terrain::Field: return "the fields";
        case Terrain::Rock: return "the rocks";
        case Terrain::Bush: return "the berry bushes";
        case Terrain::Grass: break;
    }
    return "open ground";
}

std::optional<Vec2i> storehouse_pos(const WorldState& s, Vec2i from, Resource holding) {
    std::optional<Vec2i> best;
    int best_d = std::numeric_limits<int>::max();
    for (BuildingId id : s.world.storehouses()) {
        const Building& b = *s.world.building(id);
        if (!b.complete || (holding != Resource::Count && b.storage[idx(holding)] == 0)) continue;
        const int d = chebyshev(b.pos, from);
        if (d < best_d) { best_d = d; best = b.pos; }
    }
    return best;
}

const Building* site_near(const WorldState& s, Vec2i p, BuildingKind kind, int radius) {
    const Building* best = nullptr;
    int best_d = radius + 1;
    for (const auto& b : s.world.buildings()) {
        if (b.complete || b.kind != kind) continue;
        int d = chebyshev(b.pos, p);
        if (d < best_d) { best_d = d; best = &b; }
    }
    return best;
}

Validation production_start_check(const WorldState& s, AgentId a, BuildingKind kind) {
    if (is_commerce_kind(kind)) return commerce_open_check(s, a, kind);
    if (Validation v = modern_open_check(s, a, kind); !v.ok) return v;
    const auto spot = production_spot(s, kind, s.pop.pos[a]);
    if (const Building* other = spot ? site_near(s, *spot, kind, kSiteSpacing) : nullptr)
        return {false, std::format("a {} is already being built at ({},{})", to_string(other->kind), other->pos.x, other->pos.y)};
    return {};
}

bool buildable_by_people(const WorldState& s, BuildingKind k) {
    if (k == BuildingKind::Storehouse || k == BuildingKind::Well) return true;
    if (row_of(k).family == Family::Housing) return home_kind_buildable(s, k);
    if (row_of(k).family == Family::Commerce) return s.modern.active() && s.cfg.modern.commerce;
    return row_of(k).family == Family::Production && s.modern.active() && s.cfg.modern.production;
}

AgentId finish_site(WorldState& s, AgentId by, Building& site, Tick now, bool hired) {
    const bool home = row_of(site.kind).family == Family::Housing && site.kind != BuildingKind::Apartment;
    const AgentId taker = home ? assign_new_home(s, site, hired ? kNoAgent : by) : kNoAgent;
    site.complete = true;
    site.built_at = now;
    if (s.modern.active()) {
        site_built(s, site);
        open_flats(s, site);
    }
    const Vec2i spot = site.pos;
    s.memory.record(by, MemoryItem{now, MemoryKind::Built, kNoAgent, Resource::Wood, static_cast<std::int16_t>(spec_of(site.kind).wood), spot, 0.8f, 0.8f});
    ++s.counters.buildings_built;
    s.emit(SimEvent{now, EventKind::BuildingBuilt, by, site.owner, Resource::Count, static_cast<std::int32_t>(site.kind), spot, site.id, to_string(site.kind)});
    if (s.modern.active()) modern_on_built(s, site.id);
    return taker;
}

int still_needed(const Building& b, Resource r) {
    const BuildingSpec spec = spec_of(b.kind);
    int want = r == Resource::Wood ? spec.wood : r == Resource::Stone ? spec.stone : 0;
    return std::max(0, want - static_cast<int>(b.delivered[idx(r)]));
}

int labour_allowed(const Building& b) {
    const BuildingSpec spec = spec_of(b.kind);
    const int total = spec.wood + spec.stone;
    if (total == 0) return spec.labour;
    const int in = b.delivered[idx(Resource::Wood)] + b.delivered[idx(Resource::Stone)];
    return spec.labour * in / total;
}

bool site_workable(const Building& b, const Inventory& carried) {
    for (Resource r : {Resource::Wood, Resource::Stone})
        if (still_needed(b, r) > 0 && carried[idx(r)] > 0) return true;
    return b.labour < labour_allowed(b);
}

std::optional<Vec2i> free_spot_near(const WorldState& s, Vec2i p, int radius) {
    std::optional<Vec2i> best;
    int best_score = -1;
    for (int r = 0; r <= radius; ++r) {
        for (int y = -r; y <= r; ++y)
            for (int x = -r; x <= r; ++x) {
                if (std::max(std::abs(x), std::abs(y)) != r) continue;
                Vec2i q{static_cast<std::int16_t>(p.x + x), static_cast<std::int16_t>(p.y + y)};
                if (!s.world.in_bounds(q)) continue;
                const Tile& t = s.world.at(q);
                if (t.building != kNoBuilding || t.terrain == Terrain::Water || t.road != kNoRoad) continue;
                int score = 1;
                for (int ny = -1; ny <= 1; ++ny)
                    for (int nx = -1; nx <= 1; ++nx) {
                        Vec2i n{static_cast<std::int16_t>(q.x + nx), static_cast<std::int16_t>(q.y + ny)};
                        if ((nx == 0 && ny == 0) || !s.world.in_bounds(n)) continue;
                        const Tile& nt = s.world.at(n);
                        if (nt.road != kNoRoad) score += 2;
                        if (nt.building != kNoBuilding) score -= 3;  // a lane between houses, not a solid block
                    }
                if (score > best_score) { best_score = score; best = q; }
            }
        if (best && !s.cfg.world.street_plots) return best;
    }
    return best;
}

bool plantable(const WorldState& s, Vec2i p) {
    if (!s.world.in_bounds(p)) return false;
    const Tile& t = s.world.at(p);
    return t.terrain == Terrain::Grass && t.building == kNoBuilding && t.road == kNoRoad;
}

bool pavable(const WorldState& s, Vec2i p) {
    if (!s.world.in_bounds(p)) return false;
    const Tile& t = s.world.at(p);
    return t.terrain != Terrain::Water && t.building == kNoBuilding && t.road != kPaved;
}

std::vector<Vec2i> find_path(const World& w, Vec2i from, Vec2i to, int reach) {
    const int width = w.width(), height = w.height();
    const auto cells = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    // One record per cell keeps a node's cost, parent and visit stamp in the same cache line.
    struct Node {
        float g;
        std::int32_t parent;
        std::uint32_t seen;
    };
    thread_local std::vector<Node> nodes;
    thread_local std::uint32_t stamp = 0;
    if (nodes.size() != cells) {
        nodes.assign(cells, Node{0.0f, -1, 0});
        stamp = 0;
    }
    if (++stamp == 0) {
        for (auto& n : nodes) n.seen = 0;
        stamp = 1;
    }
    auto index = [width](Vec2i p) { return static_cast<std::int32_t>(p.y) * width + p.x; };
    auto at = [width](std::int32_t i) { return Vec2i{static_cast<std::int16_t>(i % width), static_cast<std::int16_t>(i / width)}; };
    auto h = [&](Vec2i p) { return 0.5f * static_cast<float>(std::max(0, chebyshev(p, to) - reach)); };

    // The heap operations std::priority_queue performs, so ties pop in the same order and paths stay identical.
    using Item = std::pair<float, std::int32_t>;
    thread_local std::vector<Item> open;
    open.clear();
    const auto push = [](float f, std::int32_t i) {
        open.emplace_back(f, i);
        std::push_heap(open.begin(), open.end(), std::greater<>{});
    };
    const std::int32_t start = index(from);
    nodes[start] = Node{0.0f, -1, stamp};
    push(h(from), start);
    const int budget = std::min(40000, 96 * (chebyshev(from, to) + 8));
    std::int32_t goal = -1;
    for (int expanded = 0; !open.empty() && expanded < budget; ++expanded) {
        std::pop_heap(open.begin(), open.end(), std::greater<>{});
        const auto [f, cur] = open.back();
        open.pop_back();
        const Vec2i p = at(cur);
        const float gcur = nodes[cur].g;
        if (f > gcur + h(p) + 1e-4f) continue;
        if (chebyshev(p, to) <= reach) { goal = cur; break; }
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = p.x + dx, ny = p.y + dy;
                if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                const Vec2i q{static_cast<std::int16_t>(nx), static_cast<std::int16_t>(ny)};
                const std::int32_t qi = index(q);
                const float cost = gcur + w.step_cost(q);
                Node& n = nodes[qi];
                if (n.seen == stamp && cost >= n.g) continue;
                n = Node{cost, cur, stamp};
                push(cost + h(q), qi);
            }
    }
    std::vector<Vec2i> out;
    if (goal < 0) {
        // Out of search budget: head straight for it, as before roads existed.
        Vec2i p = from;
        while (chebyshev(p, to) > reach && out.size() < 512) {
            p = step_toward(p, to, 1);
            out.push_back(p);
        }
        std::reverse(out.begin(), out.end());
        return out;
    }
    for (std::int32_t i = goal; i != start; i = nodes[i].parent) out.push_back(at(i));
    return out;
}


std::optional<Vec2i> nearest_source(const WorldState& s, AgentId a, Resource r) {
    Vec2i me = s.pop.pos[a];
    std::optional<Vec2i> best = best_tile_near(s, me, r, r == Resource::Fiber ? 6 : kResourceSightRadius);
    int best_d = best ? chebyshev(*best, me) : (1 << 30);
    if (r == Resource::Water && s.modern.active() && s.pop.home[a] != kNoBuilding) {
        const Vec2i tap = s.world.building(s.pop.home[a])->pos;
        if (chebyshev(tap, me) < best_d) { best_d = chebyshev(tap, me); best = tap; }
    }
    for (const auto& p : s.memory.of(a).places) {
        bool match = (p.kind == PlaceKind::Resource && p.resource == r) || (r == Resource::Water && p.kind == PlaceKind::Well);
        if (!match) continue;
        int d = chebyshev(p.pos, me);
        if (d < best_d) { best_d = d; best = p.pos; }
    }
    return best;
}

bool close_family(const Population& pop, AgentId a, AgentId b) {
    auto parent_of = [&](AgentId p, AgentId c) { return pop.mother[c] == p || pop.father[c] == p; };
    if (parent_of(a, b) || parent_of(b, a)) return true;
    auto shared = [](AgentId x, AgentId y) { return x != kNoAgent && x == y; };
    return shared(pop.mother[a], pop.mother[b]) || shared(pop.father[a], pop.father[b]);
}

bool pair_allowed(const WorldState& s, AgentId a, AgentId b) {
    const auto& pop = s.pop;
    if (a == b || b >= pop.size() || !pop.alive[b]) return false;
    if (pop.partner[a] != kNoAgent || pop.partner[b] != kNoAgent) return false;
    if (pop.stage(a) < LifeStage::Adult || pop.stage(b) < LifeStage::Adult || close_family(pop, a, b)) return false;
    if (s.modern.active() && (!attracted(pop, a, b) || !attracted(pop, b, a))) return false;
    const auto* ab = s.social.find(a, b);
    const auto* ba = s.social.find(b, a);
    return ab && ba && ab->affinity >= kPairAffinity && ab->trust >= kPairTrust && ba->affinity >= kPairAffinity &&
           ba->trust >= kPairTrust;
}

std::vector<AgentId> who_moves_with(const WorldState& s, AgentId a) {
    const auto& pop = s.pop;
    std::vector<AgentId> out;
    for (AgentId m = 0; m < pop.size(); ++m) {
        if (!pop.alive[m] || pop.home[m] != pop.home[a] || pop.flat[m] != pop.flat[a]) continue;
        if (m == a || m == pop.partner[a] || (pop.stage(m) < LifeStage::Adult && (pop.mother[m] == a || pop.father[m] == a))) out.push_back(m);
    }
    return out;
}

std::vector<AgentId> move_household(WorldState& s, AgentId a, BuildingId home, std::uint8_t flat) {
    auto& pop = s.pop;
    Building& to = *s.world.building(home);
    const bool flats = row_of(to.kind).flats > 1;
    assert(flat < row_of(to.kind).flats);
    const std::uint8_t into = flats ? flat : 0;
    std::vector<AgentId> moved = who_moves_with(s, a);
    for (AgentId m : moved) {
        pop.home[m] = home;
        pop.flat[m] = into;
        s.memory.observe_place(m, KnownPlace{to.pos, PlaceKind::Home, Resource::Count, 0, s.now(), kNoAgent, 1.0f});
    }
    if (!flats) to.owner = a;
    return moved;
}

int residents(const WorldState& s, BuildingId home, std::uint8_t flat) {
    if (home == kNoBuilding) return 0;
    int n = 0;
    for (AgentId a = 0; a < s.pop.size(); ++a) n += s.pop.alive[a] && s.pop.home[a] == home && s.pop.flat[a] == flat;
    return n;
}

int home_capacity(const WorldState& s, BuildingId home) {
    const Building* b = s.modern.active() ? s.world.building(home) : nullptr;
    if (!b) return s.cfg.life.household_cap;
    const BuildingRow& row = row_of(b->kind);
    return row.family == Family::Housing ? row.residents / row.flats : s.cfg.life.household_cap;
}

std::vector<std::uint32_t> flat_slots(const World& w) {
    std::vector<std::uint32_t> base;
    base.reserve(w.buildings().size() + 1);
    std::uint32_t n = 0;
    for (const auto& b : w.buildings()) {
        base.push_back(n);
        n += row_of(b.kind).flats;
    }
    base.push_back(n);
    return base;
}

Validation validate(const WorldState& s, AgentId a, const Decision& d) {
    const auto& pop = s.pop;
    if (a >= pop.size() || !pop.alive[a]) return {false, "actor not alive"};
    const auto& inv = pop.inventory[a];
    if (pop.stage(a) == LifeStage::Infant) return {false, "too young to act"};
    if (modern_action(d.action)) return modern_validate(s, a, d);
    if (pop.stage(a) == LifeStage::Child &&
        (d.action == ActionType::PairUp || d.action == ActionType::Build || d.action == ActionType::FormGroup ||
         d.action == ActionType::ProposeTrade || d.action == ActionType::BuildRoad || d.action == ActionType::Plant))
        return {false, "too young for that"};

    if (needs_target(d.action)) {
        if (d.target == a) return {false, "cannot target self"};
        if (!visible(s, a, d.target)) return {false, "target not in sight"};
        if (s.pop.action[d.target].type == ActionType::Sleep && d.action != ActionType::Give)
            return {false, "target is asleep"};
    }
    if (is_message(d.action) && s.cfg.communication.limited &&
        pop.messages_today[a] >= s.cfg.communication.max_messages_per_day)
        return {false, "daily message limit reached"};

    switch (d.action) {
        case ActionType::Idle: case ActionType::Explore: case ActionType::Rest: case ActionType::Sleep:
            return {};
        case ActionType::MoveTo:
            if (!d.has_place || !s.world.in_bounds(d.place)) return {false, "unknown place"};
            if (d.place == pop.pos[a]) return {false, "already there"};
            return {};
        case ActionType::Gather:
            if (d.resource == Resource::Count) return {false, "no resource"};
            if (inventory_total(inv) >= kCarryCap) return {false, "carrying too much"};
            if (!nearest_source(s, a, d.resource)) return {false, "no known source of " + std::string(resource_name(d.resource))};
            return {};
        case ActionType::Eat:
            if (inv[idx(Resource::Food)] == 0 && bread_carried(s, a) == 0) return {false, "no food in inventory"};
            return {};
        case ActionType::Drink:
            if (inv[idx(Resource::Water)] == 0 && !nearest_source(s, a, Resource::Water)) return {false, "no water known"};
            return {};
        case ActionType::Talk:
            return {};
        case ActionType::ShareInfo: {
            const auto& ps = s.memory.of(a).places;
            bool any = std::any_of(ps.begin(), ps.end(), [](const KnownPlace& p) { return p.kind == PlaceKind::Resource; });
            if (!any) return {false, "nothing to share"};
            return {};
        }
        case ActionType::ProposeTrade:
            if (d.offer_resource == Resource::Count || d.request_resource == Resource::Count) return {false, "trade needs resources"};
            if (d.offer_resource == d.request_resource) return {false, "trade of same resource"};
            if (d.offer_amount < 1 || d.offer_amount > 10 || d.request_amount < 1 || d.request_amount > 10)
                return {false, "trade amounts must be 1..10"};
            if (inv[idx(d.offer_resource)] < d.offer_amount) return {false, "not enough to offer"};
            if (s.proposals.open_count_from(a) >= 2) return {false, "too many open proposals"};
            return {};
        case ActionType::AcceptTrade: case ActionType::RejectTrade:
            if (!s.proposals.first_open_for(a)) return {false, "no pending proposal"};
            return {};
        case ActionType::Give:
            if (d.resource == Resource::Count || inv[idx(d.resource)] == 0) return {false, "nothing of that to give"};
            return {};
        case ActionType::AskHelp:
            if (d.resource == Resource::Count) return {false, "help needs a resource"};
            if (s.proposals.open_count_from(a) >= 2) return {false, "too many open requests"};
            return {};
        case ActionType::Deposit:
            if (!storehouse_pos(s, s.pop.pos[a])) return {false, "no storehouse"};
            if (d.resource == Resource::Count || inv[idx(d.resource)] == 0) return {false, "nothing to deposit"};
            return {};
        case ActionType::Take: {
            auto sp = storehouse_pos(s, s.pop.pos[a]);
            if (!sp) return {false, "no storehouse"};
            if (d.resource == Resource::Count) return {false, "no resource"};
            if (!storehouse_pos(s, s.pop.pos[a], d.resource)) return {false, "storehouse has none"};
            if (inventory_total(inv) >= kCarryCap) return {false, "carrying too much"};
            return {};
        }
        case ActionType::FormGroup:
            if (d.purpose == GroupPurpose::Count) return {false, "group needs a purpose"};
            if (s.groups.groups_of(a).size() >= GroupRegistry::kMaxGroupsPerAgent) return {false, "already in max groups"};
            return {};
        case ActionType::JoinGroup: {
            const Group* g = s.groups.get(d.group);
            if (!g || !g->active) return {false, "unknown group"};
            if (s.groups.is_member(d.group, a)) return {false, "already a member"};
            if (s.groups.groups_of(a).size() >= GroupRegistry::kMaxGroupsPerAgent) return {false, "already in max groups"};
            bool member_near = std::any_of(g->members.begin(), g->members.end(), [&](AgentId m) { return visible(s, a, m); });
            if (!member_near) return {false, "no member of that group nearby"};
            return {};
        }
        case ActionType::LeaveGroup:
            if (!s.groups.is_member(d.group, a)) return {false, "not a member"};
            return {};
        case ActionType::Build: {
            if (!buildable_by_people(s, d.build_kind)) return {false, "cannot build that"};
            const Vec2i at = d.has_place ? d.place : pop.pos[a];
            if (!s.world.in_bounds(at)) return {false, "unknown place"};
            const bool brick = row_of(d.build_kind).cost.brick > 0;
            if (const Building* site = brick ? nullptr : site_near(s, at, d.build_kind, d.has_place ? 1 : 2)) {
                if (row_of(site->kind).family == Family::Production) return {false, std::format("the {} site is built by the village builder", to_string(site->kind))};
                if (!site_workable(*site, inv))
                    return {false, std::format("the {} site needs {} wood and {} stone first", to_string(site->kind),
                                               still_needed(*site, Resource::Wood), still_needed(*site, Resource::Stone))};
                return {};
            }
            if (d.has_place) return {false, std::format("no unfinished {} there", to_string(d.build_kind))};
            if (is_enterprise_kind(d.build_kind)) return production_start_check(s, a, d.build_kind);
            const bool modern_home = modern_housing_build(s, d.build_kind);
            const BuildingSpec spec = spec_of(d.build_kind);
            const bool brings = (spec.wood > 0 && inv[idx(Resource::Wood)] > 0) || (spec.stone > 0 && inv[idx(Resource::Stone)] > 0);
            // In the modern village the owner's money buys the materials.
            if (!brings && !modern_home) return {false, std::format("a new {} needs wood or stone to start", to_string(d.build_kind))};
            if (row_of(d.build_kind).family == Family::Housing)
                for (const auto& b : s.world.buildings())
                    if (!b.complete && row_of(b.kind).family == Family::Housing && row_of(b.kind).flats < 2 && b.owner == a)
                        return {false, std::format("you already started a house at ({},{})", b.pos.x, b.pos.y)};
            // Blocks follow apartment_start_check alone, so a stalled block nearby does not hold back the next one.
            if (const Building* other = brick ? nullptr : site_near(s, at, d.build_kind, kSiteSpacing))
                return {false, std::format("a {} is already being built at ({},{})", to_string(other->kind), other->pos.x, other->pos.y)};
            if (modern_home) {
                if (Validation v = d.build_kind == BuildingKind::Apartment ? apartment_start_check(s, a) : home_afford_check(s, a, d.build_kind); !v.ok)
                    return v;
                if (!housing_lot(s, at)) return {false, std::string(kNoLotReason)};
            } else if (!free_spot_near(s, at, 2)) {
                return {false, "no free ground to build on"};
            }
            return {};
        }
        case ActionType::BuildRoad: {
            if (inv[idx(Resource::Stone)] < kRoadStone) return {false, std::format("a road needs {} stone", kRoadStone)};
            if (!pavable(s, d.has_place ? d.place : pop.pos[a])) return {false, "cannot pave there"};
            return {};
        }
        case ActionType::Plant:
            if (inv[idx(Resource::Food)] == 0) return {false, "sowing needs food to sow"};
            if (!plantable(s, d.has_place ? d.place : pop.pos[a])) return {false, "cannot sow there"};
            return {};
        case ActionType::PairUp:
            if (pop.partner[a] != kNoAgent) return {false, "already has a partner"};
            if (pop.partner[d.target] != kNoAgent) return {false, "they already have a partner"};
            if (pop.stage(d.target) < LifeStage::Adult) return {false, "they are too young"};
            if (close_family(pop, a, d.target)) return {false, "close family"};
            if (!pair_allowed(s, a, d.target)) return {false, "not close enough to each other yet"};
            return {};
        case ActionType::Count:
            break;
        default:
            break;
    }
    return {false, "unknown action"};
}

void begin_action(WorldState& s, AgentId a, const Decision& d) {
    auto& st = s.pop.action[a];
    st = ActionState{};
    st.type = d.action;
    st.decision = d;
    st.started = s.now();
    st.target = d.target;
    st.resource = d.resource;
    st.amount = d.amount;
    st.ticks_left = static_cast<std::uint16_t>(duration_of(d.action));
    st.phase = ActionPhase::Perform;
    const Vec2i me = s.pop.pos[a];

    auto approach = [&](Vec2i dest) {
        st.dest = dest;
        st.phase = chebyshev(me, dest) <= 0 ? ActionPhase::Perform : ActionPhase::Approach;
    };

    switch (d.action) {
        case ActionType::MoveTo:
            approach(d.place);
            break;
        case ActionType::Explore: {
            // Per-agent stream: the outcome must not depend on the order decisions are applied within a tick.
            Rng local(mix_seed(s.cfg.simulation.seed, a), s.now() + 7);
            int ang = static_cast<int>(local.below(8));
            static constexpr int dx[] = {1, 1, 0, -1, -1, -1, 0, 1}, dy[] = {0, 1, 1, 1, 0, -1, -1, -1};
            int dist = local.range(10, 20);
            Vec2i dest{static_cast<std::int16_t>(std::clamp(me.x + dx[ang] * dist, 0, s.world.width() - 1)),
                       static_cast<std::int16_t>(std::clamp(me.y + dy[ang] * dist, 0, s.world.height() - 1))};
            approach(dest);
            break;
        }
        case ActionType::Gather:
            approach(*nearest_source(s, a, d.resource));
            break;
        case ActionType::Drink:
            if (s.pop.inventory[a][idx(Resource::Water)] == 0) approach(*nearest_source(s, a, Resource::Water));
            break;
        case ActionType::Sleep:
            if (auto h = s.pop.home[a]; h != kNoBuilding && chebyshev(s.world.building(h)->pos, me) <= 30)
                approach(s.world.building(h)->pos);
            break;
        case ActionType::Deposit: case ActionType::Take:
            approach(*storehouse_pos(s, me, d.action == ActionType::Take ? d.resource : Resource::Count));
            break;
        case ActionType::Build: {
            const Vec2i at = d.has_place ? d.place : me;
            const Building* site = site_near(s, at, d.build_kind, d.has_place ? 1 : 2);
            const auto lot = !site && !d.has_place && modern_housing_build(s, d.build_kind) ? housing_lot(s, at) : std::nullopt;
            approach(site ? site->pos : lot.value_or(at));
            break;
        }
        case ActionType::BuildRoad: case ActionType::Plant:
            approach(d.has_place ? d.place : me);
            break;
        case ActionType::Talk: case ActionType::ShareInfo: case ActionType::ProposeTrade:
        case ActionType::Give: case ActionType::AskHelp: case ActionType::PairUp:
            st.dest = s.pop.pos[d.target];
            st.phase = chebyshev(me, st.dest) <= reach_of(d.action) ? ActionPhase::Perform : ActionPhase::Approach;
            break;
        case ActionType::AcceptTrade: case ActionType::RejectTrade:
            st.proposal = s.proposals.first_open_for(a)->id;
            break;
        default:
            if (Vec2i dest; modern_action(d.action) && modern_destination(s, a, d, dest)) approach(dest);
            break;
    }
    if (is_message(d.action)) ++s.pop.messages_today[a];
    ++s.counters.actions_started;
    ++s.counters.by_action[static_cast<std::size_t>(d.action)];
}

void tick_needs(WorldState& s) {
    auto& pop = s.pop;
    const bool night = s.world.clock.is_night();
    const bool weather = weather_on(s);
    const float temperature = weather ? air_temperature(s) : 0.0f;
    const float open_air = weather ? exposure(s.world.weather.sky, temperature) : 0.0f;
    const float frost = std::clamp(-temperature / 10.0f, 0.0f, 1.0f);
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.alive[a]) continue;
        auto& n = pop.needs[a];
        const bool sleeping = pop.action[a].type == ActionType::Sleep && pop.action[a].phase == ActionPhase::Perform;
        const bool at_home = pop.home[a] != kNoBuilding && chebyshev(s.world.building(pop.home[a])->pos, pop.pos[a]) <= 1;
        n.hunger = std::min(100.0f, n.hunger + 0.55f);
        n.thirst = std::min(100.0f, n.thirst + 0.8f);
        if (!sleeping) n.fatigue = std::min(100.0f, n.fatigue + 0.45f);
        n.loneliness = std::min(100.0f, n.loneliness + 0.15f + 0.2f * pop.personality[a].get(Trait::Extraversion));
        n.safety = std::clamp(n.safety + ((night && !at_home) ? 0.5f : -1.0f), 0.0f, 100.0f);

        float& hp = pop.health[a];
        if (n.hunger >= 95.0f) hp -= 0.6f;
        if (n.thirst >= 95.0f) hp -= 0.6f;
        if (n.hunger < 70.0f && n.thirst < 70.0f) hp = std::min(100.0f, hp + 0.05f);
        // Out in the open the weather wears on people: tiring, dispiriting, and below freezing it hurts.
        float exposed = 0.0f;
        if (open_air > 0.0f && !at_home && s.world.at(pop.pos[a]).building == kNoBuilding) {
            exposed = open_air;
            n.fatigue = std::min(100.0f, n.fatigue + 0.15f * exposed);
            hp -= 0.1f * frost;
            modern_exposure(s, a, exposed);
        }

        auto& e = pop.emotions[a];
        float worst = n.max() / 100.0f;
        float mean = (n.hunger + n.thirst + n.fatigue + n.loneliness + n.safety) / 500.0f;
        float neuro = pop.personality[a].get(Trait::Neuroticism);
        e.stress = 0.95f * e.stress + 0.05f * std::min(1.0f, worst * (0.6f + 0.6f * neuro));
        e.happiness = 0.95f * e.happiness + 0.05f * std::clamp(1.0f - mean - 0.3f * e.frustration - 0.25f * exposed, 0.0f, 1.0f);
        e.fear = 0.9f * e.fear + 0.1f * std::clamp((100.0f - hp) / 100.0f + n.safety / 200.0f, 0.0f, 1.0f);
        e.anger *= 0.985f;
        e.frustration *= 0.98f;

        if (hp <= 0.0f) {
            hp = 0.0f;
            die(s, a, n.thirst >= n.hunger ? Resource::Water : Resource::Food, "starvation or dehydration");
        }
    }
}

void die(WorldState& s, AgentId a, Resource cause, std::string note) {
    auto& pop = s.pop;
    mind_death(s, a, cause != Resource::Count);
    modern_on_death(s, a);
    for (AgentId kin : {pop.partner[a], pop.mother[a], pop.father[a]})
        if (kin != kNoAgent && pop.alive[kin]) mind_reward(s, kin, RewardVector{}.with(Drive::Family, -0.8f));
    for (AgentId c = 0; c < pop.size(); ++c)
        if (pop.alive[c] && c != a && (pop.mother[c] == a || pop.father[c] == a)) mind_reward(s, c, RewardVector{}.with(Drive::Family, -0.8f));
    pop.health[a] = 0.0f;
    pop.alive[a] = 0;
    pop.died_at[a] = s.now();
    pop.awaiting[a] = 0;
    pop.pregnant_since[a] = kNever;
    pop.path[a].clear();
    if (AgentId p = pop.partner[a]; p != kNoAgent) {
        pop.partner[p] = kNoAgent;
        pop.partner[a] = kNoAgent;
    }
    s.groups.remove_agent(a);
    ++s.counters.deaths;
    if (pop.stage(a) == LifeStage::Infant) ++s.counters.infant_deaths;
    s.emit(SimEvent{s.now(), EventKind::Death, a, kNoAgent, cause, 0, pop.pos[a], 0, std::move(note)});
    // Belongings stay in the household, or the storehouse, so the ledger holds.
    Building* keep = pop.home[a] != kNoBuilding ? s.world.building(pop.home[a]) : nullptr;
    if (!keep)
        if (auto sp = storehouse_pos(s, pop.pos[a])) keep = s.world.building(s.world.at(*sp).building);
    if (keep)
        for (std::size_t r = 0; r < kResourceCount; ++r) {
            keep->storage[r] = static_cast<std::uint16_t>(std::min(65535, keep->storage[r] + pop.inventory[a][r]));
            pop.inventory[a][r] = 0;
        }
    s.grid.for_each_in_radius(pop.pos[a], kPerceptionRadius, [&](AgentId w) {
        if (w != a && pop.alive[w])
            s.memory.record(w, MemoryItem{s.now(), MemoryKind::SawDeath, a, cause, 0, pop.pos[a], 0.9f, -0.9f});
    });
}

void perceive(WorldState& s, AgentId a) {
    const Vec2i me = s.pop.pos[a];
    const int r = kResourceSightRadius;
    for (int y = me.y - r; y <= me.y + r; ++y)
        for (int x = me.x - r; x <= me.x + r; ++x) {
            Vec2i p{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (!s.world.in_bounds(p)) continue;
            const auto& t = s.world.at(p);
            if (const Building* b = s.world.building_at(p); b && b->kind >= BuildingKind::Market) continue;
            if (const Building* b = s.world.building_at(p); b && b->kind != BuildingKind::House && b->complete) {
                PlaceKind k = b->kind == BuildingKind::Storehouse ? PlaceKind::Storehouse
                            : b->kind == BuildingKind::Well ? PlaceKind::Well : PlaceKind::Plaza;
                s.memory.observe_place(a, KnownPlace{p, k, Resource::Count, 0, s.now(), kNoAgent, 1.0f});
                continue;
            }
            Resource res = terrain_resource(t.terrain);
            if (res == Resource::Count || res == Resource::Fiber || t.amount < 2) continue;
            bool is_new = s.memory.observe_place(a, KnownPlace{p, PlaceKind::Resource, res, t.amount, s.now(), kNoAgent, 1.0f});
            if (is_new) {
                ++s.counters.discoveries;
                s.memory.record(a, MemoryItem{s.now(), MemoryKind::FoundResource, kNoAgent, res, static_cast<std::int16_t>(t.amount), p, 0.4f, 0.3f});
            }
        }
    // Own eyes outrank hearsay and old sightings: a believed source in plain view with nothing left around it is dropped.
    std::erase_if(s.memory.of(a).places, [&](const KnownPlace& k) {
        if (k.kind != PlaceKind::Resource || chebyshev(k.pos, me) > r) return false;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                Vec2i q{static_cast<std::int16_t>(k.pos.x + dx), static_cast<std::int16_t>(k.pos.y + dy)};
                if (s.world.in_bounds(q) && terrain_resource(s.world.at(q).terrain) == k.resource && s.world.at(q).amount >= 2) return false;
            }
        return true;
    });
    // One new stranger per cooldown, each at most once a day: a crowd must not flood episodic memory or turn
    // every perception into a deliberation.
    const auto& ep = s.memory.of(a).episodic;
    bool noticed_one = std::any_of(ep.begin(), ep.end(), [&](const MemoryItem& m) {
        return m.kind == MemoryKind::NoticedStranger && s.now() - m.tick < static_cast<Tick>(kStrangerNoticeCooldownTicks);
    });
    s.grid.for_each_in_radius(me, kPerceptionRadius, [&](AgentId b) {
        if (noticed_one || b == a || s.social.find(a, b)) return;
        bool noticed = std::any_of(ep.begin(), ep.end(), [&](const MemoryItem& m) {
            return m.kind == MemoryKind::NoticedStranger && m.other == b && s.now() - m.tick < kTicksPerDay;
        });
        if (noticed) return;
        s.memory.record(a, MemoryItem{s.now(), MemoryKind::NoticedStranger, b, Resource::Count, 0, s.pop.pos[b], 0.1f, 0.0f});
        raise_trigger(s.pop, a, Trigger::Stranger);
        noticed_one = true;
    });
}

void tick_actions(WorldState& s, std::vector<std::pair<AgentId, Trigger>>& ready) {
    auto& pop = s.pop;
    for (AgentId a = 0; a < pop.size(); ++a) {
        if (!pop.can_decide(a) || pop.awaiting[a]) continue;
        auto& st = pop.action[a];

        bool critical = pop.needs[a].hunger >= 85.0f || pop.needs[a].thirst >= 85.0f;
        if (critical && (st.type == ActionType::Sleep || st.type == ActionType::Rest)) {
            set_outcome(s, a, "woke up: urgent need");
            st = ActionState{};
            raise_trigger(pop, a, Trigger::Critical);
        }
        if (pop.pending_trigger[a] == Trigger::Proposal && interruptible(st.type) && st.type != ActionType::Idle) {
            set_outcome(s, a, "interrupted by a proposal");
            st = ActionState{};
        }

        if (st.type == ActionType::Idle && st.phase == ActionPhase::None) {
            ready.emplace_back(a, pop.pending_trigger[a] == Trigger::None ? Trigger::Idle : pop.pending_trigger[a]);
            continue;
        }

        if (st.phase == ActionPhase::Approach) {
            if (needs_target(st.type)) {
                if (!pop.alive[st.target] || chebyshev(pop.pos[a], pop.pos[st.target]) > 2 * kPerceptionRadius) {
                    fail(s, a, "lost sight of target");
                    continue;
                }
                st.dest = pop.pos[st.target];
            }
            int reach = needs_target(st.type) ? reach_of(st.type) : 0;
            if (chebyshev(pop.pos[a], st.dest) > reach) advance(s, a, st.dest, reach);
            if (chebyshev(pop.pos[a], st.dest) <= reach) {
                st.phase = ActionPhase::Perform;
                if (st.type == ActionType::MoveTo) { complete(s, a); continue; }
            }
            continue;
        }

        if (st.type == ActionType::Sleep) {
            bool at_home = pop.home[a] != kNoBuilding && chebyshev(s.world.building(pop.home[a])->pos, pop.pos[a]) <= 1;
            auto& n = pop.needs[a];
            n.fatigue = std::max(0.0f, n.fatigue - (at_home ? 5.0f : 3.0f));
            bool morning = !s.world.clock.is_night();
            if (n.fatigue < 5.0f || (morning && n.fatigue < 30.0f) || st.ticks_left <= 1) { complete(s, a); continue; }
        }
        if (st.type == ActionType::Rest) pop.needs[a].fatigue = std::max(0.0f, pop.needs[a].fatigue - 3.0f);

        if (st.ticks_left > 0) --st.ticks_left;
        if (st.ticks_left == 0) complete(s, a);
    }
}

namespace {

void complete(WorldState& s, AgentId a) {
    auto& pop = s.pop;
    auto& st = pop.action[a];
    auto& inv = pop.inventory[a];
    const Tick now = s.now();
    const Decision& d = st.decision;

    if (modern_action(st.type)) {
        // A shift that began in working hours may end after them; the handler checks what still matters.
        if (st.type != ActionType::Work)
            if (auto v = validate(s, a, d); !v.ok) {
                if (const auto good = good_of_item(d.item); good && st.type == ActionType::Buy && commerce_sold_out(s, *good))
                    commerce_missed(s, a, *good);
                fail(s, a, v.why);
                return;
            }
        modern_complete(s, a);
        return;
    }
    // Re-check preconditions that may have changed while approaching.
    if (st.type != ActionType::MoveTo && st.type != ActionType::Explore && st.type != ActionType::Sleep &&
        st.type != ActionType::Rest && st.type != ActionType::Idle && st.type != ActionType::Gather &&
        st.type != ActionType::Drink && st.type != ActionType::AcceptTrade && st.type != ActionType::RejectTrade) {
        if (auto v = validate(s, a, d); !v.ok) {
            note_refusal(s, v.why);
            fail(s, a, v.why);
            return;
        }
    }

    switch (st.type) {
        case ActionType::Idle:
            succeed(s, a, RewardVector{}, "waited");
            return;
        case ActionType::MoveTo:
            perceive(s, a);
            succeed(s, a, RewardVector{}.with(Drive::Achievement, 0.05f), "arrived at " + place_name(s, a, pop.pos[a]));
            return;
        case ActionType::Explore: {
            auto before = s.memory.of(a).places.size();
            perceive(s, a);
            auto found = s.memory.of(a).places.size() - std::min(before, s.memory.of(a).places.size());
            succeed(s, a, RewardVector{}.with(Drive::Knowledge, std::min(1.0f, 0.3f * static_cast<float>(found))), std::format("explored, {} new places", found));
            return;
        }
        case ActionType::Gather: {
            if (const auto& w = s.cfg.world; w.law_change_day > 0 && s.world.clock.day() >= w.law_change_day &&
                                             parse_resource(w.law_change_resource) == st.resource) {
                fail(s, a, std::string(resource_name(st.resource)) + " would not come loose");
                return;
            }
            if (st.resource == Resource::Water && modern_tap_at(s, a)) {
                const int room = kCarryCap - inventory_total(inv);
                const auto got = static_cast<std::uint16_t>(std::max(0, std::min(3, room)));
                inv[idx(Resource::Water)] = static_cast<std::uint16_t>(inv[idx(Resource::Water)] + got);
                s.ledger.imported[idx(Resource::Water)] += got;
                st.amount = got;
                succeed(s, a, RewardVector{}.with(Drive::Wealth, static_cast<float>(got) / 3.0f), std::format("filled {} water at the tap", got));
                return;
            }
            auto tile = best_tile_near(s, pop.pos[a], st.resource, 1);
            if (!tile) {
                s.memory.forget_place(a, st.dest, st.resource);
                s.memory.record(a, MemoryItem{now, MemoryKind::SourceDepleted, kNoAgent, st.resource, 0, st.dest, 0.5f, -0.5f});
                fail(s, a, std::string(resource_name(st.resource)) + " source was empty");
                return;
            }
            auto& t = s.world.at(*tile);
            float skill = pop.skills[a].gather[idx(st.resource)];
            int want = 1 + static_cast<int>(skill * 2.0f + 0.5f) + (st.resource == Resource::Water ? 2 : 0);
            int room = kCarryCap - inventory_total(inv);
            auto got = static_cast<std::uint16_t>(std::max(0, std::min({want, static_cast<int>(t.amount), room})));
            t.amount = static_cast<std::uint16_t>(t.amount - got);
            inv[idx(st.resource)] = static_cast<std::uint16_t>(inv[idx(st.resource)] + got);
            pop.skills[a].gather[idx(st.resource)] = std::min(1.0f, skill + 0.02f);
            s.memory.observe_place(a, KnownPlace{*tile, PlaceKind::Resource, st.resource, t.amount, now, kNoAgent, 1.0f});
            if (t.amount == 0) s.memory.forget_place(a, *tile, st.resource);
            st.amount = got;
            succeed(s, a, RewardVector{}.with(Drive::Wealth, static_cast<float>(got) / 3.0f), std::format("gathered {} {}", got, resource_name(st.resource)));
            return;
        }
        case ActionType::Eat: {
            const bool bread = eat_bread(s, a);
            if (!bread) {
                --inv[idx(Resource::Food)];
                s.ledger.consumed[idx(Resource::Food)] += 1;
            }
            float before = pop.needs[a].hunger;
            pop.needs[a].hunger = std::max(0.0f, before - 35.0f);
            s.memory.record(a, MemoryItem{now, MemoryKind::Ate, kNoAgent, Resource::Food, 1, pop.pos[a], 0.1f, 0.3f});
            succeed(s, a, RewardVector{}.with(Drive::Survival, (before - pop.needs[a].hunger) / 35.0f), bread ? "ate 1 bread" : "ate 1 food");
            return;
        }
        case ActionType::Drink: {
            if (inv[idx(Resource::Water)] > 0) {
                --inv[idx(Resource::Water)];
            } else if (modern_tap_at(s, a)) {
                s.ledger.imported[idx(Resource::Water)] += 1;
            } else {
                auto tile = best_tile_near(s, pop.pos[a], Resource::Water, 1);
                if (!tile) { fail(s, a, "no water here"); return; }
                auto& t = s.world.at(*tile);
                --t.amount;
            }
            s.ledger.consumed[idx(Resource::Water)] += 1;
            float before = pop.needs[a].thirst;
            pop.needs[a].thirst = std::max(0.0f, before - 40.0f);
            s.memory.record(a, MemoryItem{now, MemoryKind::Drank, kNoAgent, Resource::Water, 1, pop.pos[a], 0.1f, 0.3f});
            succeed(s, a, RewardVector{}.with(Drive::Survival, (before - pop.needs[a].thirst) / 40.0f), "drank");
            return;
        }
        case ActionType::Rest:
            succeed(s, a, RewardVector{}.with(Drive::Comfort, 0.2f), "rested");
            return;
        case ActionType::Sleep:
            s.memory.record(a, MemoryItem{now, MemoryKind::Slept, kNoAgent, Resource::Count, 0, pop.pos[a], 0.05f, 0.2f});
            succeed(s, a, RewardVector{}.with(Drive::Comfort, 0.5f), std::format("slept, fatigue {:.0f}", pop.needs[a].fatigue));
            return;
        case ActionType::Talk: {
            AgentId b = st.target;
            bool first = s.social.find(a, b) == nullptr;
            float compat = personality_compat(pop.personality[a], pop.personality[b]);
            float noise = (s.rng.unit() - 0.5f) * 0.1f;
            float aff = (compat - 0.6f) * 0.25f + 0.05f * pop.personality[b].get(Trait::Agreeableness) + noise;
            float aff_b = (compat - 0.6f) * 0.25f + 0.05f * pop.personality[a].get(Trait::Agreeableness) + noise;
            relate_both(s, a, b, {0.1f, 0.02f, aff, false, false}, {0.1f, 0.02f, aff_b, false, false});
            float relief_a = 10.0f + 15.0f * pop.personality[a].get(Trait::Extraversion);
            float relief_b = 10.0f + 15.0f * pop.personality[b].get(Trait::Extraversion);
            pop.needs[a].loneliness = std::max(0.0f, pop.needs[a].loneliness - relief_a);
            pop.needs[b].loneliness = std::max(0.0f, pop.needs[b].loneliness - relief_b);
            pop.skills[a].social = std::min(1.0f, pop.skills[a].social + 0.01f);
            MemoryKind k = first ? MemoryKind::MetStranger : MemoryKind::Talked;
            s.memory.record(a, MemoryItem{now, k, b, Resource::Count, 0, pop.pos[a], first ? 0.5f : 0.2f, aff});
            s.memory.record(b, MemoryItem{now, k, a, Resource::Count, 0, pop.pos[b], first ? 0.5f : 0.2f, aff_b});
            ++s.counters.talks;
            s.emit(SimEvent{now, EventKind::Talk, a, b, Resource::Count, 0, pop.pos[a], 0, d.reason});
            mind_conversation(s, a, b);
            modern_conversation(s, a, b, 1.0f);
            modern_conversation(s, b, a, 1.0f);
            succeed(s, a, RewardVector{}.with(Drive::Belonging, relief_a / 25.0f + aff), std::format("talked with #{} (affinity {:+.2f})", b, aff));
            return;
        }
        case ActionType::ShareInfo: {
            AgentId b = st.target;
            const auto* rel = s.social.find(b, a);
            float trust = rel ? rel->trust : 0.0f;
            std::vector<KnownPlace> share;
            for (const auto& p : s.memory.of(a).places)
                if (p.kind == PlaceKind::Resource && (d.resource == Resource::Count || p.resource == d.resource)) share.push_back(p);
            std::sort(share.begin(), share.end(), [](const KnownPlace& x, const KnownPlace& y) { return x.last_amount > y.last_amount; });
            if (share.size() > 3) share.resize(3);
            int learned = 0;
            for (auto p : share) {
                p.source = a;
                p.confidence = std::clamp(p.confidence * (0.5f + 0.5f * (trust + 1.0f) / 2.0f), 0.1f, 0.9f);
                if (s.memory.observe_place(b, p)) ++learned;
            }
            s.counters.places_learned_from_others += static_cast<std::uint64_t>(learned);
            relate_both(s, a, b, {0.05f, 0.0f, 0.02f, true, false}, {0.05f, 0.06f, 0.04f, true, false});
            s.memory.record(a, MemoryItem{now, MemoryKind::SharedInfo, b, d.resource, static_cast<std::int16_t>(share.size()), pop.pos[a], 0.25f, 0.2f});
            s.memory.record(b, MemoryItem{now, MemoryKind::ReceivedInfo, a, d.resource, static_cast<std::int16_t>(learned), pop.pos[b], 0.45f, 0.4f});
            if (learned > 0) raise_trigger(pop, b, Trigger::NewInfo);
            ++s.counters.info_shared;
            s.emit(SimEvent{now, EventKind::InfoShared, a, b, d.resource, learned, pop.pos[a], 0, d.reason});
            succeed(s, a, RewardVector{}.with(Drive::Altruism, 0.15f).with(Drive::Belonging, 0.05f), std::format("shared {} places with #{} ({} new to them)", share.size(), b, learned));
            return;
        }
        case ActionType::ProposeTrade: {
            Proposal p;
            p.kind = ProposalKind::Trade;
            p.from = a;
            p.to = st.target;
            p.offer_resource = d.offer_resource;
            p.offer_amount = d.offer_amount;
            p.request_resource = d.request_resource;
            p.request_amount = d.request_amount;
            p.created = now;
            p.expires = now + kProposalTtl;
            auto id = s.proposals.open(p);
            raise_trigger(pop, st.target, Trigger::Proposal);
            s.memory.record(st.target, MemoryItem{now, MemoryKind::TradeOffered, a, d.offer_resource, static_cast<std::int16_t>(d.offer_amount), pop.pos[a], 0.4f, 0.1f});
            ++s.counters.trades_proposed;
            s.emit(SimEvent{now, EventKind::TradeProposed, a, st.target, d.offer_resource, d.offer_amount, pop.pos[a], id,
                            std::format("{} {} for {} {}", d.offer_amount, resource_name(d.offer_resource), d.request_amount, resource_name(d.request_resource))});
            succeed(s, a, RewardVector{}.with(Drive::Wealth, 0.1f), std::format("offered #{} {} {} for {} {}", st.target, d.offer_amount,
                                            resource_name(d.offer_resource), d.request_amount, resource_name(d.request_resource)));
            return;
        }
        case ActionType::AskHelp: {
            Proposal p;
            p.kind = ProposalKind::HelpRequest;
            p.from = a;
            p.to = st.target;
            p.request_resource = d.resource;
            p.request_amount = static_cast<std::uint16_t>(std::clamp<int>(d.amount == 0 ? 1 : d.amount, 1, 5));
            p.created = now;
            p.expires = now + kProposalTtl;
            auto id = s.proposals.open(p);
            raise_trigger(pop, st.target, Trigger::Proposal);
            ++s.counters.help_requested;
            s.emit(SimEvent{now, EventKind::HelpRequested, a, st.target, d.resource, p.request_amount, pop.pos[a], id, d.reason});
            succeed(s, a, RewardVector{}.with(Drive::Survival, 0.1f), std::format("asked #{} for {} {}", st.target, p.request_amount, resource_name(d.resource)));
            return;
        }
        case ActionType::AcceptTrade: case ActionType::RejectTrade: {
            Proposal* p = s.proposals.get(st.proposal);
            if (!p || p->state != ProposalState::Open) { fail(s, a, "proposal no longer open"); return; }
            AgentId b = p->from;
            const bool help = p->kind == ProposalKind::HelpRequest;
            if (st.type == ActionType::RejectTrade) {
                p->state = ProposalState::Rejected;
                relate_both(s, b, a, {0.03f, help ? -0.06f : -0.02f, -0.04f, false, help}, {0.03f, 0.0f, -0.01f, false, false});
                s.memory.record(b, MemoryItem{now, help ? MemoryKind::HelpRefused : MemoryKind::TradeRejected, a, p->request_resource, 0, pop.pos[b], 0.45f, -0.4f});
                if (pop.alive[b]) pop.emotions[b].anger = std::min(1.0f, pop.emotions[b].anger + 0.1f);
                if (help) ++s.counters.help_refused; else ++s.counters.trades_rejected;
                s.emit(SimEvent{now, help ? EventKind::HelpRefused : EventKind::TradeRejected, a, b, p->request_resource, 0, pop.pos[a], p->id, d.reason});
                succeed(s, a, RewardVector{}, std::format("declined #{}'s {}", b, help ? "request" : "offer"));
                return;
            }
            if (!pop.alive[b] || chebyshev(pop.pos[a], pop.pos[b]) > kPerceptionRadius) {
                p->state = ProposalState::Failed;
                fail(s, a, "the other party left");
                return;
            }
            auto& binv = pop.inventory[b];
            if (inv[idx(p->request_resource)] < p->request_amount) { p->state = ProposalState::Failed; fail(s, a, "not enough to pay"); return; }
            if (!help && binv[idx(p->offer_resource)] < p->offer_amount) { p->state = ProposalState::Failed; fail(s, a, "offerer lacks the goods"); return; }
            transfer(inv, binv, p->request_resource, p->request_amount);
            if (!help) transfer(binv, inv, p->offer_resource, p->offer_amount);
            p->state = ProposalState::Accepted;
            Interaction pos_a{0.08f, help ? 0.08f : 0.1f, 0.05f, true, false};
            Interaction pos_b{0.08f, help ? 0.2f : 0.1f, help ? 0.12f : 0.05f, true, false};
            relate_both(s, a, b, pos_a, pos_b);
            if (help) {
                s.memory.record(b, MemoryItem{now, MemoryKind::GiftReceived, a, p->request_resource, static_cast<std::int16_t>(p->request_amount), pop.pos[b], 0.7f, 0.8f});
                s.memory.record(a, MemoryItem{now, MemoryKind::GiftGiven, b, p->request_resource, static_cast<std::int16_t>(p->request_amount), pop.pos[a], 0.4f, 0.3f});
                ++s.counters.help_given;
            } else {
                s.memory.record(b, MemoryItem{now, MemoryKind::TradeAccepted, a, p->request_resource, static_cast<std::int16_t>(p->request_amount), pop.pos[b], 0.5f, 0.6f});
                s.memory.record(a, MemoryItem{now, MemoryKind::TradeAccepted, b, p->offer_resource, static_cast<std::int16_t>(p->offer_amount), pop.pos[a], 0.5f, 0.6f});
                ++s.counters.trades_accepted;
            }
            s.emit(SimEvent{now, help ? EventKind::HelpGiven : EventKind::TradeAccepted, a, b, p->request_resource, p->request_amount, pop.pos[a], p->id, d.reason});
            {
                const Resource got = help ? p->request_resource : p->offer_resource;
                const float amount = static_cast<float>(help ? p->request_amount : p->offer_amount);
                const Drive kind = got == Resource::Food || got == Resource::Water ? Drive::Survival : Drive::Wealth;
                mind_reward(s, b, RewardVector{}.with(kind, 0.2f * amount).with(Drive::Belonging, 0.1f));
            }
            succeed(s, a, help ? RewardVector{}.with(Drive::Altruism, 0.5f).with(Drive::Wealth, -0.1f * static_cast<float>(p->request_amount))
                               : RewardVector{}.with(Drive::Wealth, 0.3f).with(Drive::Belonging, 0.2f),
                    help ? std::format("helped #{} with {} {}", b, p->request_amount, resource_name(p->request_resource))
                                     : std::format("traded with #{}", b));
            return;
        }
        case ActionType::Give: {
            AgentId b = st.target;
            auto n = clamp_amount(d.amount, inv[idx(d.resource)]);
            transfer(inv, pop.inventory[b], d.resource, n);
            relate_both(s, a, b, {0.05f, 0.03f, 0.04f, true, false}, {0.08f, 0.15f, 0.1f, true, false});
            s.memory.record(b, MemoryItem{now, MemoryKind::GiftReceived, a, d.resource, static_cast<std::int16_t>(n), pop.pos[b], 0.6f, 0.8f});
            s.memory.record(a, MemoryItem{now, MemoryKind::GiftGiven, b, d.resource, static_cast<std::int16_t>(n), pop.pos[a], 0.35f, 0.3f});
            ++s.counters.gifts;
            s.emit(SimEvent{now, EventKind::Gift, a, b, d.resource, n, pop.pos[a], 0, d.reason});
            mind_reward(s, b, RewardVector{}.with(d.resource == Resource::Food || d.resource == Resource::Water ? Drive::Survival : Drive::Wealth,
                                                  0.2f * static_cast<float>(n)).with(Drive::Belonging, 0.1f));
            succeed(s, a, RewardVector{}.with(Drive::Altruism, 0.4f).with(Drive::Wealth, -0.1f * static_cast<float>(n)), std::format("gave {} {} to #{}", n, resource_name(d.resource), b));
            return;
        }
        case ActionType::Deposit: case ActionType::Take: {
            auto* store = s.world.building(s.world.at(*storehouse_pos(s, pop.pos[a])).building);
            bool dep = st.type == ActionType::Deposit;
            int avail = dep ? inv[idx(d.resource)] : std::min<int>(store->storage[idx(d.resource)], kCarryCap - inventory_total(inv));
            auto n = clamp_amount(d.amount, avail);
            if (n == 0) { fail(s, a, "nothing to move"); return; }
            if (dep) transfer(inv, store->storage, d.resource, n);
            else transfer(store->storage, inv, d.resource, n);
            s.commons_balance[a] += dep ? n : -static_cast<int>(n);
            succeed(s, a, dep ? RewardVector{}.with(Drive::Altruism, 0.2f).with(Drive::Wealth, -0.05f * static_cast<float>(n)) : RewardVector{}.with(Drive::Wealth, 0.3f), std::format("{} {} {} {} storehouse", dep ? "deposited" : "took", n, resource_name(d.resource), dep ? "into" : "from"));
            return;
        }
        case ActionType::FormGroup: {
            std::string name = std::format("{}'s {} group", pop.names[a], purpose_name(d.purpose));
            GroupId g = s.groups.create(a, d.purpose, name, now);
            if (g == kNoGroup) { fail(s, a, "cannot found more groups"); return; }
            s.memory.record(a, MemoryItem{now, MemoryKind::FormedGroup, kNoAgent, Resource::Count, 0, pop.pos[a], 0.7f, 0.5f});
            ++s.counters.groups_formed;
            s.emit(SimEvent{now, EventKind::GroupFormed, a, kNoAgent, Resource::Count, 0, pop.pos[a], g, name});
            succeed(s, a, RewardVector{}.with(Drive::Belonging, 0.2f).with(Drive::Achievement, 0.2f), "founded " + name);
            return;
        }
        case ActionType::JoinGroup: {
            if (!s.groups.join(d.group, a)) { fail(s, a, "could not join"); return; }
            for (AgentId m : s.groups.get(d.group)->members)
                if (m != a && visible(s, a, m)) relate_both(s, a, m, {0.05f, 0.05f, 0.05f, true, false}, {0.05f, 0.03f, 0.03f, true, false});
            s.memory.record(a, MemoryItem{now, MemoryKind::JoinedGroup, s.groups.get(d.group)->founder, Resource::Count, 0, pop.pos[a], 0.6f, 0.5f});
            ++s.counters.group_joins;
            s.emit(SimEvent{now, EventKind::GroupJoined, a, s.groups.get(d.group)->founder, Resource::Count, 0, pop.pos[a], d.group, d.reason});
            succeed(s, a, RewardVector{}.with(Drive::Belonging, 0.3f), "joined " + s.groups.get(d.group)->name);
            return;
        }
        case ActionType::LeaveGroup: {
            std::string name = s.groups.get(d.group)->name;
            s.groups.leave(d.group, a);
            s.memory.record(a, MemoryItem{now, MemoryKind::LeftGroup, kNoAgent, Resource::Count, 0, pop.pos[a], 0.5f, -0.1f});
            ++s.counters.group_leaves;
            s.emit(SimEvent{now, EventKind::GroupLeft, a, kNoAgent, Resource::Count, 0, pop.pos[a], d.group, d.reason});
            succeed(s, a, RewardVector{}, "left " + name);
            return;
        }
        case ActionType::Build: {
            const Vec2i at = d.has_place ? d.place : pop.pos[a];
            const bool production = is_enterprise_kind(d.build_kind);
            // Brick is laid by the village builder, so a person only lays out a brick site.
            const bool brick = row_of(d.build_kind).cost.brick > 0;
            // A business Build always starts its own site; another one nearby is the Builder's to supply.
            Building* site = production || brick ? nullptr : const_cast<Building*>(site_near(s, at, d.build_kind, d.has_place ? 1 : 2));
            if (!site) {
                if (production) {
                    if (Validation v = production_start_check(s, a, d.build_kind); !v.ok) { fail(s, a, v.why); return; }
                }
                if (d.build_kind == BuildingKind::Apartment) {
                    if (Validation v = apartment_start_check(s, a); !v.ok) { fail(s, a, v.why); return; }
                }
                const bool on_lot = modern_housing_build(s, d.build_kind);
                auto spot = production ? enterprise_spot(s, a, d.build_kind, at) : on_lot ? housing_lot(s, at) : free_spot_near(s, at, 2);
                if (!spot) {
                    if (on_lot) note_refusal(s, kNoLotReason);
                    fail(s, a, on_lot ? std::string(kNoLotReason) : "no free ground to build on");
                    return;
                }
                // Removing the tile's own stock keeps the ledger exact when building over a resource tile.
                auto& tile = s.world.at(*spot);
                if (Resource tr = terrain_resource(tile.terrain); tr != Resource::Count) s.ledger.consumed[idx(tr)] += tile.amount;
                tile.terrain = Terrain::Grass;
                tile.amount = 0;
                tile.capacity = 0;
                const bool owned = production || row_of(d.build_kind).family == Family::Housing;
                BuildingId id = s.world.add_building(d.build_kind, *spot, owned ? a : kNoAgent, now);
                site = s.world.building(id);
                site->complete = false;
                if (production) begin_production_site(s, a, id);
            }
            if (brick || (production && chebyshev(pop.pos[a], site->pos) > 1)) {
                succeed(s, a, RewardVector{}.with(Drive::Achievement, 0.3f),
                        std::format("started a {} site at ({},{})", to_string(site->kind), site->pos.x, site->pos.y));
                return;
            }
            for (Resource r : {Resource::Wood, Resource::Stone}) {
                const auto n = static_cast<std::uint16_t>(std::min<int>(inv[idx(r)], still_needed(*site, r)));
                inv[idx(r)] = static_cast<std::uint16_t>(inv[idx(r)] - n);
                site->delivered[idx(r)] = static_cast<std::uint16_t>(site->delivered[idx(r)] + n);
                s.ledger.transformed[idx(r)] += n;
            }
            const float pace = pop.stage(a) == LifeStage::Elder ? 0.6f : pop.stage(a) == LifeStage::Child ? 0.5f : 1.0f;
            const int work = static_cast<int>(std::lround(kBuildSession * pace * (1.0f + 0.5f * pop.skills[a].building)));
            site->labour = static_cast<std::uint16_t>(std::min(labour_allowed(*site), site->labour + work));
            pop.skills[a].building = std::min(1.0f, pop.skills[a].building + 0.02f);
            const BuildingSpec spec = spec_of(site->kind);
            const Vec2i spot = site->pos;
            const bool done = site->labour >= spec.labour && still_needed(*site, Resource::Wood) == 0 && still_needed(*site, Resource::Stone) == 0;
            if (!done) {
                const int pct = spec.labour ? 100 * site->labour / spec.labour : 100;
                succeed(s, a, RewardVector{}.with(Drive::Achievement, 0.3f), std::format("worked on a {} site at ({},{}): {}% done", to_string(site->kind), spot.x, spot.y, pct));
                return;
            }
            auto reward = RewardVector{}.with(Drive::Achievement, 0.5f);
            if (finish_site(s, a, *site, now) == a) reward.with(Drive::Comfort, 0.5f);
            succeed(s, a, reward, std::format("built a {} at ({},{})", to_string(site->kind), spot.x, spot.y));
            return;
        }
        case ActionType::BuildRoad: {
            const Vec2i at = d.has_place ? d.place : pop.pos[a];
            inv[idx(Resource::Stone)] = static_cast<std::uint16_t>(inv[idx(Resource::Stone)] - kRoadStone);
            s.ledger.transformed[idx(Resource::Stone)] += kRoadStone;
            s.world.at(at).road = kPaved;
            pop.skills[a].building = std::min(1.0f, pop.skills[a].building + 0.01f);
            succeed(s, a, RewardVector{}.with(Drive::Achievement, 0.2f).with(Drive::Altruism, 0.1f), std::format("paved the road at ({},{})", at.x, at.y));
            return;
        }
        case ActionType::Plant: {
            const Vec2i at = d.has_place ? d.place : pop.pos[a];
            if (!plantable(s, at) || inv[idx(Resource::Food)] == 0) { fail(s, a, "could not sow"); return; }
            inv[idx(Resource::Food)] = static_cast<std::uint16_t>(inv[idx(Resource::Food)] - 1);
            s.ledger.transformed[idx(Resource::Food)] += 1;
            s.ledger.transformed[idx(Resource::Fiber)] += s.world.sow(at, s.cfg.world.resources);
            succeed(s, a, RewardVector{}.with(Drive::Achievement, 0.2f), std::format("sowed a field at ({},{})", at.x, at.y));
            return;
        }
        case ActionType::PairUp: {
            const AgentId b = d.target;
            pop.partner[a] = b;
            pop.partner[b] = a;
            // The couple settles in the home with more room left.
            const auto room = [&](AgentId x) { return home_capacity(s, pop.home[x]) - residents(s, pop.home[x], pop.flat[x]); };
            const AgentId keeper = pop.home[a] == kNoBuilding ? b : pop.home[b] == kNoBuilding ? a : room(a) > room(b) ? a : b;
            const BuildingId home = pop.home[keeper];
            const std::uint8_t flat = pop.flat[keeper];
            pop.home[a] = pop.home[b] = home;
            pop.flat[a] = pop.flat[b] = flat;
            if (home != kNoBuilding)
                for (AgentId x : {a, b})
                    s.memory.observe_place(x, KnownPlace{s.world.building(home)->pos, PlaceKind::Home, Resource::Count, 0, now, kNoAgent, 1.0f});
            s.social.interact(a, b, Interaction{0.2f, 0.2f, 0.2f, true, false}, now);
            s.social.interact(b, a, Interaction{0.2f, 0.2f, 0.2f, true, false}, now);
            s.memory.record(a, MemoryItem{now, MemoryKind::PairedUp, b, Resource::Count, 0, pop.pos[a], 0.95f, 0.9f});
            s.memory.record(b, MemoryItem{now, MemoryKind::PairedUp, a, Resource::Count, 0, pop.pos[b], 0.95f, 0.9f});
            ++s.counters.pair_bonds;
            s.emit(SimEvent{now, EventKind::PairBond, a, b, Resource::Count, 0, pop.pos[a], 0, d.reason});
            pop.needs[a].loneliness = std::max(0.0f, pop.needs[a].loneliness - 40.0f);
            pop.needs[b].loneliness = std::max(0.0f, pop.needs[b].loneliness - 40.0f);
            mind_reward(s, b, RewardVector{}.with(Drive::Family, 0.6f).with(Drive::Belonging, 0.2f));
            succeed(s, a, RewardVector{}.with(Drive::Family, 0.8f).with(Drive::Belonging, 0.2f), std::format("paired up with #{}", b));
            return;
        }
        case ActionType::Count:
            break;
        default:
            break;
    }
    fail(s, a, "unhandled action");
}

}  // namespace

}  // namespace ase
