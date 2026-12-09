#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <numeric>

#include <sqlite3.h>

#include "cognition/cognition.hpp"
#include "inference/backend.hpp"
#include "persistence/event_log.hpp"
#include "persistence/snapshot.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {
std::unique_ptr<Simulation> make_sim(EngineConfig cfg, bool log, std::shared_ptr<IInferenceBackend> backend = nullptr) {
    SimulationOptions o;
    o.write_log = log;
    o.autosave = false;
    o.backend = std::move(backend);
    auto sim = std::make_unique<Simulation>(std::move(cfg), std::move(o));
    sim->initialize();
    return sim;
}
}  // namespace

TEST(Snapshot, LoadedWorldFindsItsOwnStorehouses) {
    auto cfg = test::small_config(1500);
    cfg.world.width = cfg.world.height = 192;
    auto sim = make_sim(cfg, false);
    auto path = test::temp_dir("snap") / "s.snap";
    sim->save(path);

    auto other = make_sim(test::small_config(3, 999), false);
    other->load(path);
    const auto& w = other->state().world;
    ASSERT_EQ(w.storehouses().size(), 3u);
    for (BuildingId id : w.storehouses()) EXPECT_EQ(w.building(id)->kind, BuildingKind::Storehouse);
}

TEST(Snapshot, RoundTripPreservesState) {
    auto sim = make_sim(test::small_config(12), false);
    sim->run_ticks(kTicksPerDay + 17);
    auto path = test::temp_dir("snap") / "s.snap";
    auto before = state_hash(sim->state());
    sim->save(path);

    auto other = make_sim(test::small_config(3, 999), false);
    other->load(path);
    EXPECT_EQ(state_hash(other->state()), before);
    EXPECT_EQ(other->state().pop.size(), 12u);
    EXPECT_TRUE(other->conservation_ok());
}

TEST(Snapshot, ResumedRunMatchesUninterruptedRun) {
    auto cfg = test::small_config(12, 4);
    auto straight = make_sim(cfg, false);
    straight->run_ticks(2 * kTicksPerDay);

    auto first = make_sim(cfg, false);
    first->run_ticks(kTicksPerDay);
    auto path = test::temp_dir("resume") / "s.snap";
    first->save(path);
    first.reset();

    auto resumed = make_sim(test::small_config(2, 1), false);
    resumed->load(path);
    resumed->run_ticks(kTicksPerDay);
    EXPECT_EQ(state_hash(resumed->state()), state_hash(straight->state()));
}

namespace {
struct Vital {
    std::uint64_t tick;
    std::string kind;
    std::int32_t a, b;
    std::string note;
    bool operator==(const Vital&) const = default;
};

std::vector<Vital> vital_events(const Simulation& sim) {
    view::TimelineQuery q;
    q.limit = 10'000;
    std::vector<Vital> out;
    for (const auto& it : sim.timeline(q).items)
        if (it.vital) out.push_back({it.tick, it.kind, it.a, it.b, it.note});
    return out;
}

std::vector<std::uint32_t> decisions_per_person(const Simulation& sim) {
    std::vector<std::uint32_t> out;
    for (const auto& r : sim.census(nullptr).rows) out.push_back(r.decisions);
    return out;
}
}  // namespace

TEST(Snapshot, LoadedWorldKeepsItsChronicleAndDailySamplesUpToTheSnapshot) {
    auto cfg = test::small_config(8);
    cfg.output_dir = test::temp_dir("chronicle");
    auto sim = make_sim(cfg, true);
    sim->run_ticks(kTicksPerDay);
    auto& s = sim->state();
    s.emit(SimEvent{s.now(), EventKind::Death, 2, kNoAgent, Resource::Count, 0, s.pop.pos[2], 0, "starvation"});
    s.emit(SimEvent{s.now(), EventKind::Birth, 0, 1, Resource::Count, 0, s.pop.pos[0], 0, "Baby Test"});
    sim->run_ticks(10);
    const auto path = cfg.output_dir / "society.snap";
    sim->save(path);
    const auto vital = vital_events(*sim);
    const auto decisions = decisions_per_person(*sim);
    const auto days = sim->observatory().days;
    ASSERT_EQ(days.size(), 1u);
    ASSERT_GE(vital.size(), 2u);
    ASSERT_GT(std::accumulate(decisions.begin(), decisions.end(), 0u), 0u);

    sim->run_ticks(5);
    s.emit(SimEvent{s.now(), EventKind::Death, 3, kNoAgent, Resource::Count, 0, s.pop.pos[3], 0, "after the snapshot"});
    sim.reset();

    auto viewer = make_sim(test::small_config(3, 999), false);
    viewer->load(path);
    EXPECT_EQ(vital_events(*viewer), vital);
    EXPECT_EQ(decisions_per_person(*viewer), decisions);
    ASSERT_EQ(viewer->observatory().days.size(), days.size());
    const auto& day = viewer->observatory().days.front();
    EXPECT_EQ(day.day, days.front().day);
    EXPECT_EQ(day.alive, days.front().alive);
    EXPECT_EQ(day.ties, days.front().ties);
    EXPECT_FLOAT_EQ(day.happiness, days.front().happiness);
    EXPECT_EQ(day.affinity, days.front().affinity);

    SimulationOptions o;
    o.write_log = true;
    o.autosave = false;
    auto resumed = std::make_unique<Simulation>(test::small_config(3, 999), std::move(o));
    resumed->load(path);
    EXPECT_EQ(vital_events(*resumed), vital);
    EXPECT_EQ(decisions_per_person(*resumed), decisions);
}

namespace {
std::string file_bytes(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::int64_t rows(const std::filesystem::path& path, const char* cmp, Tick t) {
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        return -1;
    }
    const auto sql = std::string("SELECT (SELECT count(*) FROM events WHERE tick ") + cmp + " ?1) + (SELECT count(*) FROM decisions WHERE applied " +
                     cmp + " ?1) + (SELECT count(*) FROM metrics WHERE tick " + cmp + " ?1)";
    sqlite3_stmt* q = nullptr;
    sqlite3_prepare_v2(db, sql.c_str(), -1, &q, nullptr);
    sqlite3_bind_int64(q, 1, static_cast<sqlite3_int64>(t));
    const std::int64_t n = sqlite3_step(q) == SQLITE_ROW ? sqlite3_column_int64(q, 0) : -1;
    sqlite3_finalize(q);
    sqlite3_close(db);
    return n;
}
}  // namespace

TEST(EventLog, ASecondRunOnABusyFolderWritesToItsOwnFolder) {
    auto cfg = test::small_config(8, 21);
    cfg.output_dir = test::temp_dir("busy");
    auto first = make_sim(cfg, true);
    first->run_ticks(30);

    std::unique_ptr<Simulation> second;
    ASSERT_NO_THROW(second = make_sim(cfg, true));
    second->run_ticks(30);
    const auto own = second->state().cfg.output_dir;
    EXPECT_NE(own, cfg.output_dir);
    second.reset();
    first.reset();

    EXPECT_GT(rows(cfg.output_dir / "history.db", ">=", 0), 0);
    EXPECT_GT(rows(own / "history.db", ">=", 0), 0);
}

TEST(Snapshot, ResumingARunNeverWritesIntoTheRunItCameFrom) {
    auto cfg = test::small_config(8, 21);
    cfg.output_dir = test::temp_dir("origin");
    {
        auto sim = make_sim(cfg, true);
        sim->run_ticks(kTicksPerDay);
        sim->save(sim->default_snapshot());
        sim->run_ticks(30);
    }
    const auto snap = cfg.output_dir / "society.snap";
    const auto history = cfg.output_dir / "history.db";
    const auto snap_bytes = file_bytes(snap), history_bytes = file_bytes(history);
    const Tick t = kTicksPerDay;
    const auto past = rows(history, "<", t);
    ASSERT_GT(past, 0);
    ASSERT_GT(rows(history, ">=", t), 0) << "the run went on after its snapshot";

    SimulationOptions o;
    o.autosave = false;
    auto resumed = std::make_unique<Simulation>(test::small_config(3, 999), std::move(o));
    resumed->load(snap);
    const auto first = decisions_per_person(*resumed);
    const auto out = resumed->state().cfg.output_dir;
    EXPECT_EQ(out, cfg.output_dir / "resumed-t144");
    EXPECT_FALSE(std::filesystem::exists(out)) << "a loaded world that is only looked at writes nothing";
    resumed->run_ticks(20);
    resumed->save(resumed->default_snapshot());
    resumed.reset();

    EXPECT_EQ(file_bytes(history), history_bytes);
    EXPECT_EQ(file_bytes(snap), snap_bytes);
    EXPECT_EQ(rows(out / "history.db", "<", t), past) << "the resumed history starts with the past it remembers";
    EXPECT_GT(rows(out / "history.db", ">=", t), 0);

    auto again = make_sim(test::small_config(3, 999), false);
    again->load(out / "society.snap");
    const auto later = decisions_per_person(*again);
    ASSERT_GE(later.size(), first.size());
    for (std::size_t i = 0; i < first.size(); ++i) EXPECT_GE(later[i], first[i]);
    EXPECT_GT(std::accumulate(later.begin(), later.end(), 0u), std::accumulate(first.begin(), first.end(), 0u));

    SimulationOptions into_origin;
    into_origin.resume_dir = cfg.output_dir;
    Simulation clash(test::small_config(3, 999), std::move(into_origin));
    EXPECT_THROW(clash.load(snap), std::runtime_error);
    EXPECT_EQ(file_bytes(history), history_bytes);
}

TEST(Snapshot, FirstDayAfterLoadingCountsOnlyItsOwnBirthsAndDeaths) {
    auto sim = make_sim(test::small_config(8), false);
    sim->state().counters.births = 5;
    sim->state().counters.deaths = 4;
    const auto path = test::temp_dir("day-sample") / "s.snap";
    sim->save(path);

    auto other = make_sim(test::small_config(3, 999), false);
    other->load(path);
    other->run_ticks(kTicksPerDay);
    const auto before_sample = other->state().counters;
    other->run_ticks(1);
    const auto& days = other->observatory().days;
    ASSERT_EQ(days.size(), 1u);
    EXPECT_EQ(days.front().births, before_sample.births - 5);
    EXPECT_EQ(days.front().deaths, before_sample.deaths - 4);
}

TEST(Snapshot, LoadedWorldKeepsEachPersonsModelTokensAndLatency) {
    auto cfg = test::small_config(10, 8);
    cfg.cognition.mode = CognitionMode::Hybrid;
    cfg.output_dir = test::temp_dir("llm-use");
    auto sim = make_sim(cfg, true, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 3, .seed = 77})));
    sim->run_ticks(kTicksPerDay);
    const auto& t = sim->observatory().decisions;
    std::uint64_t calls = 0;
    AgentId busiest = 0;
    for (AgentId a = 0; a < t.llm.size(); ++a) {
        calls += t.llm[a].calls;
        if (t.llm[a].calls > t.llm[busiest].calls) busiest = a;
    }
    ASSERT_GT(calls, 0u);
    EXPECT_EQ(calls, sim->cognition_metrics().llm_decisions);
    const auto use = t.llm[busiest];
    const auto d = sim->agent_detail(busiest);
    EXPECT_EQ(d.llm_calls, use.calls);
    EXPECT_EQ(d.llm_prompt_tokens, use.prompt_tokens);
    EXPECT_GT(d.llm_prompt_tokens, 0u);
    EXPECT_DOUBLE_EQ(d.llm_latency_mean_ms, use.latency_ms / use.calls);
    EXPECT_GE(d.llm_latency_max_ms, d.llm_latency_mean_ms);
    const auto path = cfg.output_dir / "society.snap";
    sim->save(path);
    sim.reset();

    auto viewer = make_sim(test::small_config(3, 999), false);
    viewer->load(path);
    const auto again = viewer->agent_detail(busiest);
    EXPECT_EQ(again.llm_calls, d.llm_calls);
    EXPECT_EQ(again.llm_prompt_tokens, d.llm_prompt_tokens);
    EXPECT_EQ(again.llm_gen_tokens, d.llm_gen_tokens);
    EXPECT_DOUBLE_EQ(again.llm_latency_mean_ms, d.llm_latency_mean_ms);
    EXPECT_DOUBLE_EQ(again.llm_latency_max_ms, d.llm_latency_max_ms);
    EXPECT_DOUBLE_EQ(again.llm_queue_mean_ms, d.llm_queue_mean_ms);
}

TEST(Snapshot, CorruptionIsDetected) {
    auto sim = make_sim(test::small_config(5), false);
    sim->run_ticks(20);
    auto path = test::temp_dir("corrupt") / "s.snap";
    sim->save(path);
    {
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(200);
        char c = 0;
        f.read(&c, 1);
        f.seekp(200);
        c = static_cast<char>(c ^ 0x5A);
        f.write(&c, 1);
    }
    auto other = make_sim(test::small_config(5), false);
    EXPECT_THROW(other->load(path), std::runtime_error);
}

TEST(Snapshot, TruncatedFileIsRejected) {
    auto sim = make_sim(test::small_config(5), false);
    auto path = test::temp_dir("trunc") / "s.snap";
    sim->save(path);
    std::filesystem::resize_file(path, std::filesystem::file_size(path) / 2);
    auto other = make_sim(test::small_config(5), false);
    EXPECT_THROW(other->load(path), std::runtime_error);
}

TEST(Snapshot, PreviousSnapshotIsKeptAsBackup) {
    auto sim = make_sim(test::small_config(5), false);
    auto path = test::temp_dir("bak") / "s.snap";
    sim->save(path);
    sim->run_ticks(3);
    sim->save(path);
    auto bak = path;
    bak += ".bak";
    EXPECT_TRUE(std::filesystem::exists(bak));
}

TEST(Replay, AsyncModelRunIsReproducedFromTheDecisionLog) {
    auto cfg = test::small_config(10, 8);
    cfg.cognition.mode = CognitionMode::Hybrid;
    cfg.cognition.inference.slots = 4;
    // Variable completion order across 4 slots makes arrival ticks timing-dependent.
    auto sim = make_sim(cfg, true, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 3, .seed = 77})));
    sim->run_ticks(kTicksPerDay);
    auto original = state_hash(sim->state());
    auto db = sim->state().cfg.output_dir / "history.db";
    sim->shutdown();

    CognitionMetrics cm;
    auto replay = std::make_unique<ReplayCognition>(EventLog::load_replay(db), cm);
    auto* rp = replay.get();
    SimulationOptions o;
    o.write_log = false;
    o.autosave = false;
    o.cognition = std::move(replay);
    auto cfg2 = cfg;
    cfg2.output_dir = test::temp_dir("replay");
    Simulation again(cfg2, std::move(o));
    again.initialize();
    again.run_ticks(kTicksPerDay);
    EXPECT_EQ(rp->divergences(), 0u);
    EXPECT_EQ(state_hash(again.state()), original);
}

TEST(Replay, LiveSettingChangesAreReplayedBeforeTheTickTheyTookEffect) {
    auto cfg = test::small_config(12, 4);
    auto sim = make_sim(cfg, true);
    sim->run_ticks(kTicksPerDay / 2);
    auto next = sim->state().cfg;
    next.life.days_per_year = 0.05f;
    next.communication.limited = true;
    next.communication.max_messages_per_day = 0;
    next.population.size = 99;
    sim->apply_live_settings(next);
    sim->apply_live_settings(next);
    EXPECT_EQ(sim->state().cfg.population.size, 12) << "only live settings may change in a running world";
    sim->run_ticks(kTicksPerDay + kTicksPerDay / 2);
    const auto original = state_hash(sim->state());
    sim->log().flush();
    const auto db = sim->log().path();
    sim->shutdown();

    const auto changes = EventLog::load_setting_changes(db);
    ASSERT_EQ(changes.size(), 1u) << "a change that changes nothing is not recorded";
    EXPECT_EQ(changes[0].tick, kTicksPerDay / 2);

    auto cfg2 = cfg;
    cfg2.output_dir = test::temp_dir("replay-live");
    auto again = make_sim(cfg2, false);
    EXPECT_EQ(run_with_setting_changes(*again, 2 * kTicksPerDay, changes), 1u);
    EXPECT_EQ(state_hash(again->state()), original);

    auto without = make_sim(cfg2, false);
    without->run_ticks(2 * kTicksPerDay);
    EXPECT_NE(state_hash(without->state()), original);
}

TEST(EventLog, HistoryWithoutSettingsTableHasNoSettingChanges) {
    auto db = test::temp_dir("no-settings") / "history.db";
    {
        sqlite3* raw = nullptr;
        ASSERT_EQ(sqlite3_open(db.string().c_str(), &raw), SQLITE_OK);
        ASSERT_EQ(sqlite3_exec(raw, "CREATE TABLE metrics(tick INTEGER, json TEXT);", nullptr, nullptr, nullptr), SQLITE_OK);
        sqlite3_close(raw);
    }
    EXPECT_TRUE(EventLog::load_setting_changes(db).empty());
}

TEST(EventLog, ExportWritesJsonlAndCsv) {
    auto sim = make_sim(test::small_config(6), true);
    sim->run_ticks(kTicksPerHour * 4);
    sim->log().flush();
    auto db = sim->log().path();
    sim->shutdown();
    auto out = test::temp_dir("export");
    auto files = EventLog::export_all(db, out);
    ASSERT_EQ(files.size(), 4u);
    for (const auto& f : files) EXPECT_GT(std::filesystem::file_size(f), 0u) << f;
}

TEST(EventLog, LogFromAnOlderSchemaFailsAtOpenWithAClearError) {
    auto db = test::temp_dir("schema") / "history.db";
    {
        sqlite3* raw = nullptr;
        ASSERT_EQ(sqlite3_open(db.string().c_str(), &raw), SQLITE_OK);
        const char* v0 =
            "CREATE TABLE decisions(requested INTEGER, applied INTEGER, agent INTEGER, source TEXT, trig TEXT,"
            " valid INTEGER, why TEXT, decision TEXT, raw TEXT, error TEXT, latency_ms REAL, queue_ms REAL,"
            " prompt_tokens INTEGER, gen_tokens INTEGER);";
        ASSERT_EQ(sqlite3_exec(raw, v0, nullptr, nullptr, nullptr), SQLITE_OK);
        sqlite3_close(raw);
    }
    EventLog log;
    try {
        log.open(db, "{}");
        FAIL() << "open accepted a decisions table without the batch column";
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find("incompatible"), std::string::npos) << e.what();
    }
    EXPECT_FALSE(log.is_open());
}

TEST(EventLog, AFreshRunSetsAsidePreviousHistoryInsteadOfAppending) {
    auto cfg = test::small_config(4);
    {
        auto first = make_sim(cfg, true);
        first->run_ticks(6);
        first->shutdown();
    }
    auto second = make_sim(cfg, true);
    second->run_ticks(3);
    second->shutdown();
    std::size_t kept = 0;
    for (const auto& e : std::filesystem::directory_iterator(cfg.output_dir))
        if (e.path().filename().string().starts_with("history-") && e.path().extension() == ".db") ++kept;
    EXPECT_EQ(kept, 1u);
    for (const auto& r : EventLog::load_replay(cfg.output_dir / "history.db")) EXPECT_LE(r.applied, 3u);
}
