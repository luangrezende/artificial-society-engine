#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "cognition/cognition.hpp"
#include "inference/recorded_backend.hpp"
#include "simulation/state.hpp"

struct sqlite3;

namespace ase {

struct DecisionLogRow {
    Tick requested = 0;
    Tick applied = 0;
    // Which apply point inside the tick consumed it; replay needs it to keep the same order of effects.
    std::uint32_t batch = 0;
    AgentId agent = kNoAgent;
    Trigger trigger = Trigger::Idle;
    bool valid = true;
    std::string why;
    Decision decision;
    std::string raw;
    std::string error;
    double latency_ms = 0;
    double queue_ms = 0;
    int prompt_tokens = 0;
    int gen_tokens = 0;
};

struct DecisionCount {
    AgentId agent = kNoAgent;
    DecisionSource source = DecisionSource::Utility;
    std::uint32_t total = 0, invalid = 0;
    bool last = false;  // the source of the agent's latest counted decision
};

// Model answers the world received for one agent; latency and queue are sums over the calls.
struct LlmUse {
    std::uint32_t calls = 0;
    std::uint64_t prompt_tokens = 0, gen_tokens = 0;
    double latency_ms = 0, queue_ms = 0, max_latency_ms = 0;
    void add(double latency, double queue, std::uint64_t prompt, std::uint64_t gen) {
        ++calls;
        prompt_tokens += prompt;
        gen_tokens += gen;
        latency_ms += latency;
        queue_ms += queue;
        if (latency > max_latency_ms) max_latency_ms = latency;
    }
    void merge(const LlmUse& o) {
        calls += o.calls;
        prompt_tokens += o.prompt_tokens;
        gen_tokens += o.gen_tokens;
        latency_ms += o.latency_ms;
        queue_ms += o.queue_ms;
        if (o.max_latency_ms > max_latency_ms) max_latency_ms = o.max_latency_ms;
    }
};

inline bool came_from_model(double latency_ms, int prompt_tokens, int gen_tokens) {
    return latency_ms > 0 || prompt_tokens > 0 || gen_tokens > 0;
}

struct DecisionHistory {
    std::vector<DecisionCount> counts;
    std::vector<LlmUse> llm;  // by agent
};

struct MetricsRow {
    Tick tick = 0;
    std::string json;
};

// A live change to the running configuration, applied before the tick it is stamped with; `patch` is an RFC 6902
// JSON patch over config_to_json.
struct SettingChange {
    Tick tick = 0;
    std::string patch;
};

// Append-only history in SQLite (WAL). Writes are queued and committed in batches on a
// background thread so the simulation thread never waits on disk.
class EventLog {
public:
    EventLog() = default;
    ~EventLog();
    EventLog(const EventLog&) = delete;
    EventLog& operator=(const EventLog&) = delete;

    void open(const std::filesystem::path& path, const std::string& manifest_json);
    bool is_open() const { return db_ != nullptr; }
    void log(const SimEvent& e);
    void log(DecisionLogRow row);
    void log(MetricsRow row);
    void log(RecordedCompletion row);
    void log(SettingChange row);
    void flush();  // blocks until everything queued so far is committed
    void close();
    // Copies every row stamped before `before` from another history, which is only read. A snapshot at tick T holds
    // ticks before T, so a world resumed from it starts its own history with the past it remembers.
    void copy_history(const std::filesystem::path& from, Tick before);

    std::uint64_t rows_written() const { return rows_.load(); }
    std::uint64_t rows_dropped() const { return dropped_rows_.load(); }
    double last_batch_ms() const { return last_batch_ms_.load(); }
    std::uintmax_t size_bytes() const;
    const std::filesystem::path& path() const { return path_; }

    static std::vector<ReplayRecord> load_replay(const std::filesystem::path& db);
    // History stamped before `before`; events leave out the started and completed actions that repeat every few ticks.
    static std::vector<SimEvent> load_events(const std::filesystem::path& db, Tick before);
    // Metrics rows stamped before `before` whose JSON starts with `prefix`, oldest first.
    static std::vector<std::string> load_metrics(const std::filesystem::path& db, Tick before, const std::string& prefix);
    // Decisions per agent and source, leaving out rows whose reason is `skip_why`.
    static DecisionHistory count_decisions(const std::filesystem::path& db, Tick before, const std::string& skip_why);
    // Language reflections in the order they were asked, for RecordedBackend.
    static std::vector<RecordedCompletion> load_reflections(const std::filesystem::path& db);
    // Live configuration changes, oldest first; empty for a history written before they were recorded.
    static std::vector<SettingChange> load_setting_changes(const std::filesystem::path& db);
    // Writes events.jsonl, decisions.jsonl, decisions.csv and metrics.csv next to the db.
    static std::vector<std::filesystem::path> export_all(const std::filesystem::path& db, const std::filesystem::path& out_dir);

private:
    using Row = std::variant<SimEvent, DecisionLogRow, MetricsRow, RecordedCompletion, SettingChange>;
    void writer();
    void exec(const char* sql);
    void push(Row r);

    sqlite3* db_ = nullptr;
    std::filesystem::path path_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::condition_variable cv_flushed_;
    std::vector<Row> queue_;
    std::uint64_t enqueued_ = 0, committed_ = 0;
    bool stopping_ = false;
    bool flush_requested_ = false;
    std::thread thread_;
    std::atomic<std::uint64_t> rows_{0};
    std::atomic<std::uint64_t> dropped_rows_{0};
    std::atomic<double> last_batch_ms_{0};
};

}  // namespace ase
