#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/types.hpp"
#include "modern/vocab.hpp"

namespace ase {

enum class ActionType : std::uint8_t {
    Idle,
    MoveTo,
    Explore,
    Gather,
    Eat,
    Drink,
    Rest,
    Sleep,
    Talk,
    ShareInfo,
    ProposeTrade,
    AcceptTrade,
    RejectTrade,
    Give,
    AskHelp,
    Deposit,
    Take,
    FormGroup,
    JoinGroup,
    LeaveGroup,
    Build,
    PairUp,
    BuildRoad,
    Plant,
    // Modern village only (scenario modern_village).
    Work,
    Buy,
    Sell,
    Call,
    Vote,
    VoteLaw,
    RunForOffice,
    ProposeLaw,
    Worship,
    Study,
    SeeDoctor,
    Leisure,
    Count
};
inline constexpr std::size_t kActionCount = static_cast<std::size_t>(ActionType::Count);

std::string_view action_name(ActionType a);
std::optional<ActionType> parse_action(std::string_view s);

enum class DecisionSource : std::uint8_t { Utility, Llm, Fallback, Replay, Neural };
const char* to_string(DecisionSource s);

enum class GroupPurpose : std::uint8_t { Farming, Gathering, Building, MutualAid, Social, Count };
std::string_view purpose_name(GroupPurpose p);
std::optional<GroupPurpose> parse_purpose(std::string_view s);

// A structured intention. The acting agent is never part of it: the engine binds it.
struct Decision {
    ActionType action = ActionType::Idle;
    AgentId target = kNoAgent;
    bool has_place = false;
    Vec2i place{};
    Resource resource = Resource::Count;
    std::uint16_t amount = 0;
    Resource offer_resource = Resource::Count;
    std::uint16_t offer_amount = 0;
    Resource request_resource = Resource::Count;
    std::uint16_t request_amount = 0;
    GroupId group = kNoGroup;
    GroupPurpose purpose = GroupPurpose::Count;
    BuildingKind build_kind = BuildingKind::House;
    std::uint8_t item = kNoItem;   // Buy: a good instead of a resource
    std::uint8_t law = kNoLaw;     // ProposeLaw
    std::int16_t law_value = 0;
    std::int8_t ballot = -1;       // VoteLaw: 1 yes, 0 no
    std::string reason;
    DecisionSource source = DecisionSource::Utility;
};

}  // namespace ase
