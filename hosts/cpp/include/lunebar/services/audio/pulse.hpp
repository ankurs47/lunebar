#pragma once

#include "lunebar/core/primitives.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/pulse/connection.hpp"
#include "lunebar/services/audio/convert.hpp"
#include "lunebar/services/audio/snapshot.hpp"
#include "lunebar/services/audio/tables.hpp"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <variant>
#include <vector>

namespace lunebar::services::audio {

namespace pulse = platform::pulse;

/// The real audio backend over a `platform::pulse::Connection`. While followed it keeps one
/// connection: it fetches the server's defaults, sinks and sources (and with `streams`, the apps'
/// streams), then follows the subscription events, fetching only the item an event names. A lost
/// server clears everything and is retried; callbacks of an older connection are ignored.
class Pulse final : public Backend, public std::enable_shared_from_this<Pulse> {
public:
    static constexpr std::chrono::milliseconds kRetry{2000};
    static constexpr std::chrono::milliseconds kRequestTimeout{5000};

    using Connection = platform::pulse::Connection;
    /// Opens a connection; the tests' fake needs no server.
    using Connect = std::function<std::unique_ptr<Connection>(Connection::Events)>;

    [[nodiscard]] static std::shared_ptr<Pulse> make(core::Scheduler& scheduler, Connect connect);
    ~Pulse() override;

    Pulse(const Pulse&) = delete;
    Pulse& operator=(const Pulse&) = delete;
    Pulse(Pulse&&) = delete;
    Pulse& operator=(Pulse&&) = delete;

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override;
    [[nodiscard]] Snapshot snapshot() const override { return tables_.snapshot(available_); }

    /// Sends `request` once the connection is ready (its first fetches done, which bring the
    /// channel volumes a level is set from), ending with the server's answer or a timeout.
    Write send(Request request) override;

private:
    struct SinkEntry {
        Converted<Device> device;
    };
    struct SourceEntry {
        Converted<Device> device;
    };
    /// A source that monitors a sink: not listed, but recordings from it are told apart.
    struct MonitorEntry {};
    struct StreamEntry {
        Converted<Stream> stream;
        std::uint32_t at = 0;
    };
    struct RecordingEntry {
        Converted<Stream> stream;
        std::uint32_t at = 0;
    };
    using Entry = std::variant<SinkEntry, SourceEntry, MonitorEntry, StreamEntry, RecordingEntry>;
    using Entries = std::vector<std::pair<std::uint32_t, Entry>>;
    /// A list fetch's items, stored together once the list ends.
    struct Batch {
        std::weak_ptr<Pulse> pulse;
        std::uint64_t generation = 0;
        pulse::Facility facility = pulse::Facility::Other;
        Entries entries;
    };

    Pulse(core::Scheduler& scheduler, Connect connect)
        : scheduler_(scheduler), connect_(std::move(connect)) {}

    // The connection's life (pulse.cpp).
    void connect();
    [[nodiscard]] Connection::Events events_for(std::uint64_t generation);
    void disconnect();
    void retry_later();
    [[nodiscard]] bool wanted() const noexcept { return follow_.devices || follow_.streams; }
    [[nodiscard]] bool is_current(std::uint64_t generation) const noexcept {
        return connection_ != nullptr && generation_ == generation;
    }
    void state_changed(std::uint64_t generation, pulse::State state);
    void became_ready();
    void lost();
    void log_loss(const std::string& message);

    // What the server has (pulse_fetch.cpp).
    void fetch_all();
    void fetch_server();
    void fetch_devices();
    void fetch_streams();
    void event(std::uint64_t generation, pulse::Facility facility, pulse::Operation operation,
               std::uint32_t index);
    void fetch_one(pulse::Facility facility, std::uint32_t index);
    void replace(pulse::Facility facility, Entries entries);
    void put(std::uint32_t index, Entry entry);
    void remove(pulse::Facility facility, std::uint32_t index);
    void loaded();
    [[nodiscard]] static Entry sink_entry(const pulse::Device& sink);
    [[nodiscard]] static Entry source_entry(const pulse::Device& source);
    [[nodiscard]] static Entry stream_entry(const pulse::Stream& stream);
    [[nodiscard]] static Entry recording_entry(const pulse::Stream& stream);
    [[nodiscard]] std::shared_ptr<Batch> start_batch(pulse::Facility facility);
    void end_batch(const std::shared_ptr<Batch>& batch);
    template <typename Info, typename Make>
    [[nodiscard]] Connection::Listing<Info> batch_listing(pulse::Facility facility, Make make);
    template <typename Info, typename Make>
    [[nodiscard]] Connection::Listing<Info> one_listing(std::uint32_t index, Make make);

    // Sending requests (pulse_requests.cpp). Each is answered exactly once, so the service's
    // setter never waits forever; those in flight when the connection goes are failed, since
    // libpulse never calls their callbacks then.
    [[nodiscard]] core::Task<void> run(const Request& request);
    [[nodiscard]] bool dispatch(const Request& request, Connection::Done done);
    [[nodiscard]] std::shared_ptr<core::ReadyGate> track(std::uint64_t id);
    void answer(std::uint64_t id, bool ok);
    void fail_all(const std::string& reason);
    static Write send_when_ready(std::weak_ptr<Pulse> weak, core::Scheduler* scheduler,
                                 std::shared_ptr<core::ReadyGate> gate, Request request);
    static core::Task<void> wait_answer(std::weak_ptr<Pulse> weak, core::Scheduler* scheduler,
                                        std::shared_ptr<core::ReadyGate> answered,
                                        std::uint64_t id);

    core::Scheduler& scheduler_;
    Connect connect_;
    std::unique_ptr<Connection> connection_;
    std::uint64_t generation_ = 0;
    bool ready_ = false;
    bool available_ = false;
    /// List fetches started since the connection became ready, not yet ended.
    std::size_t loading_ = 0;
    /// Whether the server's loss was logged, so retries don't log it again.
    bool loss_logged_ = false;
    Follow follow_;
    Tables tables_;
    std::map<Target, platform::pulse::Volumes> volumes_;
    Notifier notifier_;
    /// Open once the connection is ready and its first fetches are done.
    std::shared_ptr<core::ReadyGate> gate_ = std::make_shared<core::ReadyGate>();
    std::map<std::uint64_t, std::shared_ptr<core::ReadyGate>> answers_;
    std::uint64_t next_answer_ = 0;
    core::ScopedTimer retry_;
};

} // namespace lunebar::services::audio
