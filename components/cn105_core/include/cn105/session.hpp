#pragma once

#include "cn105/protocol.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

namespace cn105 {

class Session {
public:
    using WriteCallback = std::function<void(const uint8_t *, size_t)>;
    using StateCallback = std::function<void(const State &)>;

    Session(WriteCallback write, StateCallback changed);

    void start(uint64_t now_ms);
    void tick(uint64_t now_ms);
    void feed(uint8_t byte, uint64_t now_ms);
    bool enqueue(const ControlRequest &request, uint64_t requested_ms);
    const State &state() const { return state_; }

private:
    enum class Pending { None, Connect, Set, Info };

    void send_connect(uint64_t now_ms);
    void send_next(uint64_t now_ms);
    void transmit(const uint8_t *data, size_t size, Pending pending, uint64_t now_ms, bool retry = true);
    void handle_frame(const Frame &frame, uint64_t now_ms);
    void notify();

    WriteCallback write_;
    StateCallback changed_;
    FrameParser parser_;
    State state_;
    std::optional<ControlRequest> queued_;
    uint64_t start_requested_ms_ = 0;
    bool awaiting_power_report_ = false;
    Pending pending_ = Pending::None;
    bool link_established_ = false;
    bool retry_pending_ = true;
    uint8_t pending_info_code_ = 0;
    size_t poll_index_ = 0;
    uint8_t retries_ = 0;
    std::array<uint8_t, kMaxFrameSize> last_packet_{};
    size_t last_packet_size_ = 0;
    uint64_t deadline_ms_ = 0;
    uint64_t next_action_ms_ = 0;
};

}  // namespace cn105
