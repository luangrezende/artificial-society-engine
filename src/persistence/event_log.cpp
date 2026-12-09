#include "persistence/event_log.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <chrono>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>

#include <sqlite3.h>

namespace ase {

namespace {

class Stmt {
public:
    Stmt(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &s_, nullptr) != SQLITE_OK)
            throw std::runtime_error(std::string("sqlite prepare: ") + sqlite3_errmsg(db));
    }
    ~Stmt() { sqlite3_finalize(s_); }
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;
    sqlite3_stmt* get() { return s_; }
    void i(int col, std::int64_t v) { sqlite3_bind_int64(s_, col, v); }
    void d(int col, double v) { sqlite3_bind_double(s_, col, v); }
    void t(int col, const std::string& v) { sqlite3_bind_text(s_, col, v.c_str(), static_cast<int>(v.size()), SQLITE_TRANSIENT); }
    void run() {
        sqlite3_step(s_);
        sqlite3_reset(s_);
        sqlite3_clear_bindings(s_);
    }

private:
    sqlite3_stmt* s_ = nullptr;
};

std::string col_text(sqlite3_stmt* s, int c) {
    auto p = sqlite3_column_text(s, c);
    return p ? reinterpret_cast<const char*>(p) : "";
}

std::string csv_escape(const std::string& v) {
    if (v.find_first_of(",\"\n") == std::string::npos) return v;
    std::string o = "\"";
    for (char c : v) {
        if (c == '"') o += '"';
        o += c;
    }
    return o + "\"";
}

}  // namespace

EventLog::~EventLog() { close(); }

void EventLog::exec(const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db_, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        std::string msg = err ? err : "?";
        sqlite3_free(err);
        throw std::runtime_error("sqlite: " + msg);
    }
}

namespace {
constexpr const char* kInsertEvent = "INSERT INTO events VALUES(?,?,?,?,?,?,?,?,?,?)";
constexpr const char* kInsertDecision = "INSERT INTO decisions VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)";
constexpr const char* kInsertMetrics = "INSERT INTO metrics VALUES(?,?)";
constexpr const char* kInsertReflection = "INSERT INTO reflections VALUES(?,?,?,?,?,?,?,?,?,?)";
constexpr const char* kInsertSetting = "INSERT INTO settings VALUES(?,?)";
}  // namespace

void EventLog::open(const std::filesystem::path& path, const std::string& manifest_json) {
    close();
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    if (sqlite3_open(path.string().c_str(), &db_) != SQLITE_OK) {
        std::string msg = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error("cannot open event log: " + msg);
    }
    path_ = path;
    exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;");
    exec("CREATE TABLE IF NOT EXISTS runs(id INTEGER PRIMARY KEY, started TEXT, manifest TEXT);"
         "CREATE TABLE IF NOT EXISTS events(tick INTEGER, kind TEXT, a INTEGER, b INTEGER, resource TEXT, amount INTEGER,"
         " x INTEGER, y INTEGER, extra INTEGER, note TEXT);"
         "CREATE TABLE IF NOT EXISTS decisions(requested INTEGER, applied INTEGER, agent INTEGER, source TEXT, trig TEXT,"
         " valid INTEGER, why TEXT, decision TEXT, raw TEXT, error TEXT, latency_ms REAL, queue_ms REAL,"
         " prompt_tokens INTEGER, gen_tokens INTEGER, batch INTEGER);"
         "CREATE TABLE IF NOT EXISTS metrics(tick INTEGER, json TEXT);"
         "CREATE TABLE IF NOT EXISTS reflections(tick INTEGER, agent INTEGER, request_hash INTEGER, model TEXT, ok INTEGER,"
         " text TEXT, error TEXT, latency_ms REAL, prompt_tokens INTEGER, gen_tokens INTEGER);"
         "CREATE TABLE IF NOT EXISTS settings(tick INTEGER, patch TEXT);"
         "CREATE INDEX IF NOT EXISTS ix_events_tick ON events(tick);"
         "CREATE INDEX IF NOT EXISTS ix_decisions_agent ON decisions(agent, applied);");
    try {
        // Preparing here surfaces a schema written by an older build before the writer thread starts.
        Stmt ev(db_, kInsertEvent), dec(db_, kInsertDecision), met(db_, kInsertMetrics), refl(db_, kInsertReflection),
             set(db_, kInsertSetting);
        Stmt s(db_, "INSERT INTO runs(started, manifest) VALUES(datetime('now'), ?)");
        s.t(1, manifest_json);
        s.run();
    } catch (const std::exception& e) {
        sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error("event log " + path.string() + " is incompatible with this build: " + e.what());
    }
    stopping_ = false;
    dropped_rows_ = 0;
    thread_ = std::thread([this] { writer(); });
}

void EventLog::push(Row r) {
    if (!db_) return;
    bool wake;
    {
        std::lock_guard lk(mu_);
        queue_.push_back(std::move(r));
        ++enqueued_;
        wake = queue_.size() >= 512;
    }
    if (wake) cv_.notify_one();
}

void EventLog::log(const SimEvent& e) { push(e); }
void EventLog::log(DecisionLogRow row) { push(std::move(row)); }
void EventLog::log(MetricsRow row) { push(std::move(row)); }
void EventLog::log(RecordedCompletion row) { push(std::move(row)); }
void EventLog::log(SettingChange row) { push(std::move(row)); }

void EventLog::writer() {
    Stmt ev(db_, kInsertEvent);
    Stmt dec(db_, kInsertDecision);
    Stmt met(db_, kInsertMetrics);
    Stmt refl(db_, kInsertReflection);
    Stmt set(db_, kInsertSetting);
    std::vector<Row> batch;
    for (;;) {
        std::uint64_t target = 0;
        {
            std::unique_lock lk(mu_);
            cv_.wait_for(lk, std::chrono::milliseconds(500), [&] { return stopping_ || flush_requested_ || queue_.size() >= 512; });
            flush_requested_ = false;
            batch.swap(queue_);
            target = enqueued_;
            if (batch.empty() && stopping_) return;
        }
        if (!batch.empty()) try {
            auto t0 = std::chrono::steady_clock::now();
            exec("BEGIN");
            for (auto& row : batch) {
                if (auto* e = std::get_if<SimEvent>(&row)) {
                    ev.i(1, static_cast<std::int64_t>(e->tick));
                    ev.t(2, to_string(e->kind));
                    ev.i(3, e->a == kNoAgent ? std::int64_t{-1} : static_cast<std::int64_t>(e->a));
                    ev.i(4, e->b == kNoAgent ? std::int64_t{-1} : static_cast<std::int64_t>(e->b));
                    ev.t(5, e->resource == Resource::Count ? "" : std::string(resource_name(e->resource)));
                    ev.i(6, e->amount);
                    ev.i(7, e->where.x);
                    ev.i(8, e->where.y);
                    ev.i(9, e->extra);
                    ev.t(10, e->note);
                    ev.run();
                } else if (auto* d = std::get_if<DecisionLogRow>(&row)) {
                    dec.i(1, static_cast<std::int64_t>(d->requested));
                    dec.i(2, static_cast<std::int64_t>(d->applied));
                    dec.i(3, d->agent);
                    dec.t(4, to_string(d->decision.source));
                    dec.t(5, to_string(d->trigger));
                    dec.i(6, d->valid ? 1 : 0);
                    dec.t(7, d->why);
                    dec.t(8, decision_to_json(d->decision).dump());
                    dec.t(9, d->raw);
                    dec.t(10, d->error);
                    dec.d(11, d->latency_ms);
                    dec.d(12, d->queue_ms);
                    dec.i(13, d->prompt_tokens);
                    dec.i(14, d->gen_tokens);
                    dec.i(15, static_cast<std::int64_t>(d->batch));
                    dec.run();
                } else if (auto* m = std::get_if<MetricsRow>(&row)) {
                    met.i(1, static_cast<std::int64_t>(m->tick));
                    met.t(2, m->json);
                    met.run();
                } else if (auto* r = std::get_if<RecordedCompletion>(&row)) {
                    refl.i(1, static_cast<std::int64_t>(r->tick));
                    refl.i(2, r->agent);
                    refl.i(3, static_cast<std::int64_t>(r->request_hash));
                    refl.t(4, r->model);
                    refl.i(5, r->result.ok ? 1 : 0);
                    refl.t(6, r->result.text);
                    refl.t(7, r->result.error);
                    refl.d(8, r->result.latency_ms);
                    refl.i(9, r->result.prompt_tokens);
                    refl.i(10, r->result.gen_tokens);
                    refl.run();
                } else if (auto* c = std::get_if<SettingChange>(&row)) {
                    set.i(1, static_cast<std::int64_t>(c->tick));
                    set.t(2, c->patch);
                    set.run();
                }
            }
            exec("COMMIT");
            rows_.fetch_add(batch.size());
            last_batch_ms_.store(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            batch.clear();
        } catch (const std::exception& e) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            if (dropped_rows_.fetch_add(batch.size()) == 0) std::fprintf(stderr, "event log write failed: %s\n", e.what());
            batch.clear();
        }
        {
            std::lock_guard lk(mu_);
            committed_ = target;
        }
        cv_flushed_.notify_all();
    }
}

void EventLog::flush() {
    if (!db_) return;
    std::unique_lock lk(mu_);
    auto target = enqueued_;
    flush_requested_ = true;
    cv_.notify_one();
    cv_flushed_.wait(lk, [&] { return committed_ >= target || stopping_; });
}

void EventLog::close() {
    if (!db_) return;
    {
        std::lock_guard lk(mu_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    sqlite3_close(db_);
    db_ = nullptr;
}

std::uintmax_t EventLog::size_bytes() const {
    std::error_code ec;
    auto n = std::filesystem::file_size(path_, ec);
    auto wal = path_;
    wal += "-wal";
    auto w = std::filesystem::file_size(wal, ec);
    return (n == static_cast<std::uintmax_t>(-1) ? 0 : n) + (w == static_cast<std::uintmax_t>(-1) ? 0 : w);
}

std::vector<ReplayRecord> EventLog::load_replay(const std::filesystem::path& path) {
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        throw std::runtime_error("cannot open " + path.string());
    }
    std::vector<ReplayRecord> out;
    {
        Stmt s(db, "SELECT agent, requested, applied, decision, batch FROM decisions ORDER BY rowid");
        while (sqlite3_step(s.get()) == SQLITE_ROW) {
            ReplayRecord r;
            r.agent = static_cast<AgentId>(sqlite3_column_int64(s.get(), 0));
            r.requested = static_cast<Tick>(sqlite3_column_int64(s.get(), 1));
            r.applied = static_cast<Tick>(sqlite3_column_int64(s.get(), 2));
            r.decision = decision_from_json(nlohmann::json::parse(col_text(s.get(), 3)));
            r.batch = static_cast<std::uint32_t>(sqlite3_column_int64(s.get(), 4));
            out.push_back(std::move(r));
        }
    }
    sqlite3_close(db);
    return out;
}

namespace {

using ReadOnlyDb = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;

ReadOnlyDb open_readonly(const std::filesystem::path& path) {
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        throw std::runtime_error("cannot open " + path.string());
    }
    return ReadOnlyDb(db, &sqlite3_close);
}

bool has_table(sqlite3* db, const char* table) {
    Stmt s(db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?");
    s.t(1, table);
    return sqlite3_step(s.get()) == SQLITE_ROW;
}

}  // namespace

void EventLog::copy_history(const std::filesystem::path& from, Tick before) {
    if (!db_) return;
    flush();
    const auto src = open_readonly(from);
    std::lock_guard lk(mu_);
    exec("BEGIN");
    try {
        constexpr std::pair<const char*, const char*> kTables[] = {
            {"events", "tick"}, {"decisions", "applied"}, {"metrics", "tick"}, {"reflections", "tick"}, {"settings", "tick"}};
        for (const auto& [table, tick] : kTables) {
            if (!has_table(src.get(), table)) continue;
            Stmt read(src.get(), std::format("SELECT * FROM {} WHERE {} < ? ORDER BY rowid", table, tick).c_str());
            read.i(1, static_cast<std::int64_t>(before));
            const int columns = sqlite3_column_count(read.get());
            std::string marks = "?";
            for (int c = 1; c < columns; ++c) marks += ",?";
            Stmt write(db_, std::format("INSERT INTO {} VALUES({})", table, marks).c_str());
            while (sqlite3_step(read.get()) == SQLITE_ROW) {
                for (int c = 0; c < columns; ++c) sqlite3_bind_value(write.get(), c + 1, sqlite3_column_value(read.get(), c));
                if (sqlite3_step(write.get()) != SQLITE_DONE) throw std::runtime_error(std::string("copy into ") + table + ": " + sqlite3_errmsg(db_));
                sqlite3_reset(write.get());
            }
        }
        exec("COMMIT");
    } catch (...) {
        exec("ROLLBACK");
        throw;
    }
}

namespace {

template <class E>
std::optional<E> enum_named(std::string_view name, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i)
        if (name == to_string(static_cast<E>(i))) return static_cast<E>(i);
    return std::nullopt;
}

}  // namespace

std::vector<SimEvent> EventLog::load_events(const std::filesystem::path& path, Tick before) {
    const auto db = open_readonly(path);
    std::vector<SimEvent> out;
    {
        Stmt s(db.get(), "SELECT tick, kind, a, b, resource, amount, x, y, extra, note FROM events"
                   " WHERE tick < ? AND kind NOT IN (?, ?) ORDER BY rowid");
        s.i(1, static_cast<std::int64_t>(before));
        s.t(2, to_string(EventKind::ActionStarted));
        s.t(3, to_string(EventKind::ActionCompleted));
        while (sqlite3_step(s.get()) == SQLITE_ROW) {
            const auto kind = enum_named<EventKind>(col_text(s.get(), 1), static_cast<std::size_t>(EventKind::Count));
            if (!kind) continue;
            SimEvent e;
            e.tick = static_cast<Tick>(sqlite3_column_int64(s.get(), 0));
            e.kind = *kind;
            const auto a = sqlite3_column_int64(s.get(), 2), b = sqlite3_column_int64(s.get(), 3);
            e.a = a < 0 ? kNoAgent : static_cast<AgentId>(a);
            e.b = b < 0 ? kNoAgent : static_cast<AgentId>(b);
            e.resource = parse_resource(col_text(s.get(), 4)).value_or(Resource::Count);
            e.amount = static_cast<std::int32_t>(sqlite3_column_int64(s.get(), 5));
            e.where = Vec2i{static_cast<std::int16_t>(sqlite3_column_int64(s.get(), 6)), static_cast<std::int16_t>(sqlite3_column_int64(s.get(), 7))};
            e.extra = static_cast<std::uint32_t>(sqlite3_column_int64(s.get(), 8));
            e.note = col_text(s.get(), 9);
            out.push_back(std::move(e));
        }
    }
    return out;
}

std::vector<std::string> EventLog::load_metrics(const std::filesystem::path& path, Tick before, const std::string& prefix) {
    const auto db = open_readonly(path);
    std::vector<std::string> out;
    {
        Stmt s(db.get(), "SELECT json FROM metrics WHERE tick < ?1 AND substr(json, 1, length(?2)) = ?2 ORDER BY rowid");
        s.i(1, static_cast<std::int64_t>(before));
        s.t(2, prefix);
        while (sqlite3_step(s.get()) == SQLITE_ROW) out.push_back(col_text(s.get(), 0));
    }
    return out;
}

DecisionHistory EventLog::count_decisions(const std::filesystem::path& path, Tick before, const std::string& skip_why) {
    const auto db = open_readonly(path);
    constexpr std::size_t kSources = 5;
    std::vector<std::array<std::uint32_t, kSources>> total, invalid;
    std::vector<std::uint8_t> last;
    DecisionHistory out;
    {
        Stmt s(db.get(), "SELECT agent, source, valid, valid = 0 AND why = ?, latency_ms, queue_ms, prompt_tokens, gen_tokens"
                         " FROM decisions WHERE applied < ? ORDER BY rowid");
        s.t(1, skip_why);
        s.i(2, static_cast<std::int64_t>(before));
        while (sqlite3_step(s.get()) == SQLITE_ROW) {
            const auto agent = sqlite3_column_int64(s.get(), 0);
            if (agent < 0) continue;
            const auto a = static_cast<std::size_t>(agent);
            const double latency = sqlite3_column_double(s.get(), 4);
            const auto prompt = sqlite3_column_int64(s.get(), 6), gen = sqlite3_column_int64(s.get(), 7);
            if (came_from_model(latency, static_cast<int>(prompt), static_cast<int>(gen))) {
                if (a >= out.llm.size()) out.llm.resize(a + 1);
                out.llm[a].add(latency, sqlite3_column_double(s.get(), 5), static_cast<std::uint64_t>(std::max<std::int64_t>(prompt, 0)),
                               static_cast<std::uint64_t>(std::max<std::int64_t>(gen, 0)));
            }
            if (sqlite3_column_int64(s.get(), 3) != 0) continue;
            const auto source = enum_named<DecisionSource>(col_text(s.get(), 1), kSources);
            if (!source) continue;
            const auto k = static_cast<std::size_t>(*source);
            if (a >= total.size()) {
                total.resize(a + 1, {});
                invalid.resize(a + 1, {});
                last.resize(a + 1, kSources);
            }
            ++total[a][k];
            if (sqlite3_column_int64(s.get(), 2) == 0) ++invalid[a][k];
            last[a] = static_cast<std::uint8_t>(k);
        }
    }
    for (std::size_t a = 0; a < total.size(); ++a)
        for (std::size_t k = 0; k < kSources; ++k)
            if (total[a][k] > 0)
                out.counts.push_back(DecisionCount{static_cast<AgentId>(a), static_cast<DecisionSource>(k), total[a][k], invalid[a][k], last[a] == k});
    return out;
}

std::vector<RecordedCompletion> EventLog::load_reflections(const std::filesystem::path& path) {
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        throw std::runtime_error("cannot open " + path.string());
    }
    std::vector<RecordedCompletion> out;
    {
        Stmt s(db, "SELECT tick, agent, request_hash, model, ok, text, error, latency_ms, prompt_tokens, gen_tokens"
                   " FROM reflections ORDER BY rowid");
        while (sqlite3_step(s.get()) == SQLITE_ROW) {
            RecordedCompletion r;
            r.tick = static_cast<Tick>(sqlite3_column_int64(s.get(), 0));
            r.agent = static_cast<AgentId>(sqlite3_column_int64(s.get(), 1));
            r.request_hash = static_cast<std::uint64_t>(sqlite3_column_int64(s.get(), 2));
            r.model = col_text(s.get(), 3);
            r.result.ok = sqlite3_column_int64(s.get(), 4) != 0;
            r.result.text = col_text(s.get(), 5);
            r.result.error = col_text(s.get(), 6);
            r.result.latency_ms = sqlite3_column_double(s.get(), 7);
            r.result.prompt_tokens = static_cast<int>(sqlite3_column_int64(s.get(), 8));
            r.result.gen_tokens = static_cast<int>(sqlite3_column_int64(s.get(), 9));
            out.push_back(std::move(r));
        }
    }
    sqlite3_close(db);
    return out;
}

std::vector<SettingChange> EventLog::load_setting_changes(const std::filesystem::path& path) {
    const auto db = open_readonly(path);
    std::vector<SettingChange> out;
    if (!has_table(db.get(), "settings")) return out;
    Stmt s(db.get(), "SELECT tick, patch FROM settings ORDER BY rowid");
    while (sqlite3_step(s.get()) == SQLITE_ROW)
        out.push_back(SettingChange{static_cast<Tick>(sqlite3_column_int64(s.get(), 0)), col_text(s.get(), 1)});
    return out;
}

std::vector<std::filesystem::path> EventLog::export_all(const std::filesystem::path& path, const std::filesystem::path& dir) {
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        throw std::runtime_error("cannot open " + path.string());
    }
    std::filesystem::create_directories(dir);
    std::vector<std::filesystem::path> files;
    auto dump = [&](const char* sql, const std::filesystem::path& file, bool csv) {
        Stmt s(db, sql);
        std::ofstream f(file, std::ios::trunc);
        int cols = sqlite3_column_count(s.get());
        if (csv) {
            for (int c = 0; c < cols; ++c) f << (c ? "," : "") << sqlite3_column_name(s.get(), c);
            f << "\n";
        }
        while (sqlite3_step(s.get()) == SQLITE_ROW) {
            if (csv) {
                for (int c = 0; c < cols; ++c) f << (c ? "," : "") << csv_escape(col_text(s.get(), c));
                f << "\n";
            } else {
                nlohmann::json j;
                for (int c = 0; c < cols; ++c) {
                    std::string name = sqlite3_column_name(s.get(), c);
                    switch (sqlite3_column_type(s.get(), c)) {
                        case SQLITE_INTEGER: j[name] = sqlite3_column_int64(s.get(), c); break;
                        case SQLITE_FLOAT: j[name] = sqlite3_column_double(s.get(), c); break;
                        case SQLITE_NULL: j[name] = nullptr; break;
                        default: {
                            std::string v = col_text(s.get(), c);
                            if (name == "decision" || name == "json") j[name] = nlohmann::json::parse(v, nullptr, false);
                            else j[name] = v;
                        }
                    }
                }
                f << j.dump() << "\n";
            }
        }
        files.push_back(file);
    };
    dump("SELECT * FROM events ORDER BY rowid", dir / "events.jsonl", false);
    dump("SELECT * FROM decisions ORDER BY rowid", dir / "decisions.jsonl", false);
    dump("SELECT requested, applied, agent, source, trig, valid, why, decision, error, latency_ms, queue_ms, prompt_tokens, gen_tokens"
         " FROM decisions ORDER BY rowid", dir / "decisions.csv", true);
    dump("SELECT tick, json FROM metrics ORDER BY rowid", dir / "metrics.jsonl", false);
    sqlite3_close(db);
    return files;
}

}  // namespace ase
