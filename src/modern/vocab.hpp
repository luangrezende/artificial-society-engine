#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ase {

// What a person does for a living in the modern village. Retired and Student are life stages with their own income
// rules, not jobs one works at.
enum class Occupation : std::uint8_t { None, Farmer, Shopkeeper, Doctor, Teacher, Builder, Remote, Retired, Student, Sawyer, Quarrier, Brickmaker,
                                      Baker, Cook, ShopAssistant, PublicWorker, Count };
inline constexpr std::size_t kOccupationCount = static_cast<std::size_t>(Occupation::Count);
inline constexpr std::array<std::string_view, kOccupationCount> kOccupationNames = {
    "unemployed", "farmer", "shopkeeper", "doctor", "teacher", "builder", "remote_worker", "retired", "student", "sawyer", "quarrier", "brickmaker",
    "baker", "cook", "shop_assistant", "public_worker"};
inline std::string_view occupation_name(Occupation o) {
    const auto i = static_cast<std::size_t>(o);
    return i < kOccupationCount ? kOccupationNames[i] : "?";
}

// Goods the market orders from outside the village on request.
enum class Item : std::uint8_t { Phone, Computer, Car, Count };
inline constexpr std::size_t kItemCount = static_cast<std::size_t>(Item::Count);
inline constexpr std::array<std::string_view, kItemCount> kItemNames = {"phone", "computer", "car"};
inline std::string_view item_name(Item i) {
    const auto k = static_cast<std::size_t>(i);
    return k < kItemCount ? kItemNames[k] : "?";
}
inline std::optional<Item> parse_item(std::string_view s) {
    for (std::size_t i = 0; i < kItemCount; ++i)
        if (kItemNames[i] == s) return static_cast<Item>(i);
    return std::nullopt;
}
inline constexpr std::uint8_t device_bit(Item i) { return static_cast<std::uint8_t>(1u << static_cast<unsigned>(i)); }

// Rules the village can change by vote: the income tax, the daily benefit paid to people without income, and the
// regime's parameters (pay band in tenths, inheritance cap in thousands, dividend share and audit in percent).
enum class LawKind : std::uint8_t { TaxRate, Benefit, PayBand, InheritanceCap, GuaranteeWage, DividendShare, InformalLegal, Audit, Count };
inline constexpr std::size_t kLawKindCount = static_cast<std::size_t>(LawKind::Count);
inline constexpr std::array<std::string_view, kLawKindCount> kLawNames = {"tax_rate", "benefit", "pay_band", "inheritance_cap", "guarantee_wage",
                                                                          "dividend_share", "informal_legal", "audit"};
inline std::string_view law_name(LawKind k) {
    const auto i = static_cast<std::size_t>(k);
    return i < kLawKindCount ? kLawNames[i] : "?";
}
inline std::optional<LawKind> parse_law(std::string_view s) {
    for (std::size_t i = 0; i < kLawKindCount; ++i)
        if (kLawNames[i] == s) return static_cast<LawKind>(i);
    return std::nullopt;
}

// Cultural orientation, 0..1 per dimension; it shapes preferences only, never ability.
enum class CultureDim : std::uint8_t { Religiosity, Tradition, Collectivism, Technology, Count };
inline constexpr std::size_t kCultureDims = static_cast<std::size_t>(CultureDim::Count);
inline constexpr std::array<std::string_view, kCultureDims> kCultureNames = {"religiosity", "tradition", "collectivism", "technology"};

// A named religion one belongs to; it labels whom one worships with and never changes ability or needs.
enum class Faith : std::uint8_t { None, Catholic, Evangelical, Spiritist, AfroBrazilian, Count };
inline constexpr std::size_t kFaithCount = static_cast<std::size_t>(Faith::Count);
inline constexpr std::array<std::string_view, kFaithCount> kFaithNames = {"none", "catholic", "evangelical", "spiritist", "afro_brazilian"};
// Share of each religion among the founders who have one, close to the 2022 Brazilian census.
inline constexpr std::array<float, kFaithCount> kFaithShares = {0.0f, 0.57f, 0.30f, 0.08f, 0.05f};
inline std::string_view faith_name(Faith f) {
    const auto i = static_cast<std::size_t>(f);
    return i < kFaithCount ? kFaithNames[i] : "?";
}

inline constexpr std::uint8_t kNoItem = 0xFF;
inline constexpr std::uint8_t kNoLaw = 0xFF;

}  // namespace ase
