#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/http.hpp"

#include <optional>
#include <vector>

namespace lunebar::testing {

/// A `core::HttpClient` that answers what a test sets and records what was sent.
class FakeHttpClient final : public core::HttpClient {
public:
    /// What the next requests get.
    void answer(core::HttpResponse response) {
        response_ = std::move(response);
        failure_.reset();
    }

    /// Makes the next requests fail.
    void fail(core::Error error) { failure_ = std::move(error); }

    [[nodiscard]] const std::vector<core::HttpRequest>& sent() const noexcept { return sent_; }

    [[nodiscard]] core::Task<core::HttpResponse> send(core::HttpRequest request,
                                                      std::stop_token /*stop*/) override {
        sent_.push_back(std::move(request));
        if (failure_) {
            throw *failure_;
        }
        co_return response_;
    }

private:
    core::HttpResponse response_{.status = 200, .reason = "OK", .headers = {}, .body = {}};
    std::optional<core::Error> failure_;
    std::vector<core::HttpRequest> sent_;
};

} // namespace lunebar::testing
