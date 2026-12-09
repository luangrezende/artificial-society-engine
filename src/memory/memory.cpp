#include "memory/memory.hpp"

#include <algorithm>
#include <cmath>

namespace ase {

const char* to_string(MemoryKind k) {
    static constexpr const char* names[] = {
        "found_resource", "source_depleted", "ate", "drank", "slept", "talked", "received_info", "shared_info",
        "trade_accepted", "trade_rejected", "trade_offered", "gift_received", "gift_given", "help_refused",
        "joined_group", "left_group", "formed_group", "built", "action_failed", "met_stranger", "saw_death", "noticed_stranger",
        "paired_up", "child_born"};
    auto i = static_cast<std::size_t>(k);
    return i < std::size(names) ? names[i] : "?";
}

float memory_score(const MemoryItem& m, Tick now) {
    float age_days = static_cast<float>(now - std::min(now, m.tick)) / kTicksPerDay;
    float recency = std::exp(-age_days / 3.0f);
    float repeat = std::min(1.0f, 0.15f * static_cast<float>(m.count - 1));
    return 0.5f * m.importance + 0.35f * recency + 0.15f * repeat;
}

void MemorySystem::record(AgentId a, const MemoryItem& item) {
    auto& ep = agents_[a].episodic;
    for (auto& m : ep) {
        if (m.kind == item.kind && m.other == item.other && m.resource == item.resource &&
            item.tick - std::min(item.tick, m.tick) < static_cast<Tick>(kTicksPerDay)) {
            m.count = static_cast<std::uint16_t>(std::min<int>(m.count + 1, 0xFFFF));
            m.tick = item.tick;
            m.amount = static_cast<std::int16_t>(std::clamp<int>(m.amount + item.amount, -32000, 32000));
            m.importance = std::max(m.importance, item.importance);
            m.valence = 0.7f * m.valence + 0.3f * item.valence;
            m.where = item.where;
            return;
        }
    }
    if (ep.size() >= kEpisodicCap) {
        auto weakest = std::min_element(ep.begin(), ep.end(), [&](const MemoryItem& x, const MemoryItem& y) {
            return memory_score(x, item.tick) < memory_score(y, item.tick);
        });
        *weakest = item;
    } else {
        ep.push_back(item);
    }
}

bool MemorySystem::observe_place(AgentId a, const KnownPlace& place) {
    auto& ps = agents_[a].places;
    for (auto& p : ps) {
        bool same = p.kind == place.kind && p.resource == place.resource && chebyshev(p.pos, place.pos) <= 2;
        if (!same) continue;
        bool fresher = place.last_seen >= p.last_seen;
        if (fresher && (place.source == kNoAgent || p.source != kNoAgent)) {
            p.last_amount = place.last_amount;
            p.last_seen = place.last_seen;
            p.confidence = std::max(p.confidence, place.confidence);
            if (place.source == kNoAgent) p.source = kNoAgent;
        }
        return false;
    }
    if (place.kind != PlaceKind::Resource && place.kind != PlaceKind::Home &&
        static_cast<std::size_t>(std::ranges::count_if(ps, [](const KnownPlace& p) { return p.kind != PlaceKind::Resource; })) >=
            kFixedPlaceCap)
        return false;
    if (ps.size() >= kPlaceCap) {
        auto weakest = std::min_element(ps.begin(), ps.end(), [](const KnownPlace& x, const KnownPlace& y) {
            bool xf = x.kind != PlaceKind::Resource, yf = y.kind != PlaceKind::Resource;
            if (xf != yf) return yf;  // fixed places outrank resource sightings
            return x.confidence * (1 + x.last_amount) < y.confidence * (1 + y.last_amount);
        });
        if (weakest->kind != PlaceKind::Resource) return false;
        *weakest = place;
    } else {
        ps.push_back(place);
    }
    return true;
}

void MemorySystem::forget_place(AgentId a, Vec2i pos, Resource r) {
    auto& ps = agents_[a].places;
    std::erase_if(ps, [&](const KnownPlace& p) {
        return p.kind == PlaceKind::Resource && p.resource == r && chebyshev(p.pos, pos) <= 1;
    });
}

void MemorySystem::learn(AgentId a, ActionType action, bool success, float reward) {
    auto& s = agents_[a].strategy[static_cast<std::size_t>(action)];
    s.tries = static_cast<std::uint16_t>(std::min<int>(s.tries + 1, 0xFFFF));
    if (success) s.successes = static_cast<std::uint16_t>(std::min<int>(s.successes + 1, 0xFFFF));
    s.value = s.tries == 1 ? reward : 0.8f * s.value + 0.2f * reward;
}

std::vector<const MemoryItem*> MemorySystem::retrieve(AgentId a, Tick now, const MemoryQuery& q) const {
    const auto& ep = agents_[a].episodic;
    std::vector<std::pair<float, const MemoryItem*>> scored;
    scored.reserve(ep.size());
    for (const auto& m : ep) {
        float rel = 0.0f;
        if (m.other != kNoAgent && std::find(q.people.begin(), q.people.end(), m.other) != q.people.end()) rel += 0.5f;
        if (m.resource != Resource::Count &&
            std::find(q.resources.begin(), q.resources.end(), m.resource) != q.resources.end())
            rel += 0.3f;
        scored.emplace_back(memory_score(m, now) + rel, &m);
    }
    std::size_t k = std::min<std::size_t>(static_cast<std::size_t>(std::max(0, q.k)), scored.size());
    std::partial_sort(scored.begin(), scored.begin() + static_cast<std::ptrdiff_t>(k), scored.end(),
                      [](const auto& x, const auto& y) { return x.first > y.first; });
    std::vector<const MemoryItem*> out;
    out.reserve(k);
    for (std::size_t i = 0; i < k; ++i) out.push_back(scored[i].second);
    std::sort(out.begin(), out.end(), [](const MemoryItem* x, const MemoryItem* y) { return x->tick < y->tick; });
    return out;
}

void MemorySystem::consolidate(AgentId a, Tick now, bool persistent) {
    auto& m = agents_[a];
    if (!persistent) {
        m.episodic.clear();
        m.strategy = {};
        std::erase_if(m.places, [](const KnownPlace& p) { return p.kind == PlaceKind::Resource; });
        return;
    }
    for (auto& e : m.episodic) e.importance *= 0.97f;
    std::erase_if(m.episodic, [&](const MemoryItem& e) { return memory_score(e, now) < 0.06f; });
    for (auto& p : m.places)
        if (p.kind == PlaceKind::Resource) p.confidence *= 0.95f;
    std::erase_if(m.places, [](const KnownPlace& p) { return p.kind == PlaceKind::Resource && p.confidence < 0.15f; });
}

std::size_t MemorySystem::total_items() const {
    std::size_t n = 0;
    for (const auto& m : agents_) n += m.episodic.size() + m.places.size();
    return n;
}

}  // namespace ase
