#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

namespace lunebar::bridge {

/// The `io` host functions: cancel tokens, processes, files, `pick`, secrets, HTTP, sockets and
/// WebSockets. Each hands the work to a `core` interface the bridge was given.
class IoHandlers final : public contract::bindings::io::Handlers {
public:
    explicit IoHandlers(Bridge& bridge) noexcept : bridge_(bridge) {}

    contract::Value token() override;
    contract::Value spawn_detached(std::vector<std::string> argv) override;
    contract::Value write(std::uint32_t stream, std::string text) override;
    core::Task<contract::Value> pick(std::string program, std::string json,
                                     std::stop_token stop) override;
    core::Task<contract::Value> read_file(std::string path, std::optional<std::string> program,
                                          std::stop_token stop) override;
    core::Task<contract::Value> secret(std::string name, std::stop_token stop) override;
    core::Task<contract::Value> http(contract::Value request, std::stop_token stop) override;
    std::unique_ptr<contract::Resource> socket(std::string path,
                                               contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource> websocket(std::string url, core::StringPairs headers,
                                                  std::vector<std::string> protocols,
                                                  std::uint32_t max_message_bytes,
                                                  std::string request_id,
                                                  contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource>
    watch_file(std::string path, contract::bindings::EventEmitter events) override;
    std::unique_ptr<contract::Resource> spawn(std::vector<std::string> argv, core::StringPairs env,
                                              bool input,
                                              contract::bindings::EventEmitter events) override;

private:
    Bridge& bridge_;
};

} // namespace lunebar::bridge
