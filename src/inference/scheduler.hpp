#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "inference/backend.hpp"
#include "telemetry/metrics.hpp"

namespace ase {

struct InferenceJob {
    std::uint64_t id = 0;
    float priority = 0.0f;  // urgency + event weight, 0..~3
    CompletionRequest request;
    std::chrono::steady_clock::time_point enqueued;
};

struct InferenceOutcome {
    std::uint64_t id = 0;
    CompletionResult result;
    double queue_ms = 0;
};

// Bounded priority queue with aging (fairness) feeding a fixed pool of backend slots.
// submit() never blocks: a full queue is reported so the caller applies its saturation policy.
class InferenceScheduler {
public:
    InferenceScheduler(std::shared_ptr<IInferenceBackend> backend, int slots, std::size_t max_queue,
                       InferenceMetrics& metrics, double aging_per_second = 0.5);
    ~InferenceScheduler();
    InferenceScheduler(const InferenceScheduler&) = delete;
    InferenceScheduler& operator=(const InferenceScheduler&) = delete;

    bool submit(InferenceJob job);
    void drain(std::vector<InferenceOutcome>& out);
    // Blocks until at least one result is ready or the timeout passes.
    bool wait_any(std::chrono::milliseconds timeout);
    std::size_t queued() const;
    std::size_t in_flight() const { return in_flight_.load(); }
    std::size_t capacity() const { return max_queue_; }
    int slots() const { return static_cast<int>(workers_.size()); }
    void stop();

private:
    void worker();
    std::size_t pick_locked(std::chrono::steady_clock::time_point now) const;

    std::shared_ptr<IInferenceBackend> backend_;
    std::size_t max_queue_;
    double aging_;
    InferenceMetrics& metrics_;

    mutable std::mutex mu_;
    std::condition_variable cv_work_;
    std::condition_variable cv_done_;
    std::deque<InferenceJob> queue_;
    std::vector<InferenceOutcome> done_;
    std::atomic<std::size_t> in_flight_{0};
    bool stopping_ = false;
    std::vector<std::thread> workers_;
};

}  // namespace ase
