#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace ase {

// Keeps the most recent samples for percentile queries; totals cover the whole run.
class LatencyStats {
public:
    explicit LatencyStats(std::size_t window = 4096) : window_(window) { samples_.reserve(window); }
    void add(double ms);
    struct Summary {
        std::uint64_t count = 0;
        double mean = 0, p50 = 0, p95 = 0, p99 = 0, max = 0;
    };
    Summary summary() const;
    void reset();

private:
    mutable std::mutex mu_;
    std::size_t window_;
    std::vector<double> samples_;
    std::size_t next_ = 0;
    std::uint64_t count_ = 0;
    double sum_ = 0, max_ = 0;
};

struct InferenceMetrics {
    std::atomic<std::uint64_t> requests{0}, completed{0}, failures{0}, parse_failures{0}, retries{0};
    std::atomic<std::uint64_t> fallbacks{0}, rejected_full{0};
    std::atomic<std::uint64_t> prompt_tokens{0}, gen_tokens{0};
    std::atomic<std::uint64_t> prompt_us{0}, gen_us{0};
    std::atomic<std::uint64_t> max_concurrent{0};
    LatencyStats latency, queue_wait;
};

struct CognitionMetrics {
    std::uint64_t utility_decisions = 0, llm_decisions = 0, fallback_decisions = 0, replay_decisions = 0, neural_decisions = 0;
    std::uint64_t applied = 0, invalid = 0;
};

enum class Subsystem : std::uint8_t { Needs, Perception, Cognition, Actions, Economy, Memory, Persistence, Count };
inline constexpr std::size_t kSubsystemCount = static_cast<std::size_t>(Subsystem::Count);
const char* to_string(Subsystem s);

struct TickProfile {
    std::array<double, kSubsystemCount> total_ms{};
    std::array<double, kSubsystemCount> last_ms{};
    std::uint64_t ticks = 0;
    double tick_total_ms = 0;
    double wait_ms = 0;  // time blocked on cognition (barrier / backpressure)
    std::uint64_t stalled_ticks = 0;
};

class ScopedTimer {
public:
    ScopedTimer(TickProfile& p, Subsystem s) : p_(p), s_(s), t0_(std::chrono::steady_clock::now()) {}
    ~ScopedTimer() {
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0_).count();
        p_.total_ms[static_cast<std::size_t>(s_)] += ms;
        p_.last_ms[static_cast<std::size_t>(s_)] = ms;
    }
    ScopedTimer(const ScopedTimer&) = delete;
    ScopedTimer& operator=(const ScopedTimer&) = delete;

private:
    TickProfile& p_;
    Subsystem s_;
    std::chrono::steady_clock::time_point t0_;
};

struct ProcessStats {
    double rss_mb = 0;
    double cpu_seconds = 0;
};
ProcessStats process_stats();

struct GpuStats {
    bool available = false;
    double used_mb = 0, total_mb = 0;
    unsigned utilization = 0;
    std::string name;
};
// NVML loaded at runtime; absent driver means available == false, never a crash.
GpuStats gpu_stats();

struct SystemInfo {
    std::string cpu;
    unsigned logical_cores = 0;
    double ram_gb = 0;
    std::string os;
};
SystemInfo system_info();

}  // namespace ase
