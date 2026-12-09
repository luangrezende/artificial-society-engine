#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "ase/genesis_host.hpp"
#include "genesis/lab.hpp"

using namespace ase;

namespace {

GenesisOptions small_lab() {
    GenesisOptions o;
    o.sets = {"people=4", "nature.size=24"};
    o.seed = 3;
    return o;
}

genesis::Lab same_lab_direct() {
    nlohmann::json root;
    genesis::apply_setting(root, "people=4");
    genesis::apply_setting(root, "genesis_lab.nature.size=24");
    genesis::Lab lab;
    lab.init(genesis::lab_config_from_json(root), 3);
    return lab;
}

}  // namespace

TEST(GenesisHost, FrameShowsWhatTheLabHolds) {
    GenesisHost host(small_lab());
    host.step(300);
    genesis::Lab lab = same_lab_direct();
    for (int i = 0; i < 300; ++i) lab.step();
    EXPECT_EQ(host.state_hash(), lab.state_hash());

    const auto f = host.frame();
    ASSERT_TRUE(f);
    EXPECT_EQ(f->tick, 300u);
    EXPECT_EQ(f->size, 24);
    EXPECT_EQ(f->cells.size(), 24u * 24u);
    ASSERT_EQ(f->people.size(), 4u);
    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_EQ(f->people[i].name, lab.people()[i].name);
        EXPECT_EQ(f->people[i].x, lab.people()[i].pos.x);
        EXPECT_EQ(f->people[i].y, lab.people()[i].pos.y);
    }
    EXPECT_EQ(f->elements.size(), lab.structures().elements().size());
    EXPECT_EQ(f->discoveries.size(), lab.discoveries().size());
    std::size_t loose = 0;
    for (const genesis::Piece& p : lab.nature().pieces()) loose += !p.gone && !p.placed;
    EXPECT_EQ(f->loose.size(), loose);
    EXPECT_EQ(f->matters.size(), genesis::kMatterCount);
    EXPECT_EQ(f->properties.size(), genesis::kPropertyCount);
    EXPECT_EQ(host.frame().get(), f.get());  // unchanged lab, same frame
    host.step();
    EXPECT_NE(host.frame().get(), f.get());
}

TEST(GenesisHost, PersonDetailPutsBeliefNextToTheEngineTruth) {
    GenesisHost host(small_lab());
    host.step(600);
    const auto d = host.person(1);
    ASSERT_TRUE(d);
    ASSERT_EQ(d->beliefs.size(), genesis::kMatterCount);
    for (std::size_t m = 0; m < genesis::kMatterCount; ++m) {
        ASSERT_EQ(d->beliefs[m].size(), genesis::kPropertyCount);
        for (std::size_t q = 0; q < genesis::kPropertyCount; ++q)
            EXPECT_EQ(d->beliefs[m][q].truth, genesis::typical(static_cast<genesis::Matter>(m))[q]);
    }
    EXPECT_EQ(d->stability.size(), genesis::kStructFeatures);
    EXPECT_EQ(d->shelter_wet.size(), genesis::kShelterFeatures);
    EXPECT_FALSE(host.person(4));
    EXPECT_FALSE(host.person(-1));
}

TEST(GenesisHost, RecordedBeliefsMatchTheirDiscoveries) {
    GenesisHost host(small_lab());
    host.step(6 * 144);
    const auto f = host.frame();
    int checked = 0;
    for (const auto& dis : f->discoveries) {
        if (dis.kind != "property" && dis.kind != "misconception") continue;
        const auto d = host.person(dis.author);
        ASSERT_TRUE(d);
        std::size_t m = 0, q = 0;
        while (m < f->matters.size() && f->matters[m] != dis.matter) ++m;
        while (q < f->properties.size() && f->properties[q] != dis.property) ++q;
        ASSERT_LT(m, f->matters.size());
        ASSERT_LT(q, f->properties.size());
        EXPECT_EQ(d->beliefs[m][q].recorded, dis.kind == "property" ? 1 : 2);
        ++checked;
    }
    EXPECT_GT(checked, 0);
}

TEST(GenesisHost, PausedClockDoesNotMoveAndPlayingRunsAtItsSpeed) {
    GenesisHost host(small_lab());
    host.set_speed(10.0);
    host.advance(1.0, 1000.0);
    EXPECT_EQ(host.tick(), 0u);
    host.play();
    host.advance(0.5, 1000.0);
    EXPECT_EQ(host.tick(), 5u);
    host.advance(30.0, 1000.0);  // a stalled frame owes at most one second of ticks
    EXPECT_EQ(host.tick(), 15u);
    host.pause();
    host.advance(1.0, 1000.0);
    EXPECT_EQ(host.tick(), 15u);
}

TEST(GenesisHost, SavedLabContinuesWithTheSameHash) {
    const auto file = std::filesystem::temp_directory_path() / "ase-genesis-host-test" / "lab.json";
    GenesisHost a(small_lab());
    a.step(200);
    a.save(file);
    GenesisOptions o;
    o.load = file;
    GenesisHost b(o);
    EXPECT_EQ(b.tick(), 200u);
    a.step(150);
    b.step(150);
    EXPECT_EQ(a.state_hash(), b.state_hash());
    std::filesystem::remove_all(file.parent_path());
}

TEST(GenesisHost, CellDetailListsWhatStandsAndWhoSleepsThere) {
    GenesisHost host(small_lab());
    host.step(8 * 144);
    const auto f = host.frame();
    int homes = 0;
    for (const auto& p : f->people) {
        if (p.home_x < 0) continue;
        const auto c = host.cell(p.home_x, p.home_y);
        ASSERT_TRUE(c);
        EXPECT_NE(std::find(c->homes.begin(), c->homes.end(), p.id), c->homes.end());
        bool listed = false;
        for (const auto& s : f->shelters) listed |= s.x == p.home_x && s.y == p.home_y;
        EXPECT_TRUE(listed);
        EXPECT_EQ(p.home_sheltered, c->shelter.rain >= genesis::kShelteredRain);
        ++homes;
    }
    EXPECT_GT(homes, 0);
    EXPECT_FALSE(host.cell(-1, 0));
    EXPECT_FALSE(host.cell(0, 24));
}

TEST(GenesisHost, LoadingRejectsAMissingFile) {
    GenesisOptions o;
    o.load = std::filesystem::temp_directory_path() / "ase-genesis-host-test-missing" / "lab.json";
    EXPECT_THROW(GenesisHost{o}, std::runtime_error);
}
