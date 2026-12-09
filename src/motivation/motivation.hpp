#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string_view>

#include "actions/decision.hpp"
#include "core/config.hpp"
#include "core/types.hpp"
#include "population/personality.hpp"

namespace ase {

class Rng;

// What an outcome is worth along each dimension the engine can actually produce. A drive is a motivational
// weight, not a trait: personality sets where it starts, experience and other people move it.
enum class Drive : std::uint8_t { Survival, Comfort, Wealth, Knowledge, Belonging, Family, Altruism, Achievement, Count };
inline constexpr std::size_t kDriveCount = static_cast<std::size_t>(Drive::Count);
static_assert(kDriveCount == kConfigDriveCount);
using DriveArray = std::array<float, kDriveCount>;

std::string_view drive_name(Drive d);
std::optional<Drive> parse_drive(std::string_view s);
inline std::size_t idx(Drive d) { return static_cast<std::size_t>(d); }

inline constexpr float kMeanWeight = 0.5f;

struct RewardVector {
    DriveArray v{};
    RewardVector& with(Drive d, float x) {
        v[idx(d)] += x;
        return *this;
    }
    float operator[](Drive d) const { return v[idx(d)]; }
};

struct MotiveSample {
    std::uint32_t day = 0;
    std::array<std::uint8_t, kDriveCount> weight{};  // weight * 200, rounded
};

struct Motives {
    DriveArray weight{};
    DriveArray set_point{};    // temperament: derived from personality for founders, inherited for children
    DriveArray salience{};     // |reward| per drive since the last daily update
    DriveArray social_pull{};  // pending social influence since the last daily update
    DriveArray received{};     // EMA of signed reward per drive: what the agent actually got
};

DriveArray set_point_from_personality(const Personality& p);
void normalize(DriveArray& w, const MotiveConfig& cfg);
Motives motives_from_set_point(DriveArray set_point, const MotiveConfig& cfg);
Motives founder_motives(const Personality& p, Rng& rng, const MotiveConfig& cfg);
Motives child_motives(const Personality& child, const Motives* mother, const Motives* father, Rng& rng, const MotiveConfig& cfg);

// Personal value of an outcome: same reward, different worth for different people. A drive at the mean weight
// counts its reward one to one.
float personal_utility(const Motives& m, const RewardVector& r);
// What an outcome is worth to the one living it: the body (hunger, thirst, staying alive) counts with the same fixed
// weight for everyone, on top of the personal value of every drive.
float lived_utility(const Motives& m, const RewardVector& r, const MotiveConfig& cfg);
void experience(Motives& m, const RewardVector& r);
void socialize(Motives& listener, const Motives& speaker, float agreeableness, float trust, const MotiveConfig& cfg);
void upbringing(Motives& child, const Motives& parent, int parents, const MotiveConfig& cfg);
// Once a day: salience, set-point relaxation and social pull, renormalized, then capped per drive.
void daily_update(Motives& m, const MotiveConfig& cfg);
void push_history(std::deque<MotiveSample>& h, std::uint32_t day, const Motives& m, const MotiveConfig& cfg);

// What an agent expects an action to give before it has tried it; outcomes come from the engine.
const RewardVector& expected_reward(ActionType a);

}  // namespace ase
