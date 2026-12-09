#include <gtest/gtest.h>

#include "actions/actions.hpp"
#include "modern/materials.hpp"
#include "world/buildings.hpp"
#include "world/world.hpp"

using namespace ase;

namespace {
constexpr std::size_t kKinds = static_cast<std::size_t>(BuildingKind::Shop) + 1;

void expect_cost(BuildingKind k, std::uint16_t wood, std::uint16_t stone, std::uint16_t labour) {
    const BuildingSpec s = spec_of(k);
    EXPECT_EQ(s.wood, wood) << to_string(k);
    EXPECT_EQ(s.stone, stone) << to_string(k);
    EXPECT_EQ(s.labour, labour) << to_string(k);
    EXPECT_EQ(s.brick, 0) << to_string(k);
}
}  // namespace

TEST(Buildings, EveryKindHasExactlyOneRow) {
    ASSERT_EQ(building_table().size(), kKinds);
    for (std::size_t i = 0; i < kKinds; ++i) {
        const auto k = static_cast<BuildingKind>(i);
        EXPECT_EQ(row_of(k).kind, k);
        EXPECT_EQ(building_table()[i].kind, k);
    }
}

TEST(Buildings, ExistingCostsDidNotChange) {
    expect_cost(BuildingKind::House, 12, 6, 36);
    expect_cost(BuildingKind::Storehouse, 24, 12, 96);
    expect_cost(BuildingKind::Well, 0, 16, 72);
    expect_cost(BuildingKind::Plaza, 0, 0, 0);
    expect_cost(BuildingKind::Market, 30, 20, 120);
    expect_cost(BuildingKind::TownHall, 20, 40, 160);
    expect_cost(BuildingKind::Clinic, 20, 30, 140);
    expect_cost(BuildingKind::School, 30, 30, 140);
    expect_cost(BuildingKind::Church, 20, 40, 160);
}

TEST(Buildings, ProductionRowsAreConsistent) {
    int production = 0;
    for (const BuildingRow& r : building_table()) {
        if (r.kind != BuildingKind::Apartment && r.family != Family::Commerce) EXPECT_EQ(r.cost.brick, 0) << r.name;
        if (r.family != Family::Production) continue;
        ++production;
        EXPECT_GT(r.jobs.count, 0) << r.name;
        EXPECT_NE(r.recipe.out, Material::Count) << r.name;
        EXPECT_GT(r.recipe.out_n, 0) << r.name;
        EXPECT_TRUE(r.needs_road) << r.name;
    }
    EXPECT_EQ(production, 3);
}

TEST(Buildings, NamesRoundTrip) {
    for (const BuildingRow& r : building_table()) {
        EXPECT_EQ(to_string(r.kind), r.name);
        const auto parsed = parse_building_kind(r.name);
        ASSERT_TRUE(parsed.has_value()) << r.name;
        EXPECT_EQ(*parsed, r.kind);
    }
    EXPECT_FALSE(parse_building_kind("castle").has_value());
}

TEST(Buildings, HousingRowsFollowTheSpec) {
    EXPECT_EQ(row_of(BuildingKind::HouseSmall).residents, 3);
    EXPECT_EQ(row_of(BuildingKind::House).residents, 6);
    EXPECT_EQ(row_of(BuildingKind::Townhouse).residents, 8);
    EXPECT_EQ(row_of(BuildingKind::Apartment).residents, 24);
    expect_cost(BuildingKind::HouseSmall, 7, 3, 22);
    expect_cost(BuildingKind::Townhouse, 18, 10, 54);
    const BuildingRow& block = row_of(BuildingKind::Apartment);
    EXPECT_EQ(block.cost.wood, 20);
    EXPECT_EQ(block.cost.stone, 8);
    EXPECT_EQ(block.cost.labour, 120);
    EXPECT_EQ(block.flats, 6);
    EXPECT_GT(block.cost.brick, 0);
    EXPECT_TRUE(block.needs_road);
    for (const BuildingRow& r : building_table()) {
        if (r.kind != BuildingKind::Apartment) EXPECT_EQ(r.flats, 1) << r.name;
        if (r.residents > 0) EXPECT_EQ(r.family, Family::Housing) << r.name;
    }
    EXPECT_TRUE(brick_has_a_use());
}

TEST(Buildings, CommerceRowsAreComplete) {
    struct Expected {
        BuildingKind kind;
        const char* name;
        std::uint16_t wood, stone, brick, labour;
        Occupation job;
        std::uint8_t jobs;
        std::uint16_t serves;
        const char* archetype;
    };
    const Expected rows[] = {
        {BuildingKind::Bakery, "bakery", 10, 6, 20, 40, Occupation::Baker, 2, 60, "@bakery"},
        {BuildingKind::Restaurant, "restaurant", 12, 6, 24, 48, Occupation::Cook, 2, 40, "@restaurant"},
        {BuildingKind::Shop, "shop", 8, 4, 16, 30, Occupation::ShopAssistant, 1, 40, "@shop"},
    };
    for (const Expected& e : rows) {
        const BuildingRow& r = row_of(e.kind);
        EXPECT_EQ(r.name, e.name);
        EXPECT_EQ(r.family, Family::Commerce) << e.name;
        EXPECT_EQ(r.cost.wood, e.wood) << e.name;
        EXPECT_EQ(r.cost.stone, e.stone) << e.name;
        EXPECT_EQ(r.cost.brick, e.brick) << e.name;
        EXPECT_EQ(r.cost.labour, e.labour) << e.name;
        EXPECT_EQ(r.jobs.occupation, e.job) << e.name;
        EXPECT_EQ(r.jobs.count, e.jobs) << e.name;
        EXPECT_EQ(r.serves, e.serves) << e.name;
        EXPECT_TRUE(r.needs_road) << e.name;
        EXPECT_EQ(r.archetype, e.archetype);
        EXPECT_EQ(r.residents, 0) << e.name;
        EXPECT_EQ(r.flats, 1) << e.name;
        EXPECT_EQ(r.recipe.out, Material::Count) << e.name << ": goods are not building materials";
    }
    int commerce = 0;
    for (const BuildingRow& r : building_table()) commerce += r.family == Family::Commerce;
    EXPECT_EQ(commerce, 3);
}
