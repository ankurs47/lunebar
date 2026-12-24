#pragma once

#include "lunebar/contract/value.hpp"
#include "lunebar/fakes/fake_server.hpp"

#include <memory>
#include <string>

namespace lunebar::app {

/// The local HTTP and WebSocket server of a JS test: started by the first hook that needs it.
class FakeHttp {
public:
    [[nodiscard]] contract::Value url();
    void route(const std::string& path, const contract::Value& route);
    [[nodiscard]] contract::Value hits();
    void push(const std::string& text);
    void close_sockets(std::uint32_t code);

private:
    fakes::FakeServer& server();

    std::unique_ptr<fakes::FakeServer> server_;
};

} // namespace lunebar::app
