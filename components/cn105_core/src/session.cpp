#include "cn105/session.hpp"

#include <algorithm>
#include <utility>

namespace cn105 {
namespace {
constexpr uint64_t kResponseTimeoutMs = 1500;
constexpr uint64_t kInterPacketDelayMs = 250;
constexpr uint64_t kReconnectDelayMs = 2000;
constexpr uint8_t kMaxRetries = 2;
constexpr std::array<uint8_t, 5> kPollCodes{0x02, 0x03, 0x06, 0x09, 0x04};
}  // namespace

Session::Session(WriteCallback write, StateCallback changed)
    : write_(std::move(write)), changed_(std::move(changed)) {}

void Session::start(uint64_t now_ms) {
    parser_.reset();
    pending_ = Pending::None;
    queued_.reset();
    link_established_ = false;
    poll_index_ = 0;
    retries_ = 0;
    state_ = State{};
    send_connect(now_ms);
}

bool Session::enqueue(const ControlRequest &request) {
    if (!state_.connected || request.empty()) return false;
    if (!queued_) queued_ = ControlRequest{};
    if (request.power) queued_->power = request.power;
    if (request.mode) queued_->mode = request.mode;
    if (request.target_temperature_c) queued_->target_temperature_c = request.target_temperature_c;
    if (request.fan) queued_->fan = request.fan;
    if (request.vane) queued_->vane = request.vane;
    return true;
}

void Session::send_connect(uint64_t now_ms) {
    const auto packet = make_connect_request();
    transmit(packet.data(), packet.size(), Pending::Connect, now_ms);
}

void Session::transmit(const uint8_t *data, size_t size, Pending pending, uint64_t now_ms, bool retry) {
    std::copy_n(data, size, last_packet_.begin());
    last_packet_size_ = size;
    write_(last_packet_.data(), last_packet_size_);
    pending_ = pending;
    retry_pending_ = retry;
    retries_ = 0;
    deadline_ms_ = now_ms + kResponseTimeoutMs;
}

void Session::send_next(uint64_t now_ms) {
    if (!link_established_) {
        send_connect(now_ms);
        return;
    }
    if (queued_) {
        const auto packet = make_control_request(*queued_);
        // A lost acknowledgement does not establish that the unit failed to start.
        const bool retry = queued_->power != Power::On;
        queued_.reset();
        if (packet) {
            transmit(packet->data(), packet->size(), Pending::Set, now_ms, retry);
            return;
        }
    }
    pending_info_code_ = kPollCodes[poll_index_++ % kPollCodes.size()];
    const auto packet = make_info_request(pending_info_code_);
    transmit(packet.data(), packet.size(), Pending::Info, now_ms);
}

void Session::tick(uint64_t now_ms) {
    if (pending_ != Pending::None && now_ms >= deadline_ms_) {
        ++state_.timeouts;
        if (retry_pending_ && ++retries_ <= kMaxRetries) {
            write_(last_packet_.data(), last_packet_size_);
            deadline_ms_ = now_ms + kResponseTimeoutMs;
        } else {
            pending_ = Pending::None;
            queued_.reset();
            link_established_ = false;
            poll_index_ = 0;
            if (state_.connected) {
                state_.connected = false;
                notify();
            }
            next_action_ms_ = now_ms + kReconnectDelayMs;
        }
    }
    if (pending_ == Pending::None && now_ms >= next_action_ms_) send_next(now_ms);
}

void Session::feed(uint8_t byte, uint64_t now_ms) {
    auto frame = parser_.feed(byte);
    if (parser_.last_checksum_failed()) {
        ++state_.checksum_errors;
        notify();
    }
    if (frame) handle_frame(*frame, now_ms);
}

void Session::handle_frame(const Frame &frame, uint64_t now_ms) {
    ++state_.valid_frames;
    const auto previous_pending = pending_;
    bool changed = false;
    if (frame.command == 0x7A && pending_ == Pending::Connect) {
        link_established_ = true;
        pending_ = Pending::None;
    } else if (frame.command == 0x61 && pending_ == Pending::Set) {
        pending_ = Pending::None;
        poll_index_ = 0;  // Confirm writes by reading settings first.
    } else if (frame.command == 0x62) {
        changed = apply_response(frame, state_);
        if (pending_ == Pending::Info && frame.payload_length == 16 && frame.payload[0] == pending_info_code_) {
            pending_ = Pending::None;
            if (!state_.connected && pending_info_code_ == kPollCodes.front()) {
                const uint8_t power = frame.payload[3];
                state_.connected = power == static_cast<uint8_t>(Power::Off) || power == static_cast<uint8_t>(Power::On);
                if (!state_.connected) poll_index_ = 0;
            }
        }
    }
    if (previous_pending != Pending::None && pending_ == Pending::None)
        next_action_ms_ = now_ms + kInterPacketDelayMs;
    if (changed) notify();
}

void Session::notify() {
    if (changed_) changed_(state_);
}

}  // namespace cn105
