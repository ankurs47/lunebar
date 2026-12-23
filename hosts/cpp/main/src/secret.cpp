#include "secret.hpp"

#include "lunebar/app/ipc/client.hpp"
#include "lunebar/app/ipc/paths.hpp"
#include "lunebar/core/environment.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/secrets.hpp"
#include "lunebar/platform/libsecret_keyring.hpp"

#include "msg.hpp"

#include <expected>
#include <istream>
#include <iterator>
#include <ostream>

namespace lunebar::app {

namespace {

// What stdin holds, less its last line break; the reason when it holds nothing.
std::expected<std::string, std::string> read_secret(std::istream& in) {
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    text.erase(text.find_last_not_of("\r\n") + 1);
    if (text.empty()) {
        return std::unexpected("nothing on stdin");
    }
    return text;
}

std::expected<void, std::string> apply(SecretAction action, const std::string& name,
                                       std::istream& in) {
    if (action == SecretAction::Clear) {
        return platform::LibsecretKeyring::clear(name);
    }
    const auto secret = read_secret(in);
    if (!secret) {
        return std::unexpected(secret.error());
    }
    return platform::LibsecretKeyring::store(name, *secret);
}

void reload_running_bar(std::ostream& err) {
    const auto paths = ipc::Paths::resolve(core::process_environment());
    if (!paths) {
        return;
    }
    if (const auto reloaded = ipc::reload_if_running(paths->socket); !reloaded) {
        err << "lunebar: the running bar didn't reload: " << reloaded.error() << '\n';
    }
}

} // namespace

int run_secret(SecretAction action, const std::string& name, std::istream& in, std::ostream& err) {
    try {
        core::check_secret_name(name);
    } catch (const core::Error& error) {
        err << "lunebar: " << error.what() << '\n';
        return kUsageStatus;
    }
    if (const auto done = apply(action, name, in); !done) {
        err << "lunebar: secret " << name << ": " << done.error() << '\n';
        return 1;
    }
    reload_running_bar(err);
    return 0;
}

} // namespace lunebar::app
