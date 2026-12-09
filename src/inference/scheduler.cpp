#include "inference/scheduler.hpp"

#include <algorithm>

namespace ase {

InferenceScheduler::InferenceScheduler(std::shared_ptr<IInferenceBackend> backend, int slots, std::size_t max_queue,
                                       InferenceMetrics& metrics, double aging_per_second)
    : backend_(std::move(backend)), max_queue_(max_queue), aging_(aging_per_second), metrics_(metrics) {
    for (int i = 0; i < std::max(1, slots); ++i) workers_.emplace_back([this] { worker(); });
}

InferenceScheduler::~InferenceScheduler() { stop(); }

void InferenceScheduler::stop() {
    {
        std::lock_guard lk(mu_);
        if (stopping_) return;
        stopping_ = true;
        queue_.clear();
    }
    cv_work_.notify_all();
    for (auto& t : workers_)
        if (t.joinable()) t.join();
    cv_done_.notify_all();
}

bool InferenceScheduler::submit(InferenceJob job) {
    {
        std::lock_guard lk(mu_);
        if (stopping_ || queue_.size() >= max_queue_) {
            metrics_.rejected_full.fetch_add(1);
            return false;
        }
        job.enqueued = std::chrono::steady_clock::now();
        queue_.push_back(std::move(job));
    }
    metrics_.requests.fetch_add(1);
    cv_work_.notify_one();
    return true;
}

std::size_t InferenceScheduler::pick_locked(std::chrono::steady_clock::time_point now) const {
    std::size_t best = 0;
    double best_score = -1e300;
    for (std::size_t i = 0; i < queue_.size(); ++i) {
        double waited = std::chrono::duration<double>(now - queue_[i].enqueued).count();
        double score = queue_[i].priority + aging_ * waited;
        if (score > best_score) { best_score = score; best = i; }
    }
    return best;
}

void InferenceScheduler::worker() {
    for (;;) {
        InferenceJob job;
        {
            std::unique_lock lk(mu_);
            cv_work_.wait(lk, [&] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            auto i = pick_locked(std::chrono::steady_clock::now());
            job = std::move(queue_[i]);
            queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(i));
            auto now_in = in_flight_.fetch_add(1) + 1;
            auto prev = metrics_.max_concurrent.load();
            while (now_in > prev && !metrics_.max_concurrent.compare_exchange_weak(prev, now_in)) {}
        }
        double queue_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - job.enqueued).count();
        metrics_.queue_wait.add(queue_ms);
        CompletionResult r = backend_->complete(job.request);
        if (r.ok) {
            metrics_.completed.fetch_add(1);
            metrics_.latency.add(r.latency_ms);
            metrics_.prompt_tokens.fetch_add(static_cast<std::uint64_t>(r.prompt_tokens));
            metrics_.gen_tokens.fetch_add(static_cast<std::uint64_t>(r.gen_tokens));
            metrics_.prompt_us.fetch_add(static_cast<std::uint64_t>(r.prompt_ms * 1000));
            metrics_.gen_us.fetch_add(static_cast<std::uint64_t>(r.gen_ms * 1000));
        } else {
            metrics_.failures.fetch_add(1);
        }
        {
            std::lock_guard lk(mu_);
            done_.push_back(InferenceOutcome{job.id, std::move(r), queue_ms});
            in_flight_.fetch_sub(1);
        }
        cv_done_.notify_all();
    }
}

void InferenceScheduler::drain(std::vector<InferenceOutcome>& out) {
    std::lock_guard lk(mu_);
    for (auto& d : done_) out.push_back(std::move(d));
    done_.clear();
}

bool InferenceScheduler::wait_any(std::chrono::milliseconds timeout) {
    std::unique_lock lk(mu_);
    return cv_done_.wait_for(lk, timeout, [&] { return !done_.empty() || stopping_; });
}

std::size_t InferenceScheduler::queued() const {
    std::lock_guard lk(mu_);
    return queue_.size();
}

}  // namespace ase
