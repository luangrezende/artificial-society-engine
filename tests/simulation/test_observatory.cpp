#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "ase/host.hpp"
#include "ase/population_query.hpp"
#include "brain/network.hpp"
#include "core/rng.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

namespace ase {
namespace {

bool eventually(const std::function<bool()>& pred, std::chrono::milliseconds limit = std::chrono::seconds(10)) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

std::unique_ptr<Simulation> make_sim(EngineConfig cfg) {
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}

void emit(Simulation& sim, EventKind k, AgentId a, AgentId b = kNoAgent, std::string note = {}) {
    sim.state().emit(SimEvent{sim.state().now(), k, a, b, Resource::Count, 0, sim.state().pop.pos[a], 0, std::move(note)});
}

constexpr std::uint32_t bit(view::EventCategory c) { return 1u << static_cast<unsigned>(c); }

TEST(Observatory, BirthSurvivesRoutineEventsThatFillTheFrameBuffer) {
    auto sim = make_sim(test::small_config(6));
    emit(*sim, EventKind::Birth, 0, 1, "Baby");
    for (int i = 0; i < 1000; ++i) emit(*sim, EventKind::ActionStarted, static_cast<AgentId>(i % 6));
    for (int i = 0; i < 600; ++i) emit(*sim, EventKind::Talk, 2, 3);
    const auto& recent = sim->recent_events();
    EXPECT_TRUE(std::ranges::none_of(recent, [](const SimEvent& e) { return e.kind == EventKind::Birth; }))
        << "the frame's event buffer was expected to lose the birth; the chronicle must not";
    view::TimelineQuery q;
    q.categories = bit(view::EventCategory::Life);
    const auto page = sim->timeline(q);
    ASSERT_EQ(page.items.size(), 1u);
    EXPECT_EQ(page.items[0].kind, "birth");
    EXPECT_EQ(page.items[0].note, "Baby");
    EXPECT_TRUE(page.items[0].vital);
    EXPECT_EQ(page.totals[static_cast<std::size_t>(view::EventCategory::Life)], 1u);
    EXPECT_EQ(page.totals[static_cast<std::size_t>(view::EventCategory::Social)], 600u);
    EXPECT_EQ(page.totals[static_cast<std::size_t>(view::EventCategory::Failure)], 0u) << "routine actions are not chronicled";
}

TEST(Observatory, VitalEventsOutliveEviction) {
    auto sim = make_sim(test::small_config(4));
    emit(*sim, EventKind::Death, 1, kNoAgent, "old_age");
    for (std::size_t i = 0; i < Chronicle::kCapacity + 10; ++i) emit(*sim, EventKind::Talk, 2, 3);
    view::TimelineQuery q;
    q.categories = bit(view::EventCategory::Life);
    const auto page = sim->timeline(q);
    EXPECT_TRUE(page.evicted);
    ASSERT_EQ(page.items.size(), 1u);
    EXPECT_EQ(page.items[0].kind, "death");
}

TEST(Observatory, TimelineFoldsRepeatsAndPagesOlderEvents) {
    auto sim = make_sim(test::small_config(6));
    for (int i = 0; i < 5; ++i) emit(*sim, EventKind::Talk, 0, 1);
    emit(*sim, EventKind::Talk, 0, 2);
    emit(*sim, EventKind::Gift, 4, 5);
    view::TimelineQuery q;
    auto page = sim->timeline(q);
    ASSERT_EQ(page.items.size(), 3u);
    EXPECT_EQ(page.items[0].kind, "gift");
    EXPECT_EQ(page.items[2].repeats, 5u);

    q.agent = 0;
    page = sim->timeline(q);
    ASSERT_EQ(page.items.size(), 2u);
    EXPECT_TRUE(std::ranges::all_of(page.items, [](const auto& it) { return it.a == 0 || it.b == 0; }));

    q = {};
    q.fold_repeats = false;
    q.limit = 2;
    page = sim->timeline(q);
    ASSERT_EQ(page.items.size(), 2u);
    EXPECT_TRUE(page.more);
    q.before_seq = page.items.back().seq;
    const auto older = sim->timeline(q);
    ASSERT_FALSE(older.items.empty());
    EXPECT_LT(older.items.front().seq, page.items.back().seq);
}

TEST(Observatory, CensusMirrorsThePopulation) {
    auto sim = make_sim(test::small_config(8));
    auto& p = sim->state().pop;
    p.mother[5] = 0;
    p.father[5] = 1;
    p.mother[7] = 5;
    p.health[3] = 41.6f;
    p.alive[6] = 0;
    const auto c = sim->census(nullptr);
    ASSERT_EQ(c.rows.size(), p.size());
    EXPECT_EQ(c.rows[5].generation, 1);
    EXPECT_EQ(c.rows[7].generation, 2);
    EXPECT_EQ(c.rows[0].generation, 0);
    EXPECT_EQ(c.rows[3].health, 42);
    EXPECT_FALSE(c.rows[6].alive());
    EXPECT_EQ(c.name(2), p.names[2]);
    EXPECT_EQ(c.actions.size(), kActionCount);

    const auto again = sim->census(&c);
    ASSERT_EQ(again.name_chunks.size(), 1u);
    EXPECT_EQ(again.name_chunks[0].get(), c.name_chunks[0].get()) << "unchanged names are shared, not copied";
}

TEST(Observatory, QueryFiltersAndSortsTheCensus) {
    auto sim = make_sim(test::small_config(10));
    auto& p = sim->state().pop;
    for (AgentId a = 0; a < p.size(); ++a) p.age_years[a] = 20.0f + static_cast<float>(a);
    p.alive[4] = 0;
    p.needs[2].thirst = 95;
    const auto c = sim->census(nullptr);

    view::PopulationQuery q;
    q.sort = view::PersonColumn::Age;
    q.descending = true;
    auto ids = view::query_population(c, q);
    ASSERT_EQ(ids.size(), 10u);
    EXPECT_EQ(ids.front(), 9u);
    EXPECT_EQ(ids.back(), 0u);

    q = {};
    q.filter.vital = view::PopulationFilter::Dead;
    EXPECT_EQ(view::query_population(c, q), std::vector<std::uint32_t>{4});

    q = {};
    q.filter.critical = true;
    EXPECT_EQ(view::query_population(c, q), std::vector<std::uint32_t>{2});

    q = {};
    q.filter.text = "#7";
    EXPECT_EQ(view::query_population(c, q), std::vector<std::uint32_t>{7});

    q = {};
    q.filter.text = p.names[3].substr(0, std::min<std::size_t>(p.names[3].size(), 4));
    const auto by_name = view::query_population(c, q);
    EXPECT_NE(std::ranges::find(by_name, 3u), by_name.end());

    q = {};
    q.filter.region = true;
    q.filter.x0 = q.filter.x1 = p.pos[1].x;
    q.filter.y0 = q.filter.y1 = p.pos[1].y;
    const auto here = view::query_population(c, q);
    EXPECT_NE(std::ranges::find(here, 1u), here.end());
    for (auto id : here) EXPECT_TRUE(p.pos[id] == p.pos[1]);
}

TEST(Observatory, PerAgentDecisionTallyMatchesTheWorld) {
    auto sim = make_sim(test::small_config(8));
    sim->run_ticks(60);
    const auto& cm = sim->cognition_metrics();
    std::uint64_t sum = 0, invalid = 0;
    const auto& t = sim->observatory().decisions;
    for (std::size_t a = 0; a < t.by_source.size(); ++a) {
        for (auto v : t.by_source[a]) sum += v;
        invalid += t.invalid[a];
    }
    EXPECT_GT(sum, 0u);
    EXPECT_EQ(sum, cm.applied + cm.invalid);
    EXPECT_EQ(invalid, cm.invalid);
    const auto d = sim->agent_detail(0);
    EXPECT_EQ(d.decided_utility + d.decided_neural + d.decided_llm + d.decided_fallback + d.decided_replay,
              t.by_source.size() ? t.by_source[0][0] + t.by_source[0][1] + t.by_source[0][2] + t.by_source[0][3] + t.by_source[0][4] : 0u);
}

TEST(Observatory, HiddenActivationsRebuildTheNetworksValue) {
    for (const bool heads : {false, true}) {
        BrainSystem b;
        b.configure(8, 0, heads);
        b.resize(2);
        for (AgentId a = 0; a < 2; ++a) b.init_agent(a, 1000 + a, 1.0f);
        Rng rng(5, 6);
        BrainInput x{};
        for (std::size_t i = 0; i < kStateFeatures; ++i) x[i] = rng.unit() * 2.0f - 1.0f;
        x[kStateFeatures + 3] = 1.0f;
        b.train(1, x, 2.0f, 0.1f, 10.0f, 5.0f);
        const auto net = b.layers(1);
        ASSERT_EQ(net.hidden, 8u);
        ASSERT_EQ(net.heads, heads ? kActionCount : 1u);
        std::vector<float> act(net.hidden);
        b.hidden_activations(1, x, act);
        const std::size_t k = b.head(x);
        EXPECT_EQ(k, heads ? 3u : 0u);
        float q = net.b2[k];
        for (std::size_t h = 0; h < net.hidden; ++h) {
            EXPECT_GE(act[h], 0.0f);
            q += net.w2[k * net.hidden + h] * act[h];
        }
        EXPECT_FLOAT_EQ(q, b.forward(1, x)) << "action heads " << heads;
    }
}

TEST(Observatory, AgentDetailExplainsTheLastChoiceNeuronByNeuron) {
    auto cfg = test::small_config(8);
    cfg.brain.enabled = true;
    cfg.brain.hidden = 6;
    auto sim = make_sim(cfg);
    const auto before = sim->agent_detail(0);
    EXPECT_TRUE(before.brain.neurons.empty()) << "no choice weighed yet";
    sim->run_ticks(60);
    const auto d = sim->agent_detail(0);
    ASSERT_EQ(d.brain.neurons.size(), 6u);
    EXPECT_FALSE(d.brain.last_action.empty());
    ASSERT_EQ(d.brain.input_weights.size(), 6u * d.brain.inputs);
    float q = d.brain.out_bias;
    for (const auto& n : d.brain.neurons) q += n.activation * n.out_weight;
    EXPECT_NEAR(q, d.brain.last_value, 1e-4f);
    const auto net = sim->state().brain.layers(0);
    EXPECT_FLOAT_EQ(d.brain.input_weights[1 * d.brain.inputs + 2], net.w1[2 * net.hidden + 1]);
    EXPECT_FLOAT_EQ(d.brain.neurons[4].bias, net.b1[4]);
}

TEST(Observatory, SocietyCountsTiesAndSamplesEachDay) {
    auto sim = make_sim(test::small_config(12));
    sim->run_ticks(kTicksPerDay + 2);
    const auto o = sim->society();
    EXPECT_EQ(o.affinity.count, o.directed_ties);
    EXPECT_LE(o.pairs, o.directed_ties);
    EXPECT_GE(o.pairs * 2, o.directed_ties);
    EXPECT_EQ(o.history.size(), 1u);
    EXPECT_EQ(o.alive, sim->state().pop.alive_count());
    std::uint32_t by_gen = 0;
    for (auto v : o.alive_by_generation) by_gen += v;
    EXPECT_EQ(by_gen, o.alive);
}

HostOptions host_options(EngineConfig cfg) {
    HostOptions o;
    o.config_json = config_to_json(cfg).dump();
    return o;
}

TEST(Observatory, SummaryReportsUnknownValidityAndNeuralDecisions) {
    auto cfg = test::small_config(8);
    cfg.brain.enabled = true;
    Host h(host_options(cfg));
    auto s = h.summary();
    ASSERT_TRUE(s);
    EXPECT_FALSE(s->valid_rate_known) << "no decision was validated yet";
    EXPECT_TRUE(s->brain_enabled);
    EXPECT_GT(s->brain_params, 0u);
    EXPECT_EQ(s->cognition_mode, "baseline");
    h.execute("step 40");
    ASSERT_TRUE(eventually([&] { return h.summary()->tick >= 40; }));
    s = h.summary();
    EXPECT_TRUE(s->valid_rate_known);
    EXPECT_GT(s->neural_decisions, 0u) << "a network-driven world must not report zero decisions";
    EXPECT_EQ(s->neural_decisions + s->utility_decisions + s->llm_decisions + s->fallback_decisions + s->replay_decisions,
              s->applied + s->invalid);
}

TEST(Observatory, HostPublishesFeedsOnlyWhileWatched) {
    Host h(host_options(test::small_config(10)));
    EXPECT_FALSE(h.census());
    h.watch_census(true);
    h.watch_society(true);
    h.watch_timeline(view::TimelineQuery{});
    h.watch_agents({3, 1});
    ASSERT_TRUE(eventually([&] { return h.census() && h.society() && h.timeline() && h.agent_details(); }));
    EXPECT_EQ(h.census()->rows.size(), 10u);
    const auto d = h.agent_details();
    ASSERT_EQ(d->size(), 2u);
    EXPECT_EQ((*d)[0].id, 3u);
    EXPECT_EQ((*d)[1].id, 1u);

    const auto epoch = h.world_epoch();
    h.restart();
    EXPECT_GT(h.world_epoch(), epoch);
    ASSERT_TRUE(eventually([&] { return h.census() != nullptr; }));

    h.watch_census(false);
    h.watch_agents({});
    EXPECT_FALSE(h.census());
    EXPECT_FALSE(h.agent_details());
}

TEST(Observatory, AgentDetailCarriesLifeAndPath) {
    auto sim = make_sim(test::small_config(6));
    auto& p = sim->state().pop;
    p.mother[4] = 0;
    p.father[4] = 1;
    emit(*sim, EventKind::Birth, 0, 4, p.names[4]);
    emit(*sim, EventKind::Talk, 2, 3);
    const auto d = sim->agent_detail(4);
    EXPECT_EQ(d.generation, 1);
    ASSERT_EQ(d.life.size(), 1u);
    EXPECT_EQ(d.life[0].kind, "birth");
    EXPECT_EQ(d.x, p.pos[4].x);
    EXPECT_EQ(d.path.size(), p.path[4].size());
}

TEST(Observatory, ReadingTheFeedsNeverChangesTheWorld) {
    auto cfg = test::small_config(12);
    cfg.brain.enabled = true;
    auto plain = make_sim(cfg);
    auto watched = make_sim(cfg);
    const view::Census* previous = nullptr;
    view::Census census;
    for (int t = 0; t < kTicksPerDay + 20; ++t) {
        plain->run_ticks(1);
        watched->run_ticks(1);
        census = watched->census(previous);
        previous = &census;
        (void)watched->timeline(view::TimelineQuery{});
        (void)watched->society();
        for (AgentId a = 0; a < 3; ++a) (void)watched->agent_detail(a);
    }
    EXPECT_EQ(state_hash(watched->state()), state_hash(plain->state()));
}

TEST(Observatory, HostWithFeedsRunsTheSameWorldAsHostWithout) {
    auto cfg = test::small_config(30);
    cfg.brain.enabled = true;
    constexpr std::uint64_t kTicks = 3 * kTicksPerDay;
    auto other = cfg;
    other.output_dir = test::temp_dir("run-watched");
    Host plain(host_options(cfg)), watched(host_options(other));
    watched.watch_census(true);
    watched.watch_society(true);
    watched.watch_timeline(view::TimelineQuery{});
    watched.watch_agents({0, 1, 2});
    plain.step(kTicks);
    watched.step(kTicks);
    ASSERT_TRUE(eventually([&] { return plain.summary()->tick >= kTicks && watched.summary()->tick >= kTicks; }, std::chrono::seconds(60)));
    const auto a = plain.summary(), b = watched.summary();
    EXPECT_EQ(a->tick, b->tick);
    EXPECT_EQ(a->alive, b->alive);
    EXPECT_EQ(a->births, b->births);
    EXPECT_EQ(a->deaths, b->deaths);
    EXPECT_EQ(a->relationships, b->relationships);
    EXPECT_EQ(a->applied, b->applied);
}

}  // namespace
}  // namespace ase
