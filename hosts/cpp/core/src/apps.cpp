#include "lunebar/core/apps.hpp"

#include "lunebar/core/log.hpp"

#include <algorithm>
#include <cctype>

namespace lunebar::core {

namespace {

bool same(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) ==
               std::tolower(static_cast<unsigned char>(y));
    });
}

std::string_view tail(std::string_view id) {
    const auto dot = id.rfind('.');
    return dot == std::string_view::npos ? id : id.substr(dot + 1);
}

} // namespace

const AppEntry* find_app(const std::vector<AppEntry>& entries, std::string_view app_id) {
    if (app_id.empty()) {
        return nullptr;
    }
    const auto first = [&entries](auto matches) -> const AppEntry* {
        const auto found = std::ranges::find_if(entries, matches);
        return found == entries.end() ? nullptr : &*found;
    };
    const auto wanted_tail = tail(app_id);
    if (const auto* exact = first([&](const AppEntry& e) { return e.id == app_id; })) {
        return exact;
    }
    if (const auto* cased = first([&](const AppEntry& e) { return same(e.id, app_id); })) {
        return cased;
    }
    if (const auto* by_class =
            first([&](const AppEntry& e) { return e.wm_class && same(*e.wm_class, app_id); })) {
        return by_class;
    }
    return first([&](const AppEntry& e) { return same(tail(e.id), wanted_tail); });
}

void AppIndex::fake(std::vector<AppEntry> entries) {
    entries_ = std::move(entries);
    state_ = State::Read;
    // A read under way is for the real apps: it must neither replace these nor be waited for.
    ++generation_;
    dirty_ = false;
    gate_.mark_ready();
}

std::optional<std::optional<AppEntry>> AppIndex::lookup_now(std::string_view app_id) {
    if (state_ == State::Unread) {
        state_ = State::Reading;
        gate_.reset();
        scope_.spawn(read(), [](const Error& error) {
            log_warn("apps", "reading the installed apps: {}", error.what());
        });
    }
    if (state_ != State::Read) {
        return std::nullopt;
    }
    const auto* found = find_app(entries_, app_id);
    return found != nullptr ? std::optional<AppEntry>(*found) : std::optional<AppEntry>();
}

Task<std::optional<AppEntry>> AppIndex::lookup(std::string app_id, std::stop_token stop) {
    while (true) {
        if (auto found = lookup_now(app_id)) {
            co_return std::move(*found);
        }
        co_await gate_.wait(scheduler_, stop);
    }
}

void AppIndex::changed() {
    if (state_ == State::Read) {
        state_ = State::Unread;
    } else if (state_ == State::Reading) {
        dirty_ = true;
    }
}

// Reads apart from any caller, so one that goes does not leave the read unfinished. A change
// during the read made it stale: it reads again before anyone is told.
Task<void> AppIndex::read() {
    while (true) {
        const auto generation = generation_;
        std::vector<AppEntry> entries;
        try {
            entries = co_await pool_.run(scheduler_, scope_.stop_token(),
                                         [source = source_] { return source->read(); });
        } catch (const Error& error) {
            // Only the current read's state is touched: a read `fake` made stale may fail while a
            // newer one runs, and its change notes are that read's.
            if (generation == generation_) {
                // A change noted during this read is moot: the next read starts from scratch.
                dirty_ = false;
                state_ = State::Unread;
                gate_.mark_failed(error);
            }
            throw;
        }
        if (generation != generation_) {
            co_return; // `fake` has answered for this read
        }
        if (dirty_) {
            dirty_ = false;
            continue;
        }
        entries_ = std::move(entries);
        state_ = State::Read;
        gate_.mark_ready();
        co_return;
    }
}

} // namespace lunebar::core
