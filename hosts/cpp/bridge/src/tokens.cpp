#include "functions.hpp"
#include "resources.hpp"

namespace lunebar::bridge {

void register_tokens(Registrar& registrar, Bridge& bridge) {
    registrar.register_function("token", [&bridge](std::span<const contract::Value>) {
        return contract::Value(bridge.handles().insert(std::make_unique<TokenResource>()));
    });
}

} // namespace lunebar::bridge
