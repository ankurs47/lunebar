#include "lunebar/platform/libsecret_keyring.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/platform/gio_call.hpp"
#include "lunebar/platform/glib_owned.hpp"

#include <giomm/asyncresult.h>
#include <glibmm/error.h>

#include <format>
#include <libsecret/secret.h>
#include <memory>

namespace lunebar::platform {

namespace {

const SecretSchema* schema() {
    static const SecretSchema value = {
        "org.lunebar.Secret",
        SECRET_SCHEMA_DONT_MATCH_NAME,
        {{"application", SECRET_SCHEMA_ATTRIBUTE_STRING}, {"name", SECRET_SCHEMA_ATTRIBUTE_STRING}},
        0,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr};
    return &value;
}

/// Hands a GIO-style result to a giomm slot, from a C API that wants a `GAsyncReadyCallback`.
void ready(GObject* /*source*/, GAsyncResult* result, gpointer data) {
    const std::unique_ptr<Gio::SlotAsyncReady> slot(static_cast<Gio::SlotAsyncReady*>(data));
    auto wrapped = Glib::wrap(result, true);
    (*slot)(wrapped);
}

struct Free {
    void operator()(gchar* secret) const noexcept { secret_password_free(secret); }
};

} // namespace

core::Task<std::optional<std::string>> LibsecretKeyring::lookup(std::string name,
                                                                std::stop_token stop) {
    try {
        co_return co_await gio_call(
            scheduler_, kLookupTimeout, std::move(stop),
            [name](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& cancel) {
                secret_password_lookup(schema(), cancel->gobj(), &ready,
                                       new Gio::SlotAsyncReady(slot), "application", "lunebar",
                                       "name", name.c_str(), nullptr);
            },
            [](const Glib::RefPtr<Gio::AsyncResult>& result) -> std::optional<std::string> {
                OwnedError error;
                const std::unique_ptr<gchar, Free> found(
                    secret_password_lookup_finish(result->gobj(), std::out_ptr(error)));
                if (error) {
                    Glib::Error::throw_exception(error.release());
                }
                return found ? std::optional<std::string>(found.get()) : std::nullopt;
            });
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::TimedOut) {
            throw core::Error::timed_out(std::format("no answer in {} s", kLookupTimeout.count()));
        }
        throw;
    }
}

std::expected<void, std::string> LibsecretKeyring::store(const std::string& name,
                                                         const std::string& secret) {
    OwnedError error;
    secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT,
                               std::format("Lunebar: {}", name).c_str(), secret.c_str(), nullptr,
                               std::out_ptr(error), "application", "lunebar", "name", name.c_str(),
                               nullptr);
    if (error) {
        return std::unexpected(std::string(error->message));
    }
    return {};
}

std::expected<void, std::string> LibsecretKeyring::clear(const std::string& name) {
    OwnedError error;
    secret_password_clear_sync(schema(), nullptr, std::out_ptr(error), "application", "lunebar",
                               "name", name.c_str(), nullptr);
    if (error) {
        return std::unexpected(std::string(error->message));
    }
    return {};
}

} // namespace lunebar::platform
