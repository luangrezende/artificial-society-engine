#include "social/social.hpp"

#include <algorithm>
#include <cmath>

namespace ase {

const Relationship* SocialGraph::find(AgentId a, AgentId b) const {
    for (const auto& r : adj_[a])
        if (r.other == b) return &r;
    return nullptr;
}

void SocialGraph::interact(AgentId a, AgentId b, const Interaction& d, Tick now) {
    auto& edges = adj_[a];
    Relationship* r = nullptr;
    for (auto& e : edges)
        if (e.other == b) { r = &e; break; }
    if (!r) {
        if (edges.size() >= kMaxEdges) {
            // Replace the weakest, least recent tie.
            auto weakest = std::min_element(edges.begin(), edges.end(), [](const Relationship& x, const Relationship& y) {
                float sx = x.familiarity + std::abs(x.trust) + std::abs(x.affinity);
                float sy = y.familiarity + std::abs(y.trust) + std::abs(y.affinity);
                return sx != sy ? sx < sy : x.last < y.last;
            });
            *weakest = Relationship{};
            r = &*weakest;
        } else {
            r = &edges.emplace_back();
        }
        r->other = b;
    }
    r->familiarity = std::clamp(r->familiarity + d.familiarity, 0.0f, 1.0f);
    r->trust = std::clamp(r->trust + d.trust, -1.0f, 1.0f);
    r->affinity = std::clamp(r->affinity + d.affinity, -1.0f, 1.0f);
    r->interactions = static_cast<std::uint16_t>(std::min<int>(r->interactions + 1, 0xFFFF));
    if (d.cooperation) r->cooperations = static_cast<std::uint16_t>(std::min<int>(r->cooperations + 1, 0xFFFF));
    if (d.conflict) r->conflicts = static_cast<std::uint16_t>(std::min<int>(r->conflicts + 1, 0xFFFF));
    r->last = now;
}

std::size_t SocialGraph::edge_count() const {
    std::size_t n = 0;
    for (const auto& e : adj_) n += e.size();
    return n;
}

std::size_t SocialGraph::count_if_affinity(float lo, float hi) const {
    std::size_t n = 0;
    for (const auto& e : adj_)
        for (const auto& r : e)
            if (r.affinity >= lo && r.affinity <= hi && r.interactions >= 2) ++n;
    return n;
}

GroupId GroupRegistry::create(AgentId founder, GroupPurpose purpose, std::string name, Tick now) {
    if (membership_[founder].size() >= kMaxGroupsPerAgent) return kNoGroup;
    auto id = static_cast<GroupId>(groups_.size());
    Group g;
    g.id = id;
    g.name = std::move(name);
    g.purpose = purpose;
    g.founder = founder;
    g.members = {founder};
    g.formed = now;
    g.total_joins = 1;
    groups_.push_back(std::move(g));
    membership_[founder].push_back(id);
    return id;
}

bool GroupRegistry::join(GroupId g, AgentId a) {
    if (g >= groups_.size() || !groups_[g].active || is_member(g, a)) return false;
    if (membership_[a].size() >= kMaxGroupsPerAgent) return false;
    groups_[g].members.push_back(a);
    ++groups_[g].total_joins;
    membership_[a].push_back(g);
    return true;
}

bool GroupRegistry::leave(GroupId g, AgentId a) {
    if (g >= groups_.size() || !is_member(g, a)) return false;
    auto& grp = groups_[g];
    std::erase(grp.members, a);
    std::erase(membership_[a], g);
    if (grp.members.empty()) grp.active = false;
    return true;
}

void GroupRegistry::remove_agent(AgentId a) {
    auto gs = membership_[a];
    for (auto g : gs) leave(g, a);
}

bool GroupRegistry::is_member(GroupId g, AgentId a) const {
    const auto& m = membership_[a];
    return std::find(m.begin(), m.end(), g) != m.end();
}

std::size_t GroupRegistry::active_count() const {
    return static_cast<std::size_t>(std::count_if(groups_.begin(), groups_.end(), [](const Group& g) { return g.active; }));
}

std::uint32_t ProposalBook::open(Proposal p) {
    p.id = next_++;
    p.state = ProposalState::Open;
    items_.push_back(p);
    return p.id;
}

Proposal* ProposalBook::get(std::uint32_t id) {
    for (auto& p : items_)
        if (p.id == id) return &p;
    return nullptr;
}

const Proposal* ProposalBook::first_open_for(AgentId to) const {
    for (const auto& p : items_)
        if (p.to == to && p.state == ProposalState::Open) return &p;
    return nullptr;
}

std::size_t ProposalBook::open_count_from(AgentId from) const {
    return static_cast<std::size_t>(std::count_if(items_.begin(), items_.end(), [&](const Proposal& p) {
        return p.from == from && p.state == ProposalState::Open;
    }));
}

std::size_t ProposalBook::expire(Tick now) {
    std::size_t n = 0;
    for (auto& p : items_)
        if (p.state == ProposalState::Open && now >= p.expires) { p.state = ProposalState::Expired; ++n; }
    return n;
}

void ProposalBook::prune_closed() {
    std::erase_if(items_, [](const Proposal& p) { return p.state != ProposalState::Open; });
}

}  // namespace ase
