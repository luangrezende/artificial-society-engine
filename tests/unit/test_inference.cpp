#include <gtest/gtest.h>

#include <condition_variable>
#include <mutex>
#include <thread>

#include "cognition/cognition.hpp"
#include "inference/scheduler.hpp"
#include "simulation/simulation.hpp"
#include "test_support.hpp"

using namespace ase;

namespace {

// Records the order in which requests reach the model; blocks until released.
class GateBackend final : public IInferenceBackend {
public:
    CompletionResult complete(const CompletionRequest& req) override {
        std::unique_lock lk(mu_);
        order.push_back(req.id);
        cv_.wait(lk, [&] { return open_; });
        CompletionResult r;
        r.id = req.id;
        r.ok = true;
        r.text = R"({"action":"rest","reason":"ok"})";
        return r;
    }
    void open() {
        {
            std::lock_guard lk(mu_);
            open_ = true;
        }
        cv_.notify_all();
    }
    bool health_check(std::string&) override { return true; }
    std::string describe() const override { return "gate"; }
    std::vector<std::uint64_t> order;

private:
    std::mutex mu_;
    std::condition_variable cv_;
    bool open_ = false;
};

InferenceJob job(std::uint64_t id, float priority) {
    InferenceJob j;
    j.id = id;
    j.priority = priority;
    j.request.id = id;
    return j;
}

void wait_for(InferenceScheduler& s, std::size_t n, std::vector<InferenceOutcome>& out) {
    for (int i = 0; i < 400 && out.size() < n; ++i) {
        s.wait_any(std::chrono::milliseconds(50));
        s.drain(out);
    }
}

}  // namespace

TEST(Scheduler, FullQueueIsReportedNotDropped) {
    InferenceMetrics m;
    auto gate = std::make_shared<GateBackend>();
    InferenceScheduler s(gate, 1, 2, m);
    EXPECT_TRUE(s.submit(job(1, 0)));
    for (int i = 0; i < 100 && s.in_flight() == 0; ++i) std::this_thread::yield(), std::this_thread::sleep_for(std::chrono::milliseconds(2));
    EXPECT_TRUE(s.submit(job(2, 0)));
    EXPECT_TRUE(s.submit(job(3, 0)));
    EXPECT_FALSE(s.submit(job(4, 0)));
    EXPECT_EQ(m.rejected_full.load(), 1u);
    gate->open();
    std::vector<InferenceOutcome> out;
    wait_for(s, 3, out);
    EXPECT_EQ(out.size(), 3u);
}

TEST(Scheduler, HigherPriorityIsServedFirst) {
    InferenceMetrics m;
    auto gate = std::make_shared<GateBackend>();
    InferenceScheduler s(gate, 1, 16, m, 0.0);
    s.submit(job(1, 0));
    for (int i = 0; i < 100 && s.in_flight() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    s.submit(job(2, 0.1f));
    s.submit(job(3, 2.0f));
    s.submit(job(4, 1.0f));
    gate->open();
    std::vector<InferenceOutcome> out;
    wait_for(s, 4, out);
    ASSERT_EQ(gate->order.size(), 4u);
    EXPECT_EQ(gate->order[1], 3u);
    EXPECT_EQ(gate->order[2], 4u);
    EXPECT_EQ(gate->order[3], 2u);
}

TEST(Scheduler, AgingEventuallyServesLowPriority) {
    InferenceMetrics m;
    auto gate = std::make_shared<GateBackend>();
    InferenceScheduler s(gate, 1, 16, m, 1000.0);
    s.submit(job(1, 0));
    for (int i = 0; i < 100 && s.in_flight() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    s.submit(job(2, 0.0f));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    s.submit(job(3, 5.0f));
    gate->open();
    std::vector<InferenceOutcome> out;
    wait_for(s, 3, out);
    ASSERT_EQ(gate->order.size(), 3u);
    EXPECT_EQ(gate->order[1], 2u) << "30 ms of waiting at 1000/s outweighs a priority gap of 5";
}

TEST(Scheduler, StopIsCleanWithWorkPending) {
    InferenceMetrics m;
    auto mock = std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 5}));
    auto s = std::make_unique<InferenceScheduler>(mock, 4, 64, m);
    for (int i = 0; i < 64; ++i) s->submit(job(static_cast<std::uint64_t>(i), 0));
    s->stop();
    s.reset();
    SUCCEED();
}

namespace {

class CognitionTest : public ::testing::Test {
protected:
    void SetUp() override {
        SimulationOptions o;
        o.write_log = false;
        o.autosave = false;
        sim = std::make_unique<Simulation>(test::small_config(6), std::move(o));
        sim->initialize();
    }
    DecisionRequest request(AgentId a, Trigger t = Trigger::Idle) {
        DecisionRequest r;
        r.agent = a;
        r.tick = 1;
        r.trigger = t;
        r.obs = observe(sim->state(), a, t, {});
        return r;
    }
    std::vector<DecisionResult> drain(ICognitiveEngine& c, std::size_t n) {
        std::vector<DecisionResult> out;
        for (int i = 0; i < 400 && out.size() < n; ++i) {
            c.wait(std::chrono::milliseconds(20));
            c.collect(1, out);
        }
        return out;
    }
    std::unique_ptr<Simulation> sim;
    InferenceMetrics im;
    CognitionMetrics cm;
};

}  // namespace

TEST_F(CognitionTest, PureLlmDecisionsComeFromTheModel) {
    CognitionConfig cfg;
    cfg.mode = CognitionMode::PureLlm;
    StandardCognition c(cfg, std::shared_ptr<IInferenceBackend>(make_mock_backend({})), 1, im, cm);
    for (AgentId a = 0; a < 6; ++a) c.submit(request(a));
    auto out = drain(c, 6);
    ASSERT_EQ(out.size(), 6u);
    for (const auto& r : out) EXPECT_EQ(r.decision.source, DecisionSource::Llm);
    EXPECT_EQ(cm.llm_decisions, 6u);
}

TEST_F(CognitionTest, InvalidModelOutputIsRetriedThenFallsBackVisibly) {
    CognitionConfig cfg;
    cfg.mode = CognitionMode::PureLlm;
    cfg.inference.max_retries = 1;
    StandardCognition c(cfg, std::shared_ptr<IInferenceBackend>(make_mock_backend({.invalid_rate = 1.0})), 1, im, cm);
    c.submit(request(0));
    auto out = drain(c, 1);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].decision.source, DecisionSource::Fallback);
    EXPECT_EQ(out[0].attempts, 2);
    EXPECT_FALSE(out[0].error.empty());
    EXPECT_EQ(im.retries.load(), 1u);
    EXPECT_EQ(cm.fallback_decisions, 1u);
}

TEST_F(CognitionTest, TransportFailureFallsBackVisibly) {
    CognitionConfig cfg;
    cfg.mode = CognitionMode::PureLlm;
    cfg.inference.max_retries = 0;
    StandardCognition c(cfg, std::shared_ptr<IInferenceBackend>(make_mock_backend({.failure_rate = 1.0})), 1, im, cm);
    c.submit(request(0));
    auto out = drain(c, 1);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].decision.source, DecisionSource::Fallback);
    EXPECT_NE(out[0].error.find("mock transport"), std::string::npos);
}

TEST_F(CognitionTest, BaselineNeverCallsTheModel) {
    CognitionConfig cfg;
    cfg.mode = CognitionMode::Baseline;
    StandardCognition c(cfg, nullptr, 1, im, cm);
    c.submit(request(0, Trigger::Proposal));
    auto out = drain(c, 1);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].decision.source, DecisionSource::Utility);
    EXPECT_EQ(im.requests.load(), 0u);
}

TEST_F(CognitionTest, FullQueueUnderSlowTimeKeepsRequestsInsteadOfDropping) {
    CognitionConfig cfg;
    cfg.mode = CognitionMode::PureLlm;
    cfg.max_queue = 1;
    cfg.inference.slots = 1;
    cfg.saturation = SaturationPolicy::SlowTime;
    StandardCognition c(cfg, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 20})), 1, im, cm);
    for (AgentId a = 0; a < 6; ++a) c.submit(request(a));
    EXPECT_TRUE(c.saturated());
    auto out = drain(c, 6);
    EXPECT_EQ(out.size(), 6u);
    EXPECT_EQ(cm.fallback_decisions, 0u);
}

TEST_F(CognitionTest, FullQueueUnderFallbackPolicyIsCounted) {
    CognitionConfig cfg;
    cfg.mode = CognitionMode::PureLlm;
    cfg.max_queue = 1;
    cfg.inference.slots = 1;
    cfg.saturation = SaturationPolicy::Fallback;
    StandardCognition c(cfg, std::shared_ptr<IInferenceBackend>(make_mock_backend({.latency_ms = 50})), 1, im, cm);
    for (AgentId a = 0; a < 6; ++a) c.submit(request(a));
    auto out = drain(c, 6);
    EXPECT_EQ(out.size(), 6u);
    EXPECT_GE(cm.fallback_decisions, 1u);
    EXPECT_EQ(cm.fallback_decisions + cm.llm_decisions, 6u);
}
