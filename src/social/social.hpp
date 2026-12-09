#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "actions/decision.hpp"
#include "core/types.hpp"

namespace ase {

struct Relationship {
    AgentId other = kNoAgent;
    float familiarity = 0.0f;  // 0..1
    float trust = 0.0f;        // -1..1
    float affinity = 0.0f;     // -1..1
    std::uint16_t interactions = 0;
    std::uint16_t cooperations = 0;
    std::uint16_t conflicts = 0;
    Tick last = 0;
};

struct Interaction {
    float familiarity = 0.0f;
    float trust = 0.0f;
    float affinity = 0.0f;
    bool cooperation = false;
    bool conflict = false;
};

// Sparse, per-agent adjacency lists; no N x N matrix.
class SocialGraph {
public:
    static constexpr std::size_t kMaxEdges = 48;

    void resize(std::size_t n) { adj_.resize(n); }
    const Relationship* find(AgentId a, AgentId b) const;
    void interact(AgentId a, AgentId b, const Interaction& delta, Tick now);  // a's view of b
    const std::vector<Relationship>& of(AgentId a) const { return adj_[a]; }
    std::vector<std::vector<Relationship>>& all() { return adj_; }
    const std::vector<std::vector<Relationship>>& all() const { return adj_; }
    std::size_t edge_count() const;
    std::size_t count_if_affinity(float min_aff, float max_aff) const;

private:
    std::vector<std::vector<Relationship>> adj_;
};

struct Group {
    GroupId id = kNoGroup;
    std::string name;
    GroupPurpose purpose = GroupPurpose::Social;
    AgentId founder = kNoAgent;
    std::vector<AgentId> members;
    Tick formed = 0;
    bool active = true;
    std::uint32_t total_joins = 0;
};

class GroupRegistry {
public:
    static constexpr std::size_t kMaxGroupsPerAgent = 2;

    void resize(std::size_t n) { membership_.resize(n); }
    GroupId create(AgentId founder, GroupPurpose purpose, std::string name, Tick now);
    bool join(GroupId g, AgentId a);
    bool leave(GroupId g, AgentId a);
    void remove_agent(AgentId a);
    bool is_member(GroupId g, AgentId a) const;
    const std::vector<GroupId>& groups_of(AgentId a) const { return membership_[a]; }
    const Group* get(GroupId g) const { return g < groups_.size() ? &groups_[g] : nullptr; }
    std::vector<Group>& all() { return groups_; }
    const std::vector<Group>& all() const { return groups_; }
    std::vector<std::vector<GroupId>>& membership() { return membership_; }
    const std::vector<std::vector<GroupId>>& membership() const { return membership_; }
    std::size_t active_count() const;

private:
    std::vector<Group> groups_;
    std::vector<std::vector<GroupId>> membership_;
};

enum class ProposalKind : std::uint8_t { Trade, HelpRequest };
enum class ProposalState : std::uint8_t { Open, Accepted, Rejected, Expired, Failed };

struct Proposal {
    std::uint32_t id = 0;
    ProposalKind kind = ProposalKind::Trade;
    ProposalState state = ProposalState::Open;
    AgentId from = kNoAgent;
    AgentId to = kNoAgent;
    Resource offer_resource = Resource::Count;
    std::uint16_t offer_amount = 0;
    Resource request_resource = Resource::Count;
    std::uint16_t request_amount = 0;
    Tick created = 0;
    Tick expires = 0;
};

class ProposalBook {
public:
    std::uint32_t open(Proposal p);
    Proposal* get(std::uint32_t id);
    const Proposal* first_open_for(AgentId to) const;
    std::size_t open_count_from(AgentId from) const;
    // Closes expired proposals; returns how many expired.
    std::size_t expire(Tick now);
    void prune_closed();
    std::vector<Proposal>& all() { return items_; }
    const std::vector<Proposal>& all() const { return items_; }
    std::uint32_t next_id() const { return next_; }
    void set_next_id(std::uint32_t n) { next_ = n; }

private:
    std::vector<Proposal> items_;
    std::uint32_t next_ = 1;
};

}  // namespace ase
