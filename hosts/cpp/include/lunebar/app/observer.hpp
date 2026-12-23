#pragma once

#include <expected>
#include <optional>
#include <span>
#include <string>

namespace lunebar::app {

/// What the app reports about loading the config. The embedder turns it into notifications,
/// file watches and replies to `lunebar msg reload`; every report has an empty default.
class ConfigObserver {
public:
    virtual ~ConfigObserver() = default;

    /// A config ran, with its `notify_errors`; `error` is the user's config's when the default
    /// runs in its place (at startup).
    virtual void config_ran(bool /*notify_errors*/, const std::optional<std::string>& /*error*/) {}
    virtual void config_failed(const std::string& /*error*/) {}
    /// The files the running config's modules came from: a change to one reloads.
    virtual void watch_config(std::span<const std::string> /*files*/) {}
    /// A load, from a start or a reload, finished.
    virtual void reloaded(const std::expected<void, std::string>& /*result*/) {}
};

} // namespace lunebar::app
