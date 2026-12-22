#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

namespace lunebar::bridge {

/// The `core` host functions: what the runtime runs in, logging, handles and files.
class CoreHandlers final : public contract::bindings::core::Handlers {
public:
    explicit CoreHandlers(Bridge& bridge) noexcept : bridge_(bridge) {}

    contract::Value info() override;
    contract::Value exit(std::int64_t code) override;
    contract::Value free(std::uint32_t handle) override;
    contract::Value handle_counts() override;
    contract::Value track_module(std::string path) override;
    contract::Value log(std::string level, std::string source, std::optional<std::string> widget,
                        std::optional<std::string> file, std::int64_t line,
                        std::string message) override;
    contract::Value print(std::string text, std::optional<bool> stderr) override;
    contract::Value file_exists(std::string path) override;
    contract::Value monotonic_us() override;
    contract::Value real_us() override;

private:
    Bridge& bridge_;
};

} // namespace lunebar::bridge
