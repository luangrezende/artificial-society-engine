#include "world/buildings.hpp"

#include <array>

namespace ase {
namespace {

constexpr Recipe kNoRecipe{};

constexpr std::array kTable = {
    BuildingRow{BuildingKind::House, "house", Family::Housing, {12, 6, 36, 0}, 6, {}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::Storehouse, "storehouse", Family::Infrastructure, {24, 12, 96, 0}, 0, {}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::Well, "well", Family::Infrastructure, {0, 16, 72, 0}, 0, {}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::Plaza, "plaza", Family::Infrastructure, {}, 0, {}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::Market, "market", Family::Civic, {30, 20, 120, 0}, 0, {Occupation::Shopkeeper, 1}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::TownHall, "town_hall", Family::Civic, {20, 40, 160, 0}, 0, {}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::Clinic, "clinic", Family::Civic, {20, 30, 140, 0}, 0, {Occupation::Doctor, 1}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::School, "school", Family::Civic, {30, 30, 140, 0}, 0, {Occupation::Teacher, 1}, 0, kNoRecipe, false, "", 1},
    BuildingRow{BuildingKind::Church, "church", Family::Civic, {20, 40, 160, 0}, 0, {}, 0, kNoRecipe, false, "", 1},
    // Output per shift: sold at the base price's wholesale share, it pays the base wage at mean education (0.45) with
    // about 20 % to spare (ODD, production establishments).
    BuildingRow{BuildingKind::Sawmill, "sawmill", Family::Production, {10, 8, 90, 0}, 0, {Occupation::Sawyer, 2}, 0,
                {Resource::Wood, Material::Count, 0, Material::Count, 0, Material::Wood, 26}, true, "@sawmill", 1},
    BuildingRow{BuildingKind::Quarry, "quarry", Family::Production, {14, 0, 80, 0}, 0, {Occupation::Quarrier, 2}, 0,
                {Resource::Stone, Material::Count, 0, Material::Count, 0, Material::Stone, 18}, true, "@quarry", 1},
    BuildingRow{BuildingKind::Brickworks, "brickworks", Family::Production, {16, 12, 110, 0}, 0, {Occupation::Brickmaker, 2}, 0,
                {Resource::Count, Material::Clay, 4, Material::Wood, 1, Material::Brick, 119}, true, "@brickworks", 1},
    BuildingRow{BuildingKind::HouseSmall, "house_small", Family::Housing, {7, 3, 22, 0}, 3, {}, 0, kNoRecipe, false, "@house_small", 1},
    BuildingRow{BuildingKind::Townhouse, "townhouse", Family::Housing, {18, 10, 54, 0}, 8, {}, 0, kNoRecipe, false, "@townhouse", 1},
    BuildingRow{BuildingKind::Apartment, "apartment", Family::Housing, {20, 8, 120, 60}, 24, {}, 0, kNoRecipe, true, "@apartment", 6},
    // Goods are not building materials, so the shift's inputs and output live with commerce, not in a Recipe.
    BuildingRow{BuildingKind::Bakery, "bakery", Family::Commerce, {10, 6, 40, 20}, 0, {Occupation::Baker, 2}, 60, kNoRecipe, true, "@bakery", 1},
    BuildingRow{BuildingKind::Restaurant, "restaurant", Family::Commerce, {12, 6, 48, 24}, 0, {Occupation::Cook, 2}, 40, kNoRecipe, true, "@restaurant", 1},
    BuildingRow{BuildingKind::Shop, "shop", Family::Commerce, {8, 4, 30, 16}, 0, {Occupation::ShopAssistant, 1}, 40, kNoRecipe, true, "@shop", 1},
};

static_assert(kTable.size() == static_cast<std::size_t>(BuildingKind::Shop) + 1, "one row per building kind");

constexpr bool in_kind_order() {
    for (std::size_t i = 0; i < kTable.size(); ++i)
        if (static_cast<std::size_t>(kTable[i].kind) != i) return false;
    return true;
}
static_assert(in_kind_order(), "table rows follow the BuildingKind order");

}  // namespace

std::span<const BuildingRow> building_table() { return kTable; }

const BuildingRow& row_of(BuildingKind k) { return kTable[static_cast<std::size_t>(k)]; }

BuildingSpec spec_of(BuildingKind k) {
    const auto i = static_cast<std::size_t>(k);
    return i < kTable.size() ? kTable[i].cost : BuildingSpec{};
}

std::optional<BuildingKind> parse_building_kind(std::string_view s) {
    for (const BuildingRow& r : kTable)
        if (r.name == s) return r.kind;
    return std::nullopt;
}

}  // namespace ase
