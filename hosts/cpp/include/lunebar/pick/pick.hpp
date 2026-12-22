#pragma once

#include <expected>
#include <string>
#include <string_view>

namespace lunebar::pick {

/// Why a reduction failed, in the words JS shows after `pick: `.
struct Failure {
    std::string message;
};

/// `json` reduced by the jq `program` and serialized as JSON; the program must produce exactly one
/// value. For a thread-pool job: the compiled program is kept per thread (a jq state is not
/// shared), keyed by its text, so a program run again does not compile again.
[[nodiscard]] std::expected<std::string, Failure> apply(std::string_view program,
                                                        std::string_view json);

} // namespace lunebar::pick
