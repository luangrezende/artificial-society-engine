#include "inference/recorded_backend.hpp"

#include <iterator>
#include <string>
#include <string_view>

namespace ase {

std::uint64_t request_hash(const CompletionRequest& req) {
    std::uint64_t h = 1469598103934665603ull;
    auto add = [&](std::string_view s) {
        for (unsigned char c : s) {
            h ^= c;
            h *= 1099511628211ull;
        }
        h ^= 0xFFu;
        h *= 1099511628211ull;
    };
    add(req.system);
    add(req.prompt);
    add(req.schema.dump());
    add(std::to_string(req.max_tokens));
    return h;
}

RecordedBackend::RecordedBackend(std::vector<RecordedCompletion> log)
    : log_(std::make_move_iterator(log.begin()), std::make_move_iterator(log.end())),
      model_(log_.empty() ? std::string("recorded") : log_.front().model) {}

CompletionResult RecordedBackend::complete(const CompletionRequest& req) {
    if (log_.empty()) {
        ++unanswered_;
        CompletionResult r;
        r.id = req.id;
        r.error = "no recorded answer";
        return r;
    }
    auto rec = std::move(log_.front());
    log_.pop_front();
    if (rec.request_hash != request_hash(req)) ++divergences_;
    rec.result.id = req.id;
    return rec.result;
}

}  // namespace ase
