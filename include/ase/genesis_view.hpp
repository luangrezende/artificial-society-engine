#pragma once

// What a front end may read about the Genesis lab (ADR 0016). Plain data, engine names as strings, so the viewer
// never includes engine headers (ADR 0008). Truth and belief arrive side by side only because the observer is the
// developer; nothing here reaches an inhabitant.

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ase::view::genesis {

inline constexpr std::int32_t kNobody = -1;

struct Ground {
    std::uint8_t kind = 0;  // index into Frame::grounds
    std::uint8_t stock = 0, stock_max = 0;
};

struct Piece {
    std::uint32_t id = 0;
    std::uint8_t matter = 0;  // index into Frame::matters
    std::int16_t x = 0, y = 0;
    std::int32_t holder = kNobody;
    float wet = 0, wear = 0;
};

struct Element {
    std::uint32_t id = 0, piece = 0;
    std::uint8_t matter = 0;
    std::int16_t x = 0, y = 0;
    std::uint8_t z = 0, layer = 0;
    bool flat = false;
    bool tied = false;
    std::int32_t builder = kNobody;
    std::uint64_t placed = 0;
    float wear = 0;
};

struct Fire {
    std::int16_t x = 0, y = 0;
    float fuel_hours = 0;
    std::int32_t lit_by = kNobody;
};

// Shelter of one cell as the engine computes it from what stands there.
struct Shelter {
    std::int16_t x = 0, y = 0;
    float rain = 0, wind = 0, insulation = 0;
    std::uint8_t sides = 0, covers = 0;
    bool canopy = false;
    std::int32_t capacity = 0;
};

struct Person {
    std::int32_t id = 0;
    std::string name;
    bool alive = true;
    std::int16_t x = 0, y = 0;
    std::int16_t home_x = -1, home_y = -1;
    bool home_sheltered = false;  // the sleeping spot keeps off at least the rain the engine counts as sheltered
    std::string act;  // engine act name
    bool busy = false;
    float hunger = 0, thirst = 0, energy = 0, warmth = 0, wet = 0, health = 0;
    float valence = 0, fear = 0, joy = 0, frustration = 0;
    std::uint8_t carrying = 0;
    std::int32_t discoveries = 0, misconceptions = 0;
    float belief_error = 0;  // mean |belief - truth| over known pairs (developer measurement)
    std::int32_t known_pairs = 0;
};

struct Event {
    std::uint64_t tick = 0;
    std::int32_t who = kNobody;
    std::string act;
    bool ok = true;
    std::string what;
};

struct Discovery {
    std::uint32_t id = 0;
    std::uint64_t tick = 0;
    std::int32_t author = kNobody;
    std::string kind;  // property, misconception, cover, bridge, binding, fire, mixture
    std::string matter, property;
    float believed = 0, truth = 0, consequence = 0;
    std::string provenance;
    bool verified = false;
    std::uint32_t evidence = 0, elements = 0;
};

struct Frame {
    std::uint64_t tick = 0;
    std::int32_t day = 0, minute = 0;  // minute of the day
    std::uint64_t seed = 0;
    std::string arm;
    bool social = true;
    std::int32_t size = 0;
    std::vector<std::string> grounds, matters, properties;
    std::vector<Ground> cells;  // size * size, row by row
    std::vector<Piece> loose;   // not placed and not gone: on the ground or in hands
    std::vector<Element> elements;
    std::vector<Fire> fires;
    std::vector<Shelter> shelters;  // cells with a cover overhead (built or canopy) and every home
    std::string sky;
    bool raining = false;
    float air_c = 0, wind = 0;
    std::uint8_t wind_from = 0;  // 0 north, 1 east, 2 south, 3 west
    std::string season;
    std::vector<Person> people;
    std::vector<Event> events;  // newest last, at most 300
    std::vector<Discovery> discoveries;
};

struct BeliefCell {
    float mean = 0.5f, sd = 0, truth = 0;
    std::uint16_t n = 0;
    std::uint8_t provenance = 0;  // bit per provenance index (Frame-independent: lived, told, inferred, imagined, reflected)
    std::uint8_t recorded = 0;    // 0 not recorded, 1 recorded as a discovery, 2 recorded as a misconception
};

struct EvidenceRow {
    std::uint32_t id = 0;
    std::uint64_t tick = 0;
    std::string matter, property, method, provenance;
    float value = 0, noise = 0;
    std::int32_t source = kNobody;
    std::uint32_t piece = 0;
};

struct EpisodeRow {
    std::uint64_t tick = 0;
    std::string kind, provenance, matter, property;
    std::int32_t other = kNobody;
    float value = 0, importance = 0, valence = 0;
};

struct HypothesisRow {
    std::uint64_t formed = 0, resolved = 0;
    std::string matter, property, state;
    float predicted = 0, predicted_sd = 0, observed = 0;
};

struct TrustRow {
    std::int32_t other = kNobody;
    float trust = 0, good = 0, bad = 0;
    std::uint32_t taught = 0, told_pairs = 0;
};

struct Weight {
    std::string feature;
    float value = 0;
};

struct Traits {
    float openness = 0, conscientiousness = 0, extraversion = 0, agreeableness = 0, neuroticism = 0;
};

struct DaySample {
    std::uint32_t day = 0;
    Traits personality;
    float belief_error = 0, brain_drift = 0;
};

struct PersonDetail {
    Person person;
    Traits temperament, personality;
    float safety = 0, comfort = 0, knowledge = 0, belonging = 0;  // values
    std::vector<std::vector<BeliefCell>> beliefs;  // [matter][property], indices as in Frame
    std::vector<EvidenceRow> evidence;             // newest first, at most 200
    std::vector<Weight> stability;
    std::uint32_t stability_updates = 0;
    float stability_loss = 0;
    std::vector<Weight> shelter_wet, shelter_cold;
    std::uint32_t shelter_updates = 0;
    float shelter_wet_error = 0, shelter_cold_error = 0;
    std::vector<std::pair<std::string, float>> goals;  // kind, progress
    std::vector<HypothesisRow> hypotheses;             // newest first, at most 60
    std::vector<EpisodeRow> life;                      // newest first, at most 200
    std::vector<TrustRow> trust;
    std::vector<DaySample> history;
    std::vector<std::uint32_t> carrying;  // piece ids in hand
    Shelter home{};
    bool has_home = false;
    float brain_drift = 0;
    std::uint32_t brain_updates = 0;
    std::uint32_t decisions = 0, experiments = 0, placements = 0, collapses_own = 0, binds = 0, told = 0, heard = 0,
                  taught = 0, demonstrated = 0, watched = 0, fires = 0, mixes = 0, eaten = 0, failed_acts = 0;
    float rain_sheltered_share = 0;
};

// One cell under the pointer: ground, what lies and stands there, and its shelter.
struct CellDetail {
    std::int16_t x = 0, y = 0;
    Ground ground;
    std::vector<Piece> loose;
    std::vector<Element> elements;
    Shelter shelter;
    std::vector<std::int32_t> people;
    std::vector<std::int32_t> homes;  // people who sleep here
};

}  // namespace ase::view::genesis
