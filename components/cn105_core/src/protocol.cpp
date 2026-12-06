#include "cn105/protocol.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cn105 {
namespace {

template <typename Enum, size_t N>
std::optional<Enum> decode_enum(uint8_t raw, const std::array<Enum, N> &values) {
    for (const auto value : values) {
        if (static_cast<uint8_t>(value) == raw) return value;
    }
    return std::nullopt;
}

constexpr std::array<Mode, 5> kModes{Mode::Heat, Mode::Dry, Mode::Cool, Mode::Fan, Mode::Auto};
constexpr std::array<Fan, 6> kFans{Fan::Auto, Fan::Quiet, Fan::Speed1, Fan::Speed2, Fan::Speed3, Fan::Speed4};
constexpr std::array<Vane, 7> kVanes{Vane::Auto, Vane::Position1, Vane::Position2, Vane::Position3,
                                     Vane::Position4, Vane::Position5, Vane::Swing};

void finish(std::array<uint8_t, kMaxFrameSize> &packet) {
    packet.back() = checksum(packet.data(), packet.size() - 1);
}

}  // namespace

uint8_t checksum(const uint8_t *data, size_t size) {
    return cn105_protocol::checksum(data, static_cast<int>(size));
}

float decode_temperature(uint8_t legacy, uint8_t half_degree, int legacy_offset) {
    if (half_degree != 0) return (static_cast<int>(half_degree) - 128) / 2.0f;
    return static_cast<float>(legacy + legacy_offset);
}

uint8_t encode_temperature(float temperature_c) {
    const float clamped = std::clamp(temperature_c, 16.0f, 31.0f);
    return static_cast<uint8_t>(std::lround(clamped * 2.0f) + 128);
}

void FrameParser::reset() {
    parser_.reset();
}

std::optional<Frame> FrameParser::feed(uint8_t byte) {
    last_checksum_failed_ = false;
    parser_.feed(byte);
    Frame result;
    if (static_cast<size_t>(parser_.data_length()) > result.payload.size()) {
        reset();
        return std::nullopt;
    }
    if (!parser_.frame_complete()) return std::nullopt;

    if (!parser_.checksum_valid()) {
        last_checksum_failed_ = true;
        reset();
        return std::nullopt;
    }

    result.command = parser_.command();
    result.payload_length = static_cast<uint8_t>(parser_.data_length());
    std::copy_n(parser_.data(), result.payload_length, result.payload.begin());
    reset();
    return result;
}

std::array<uint8_t, 8> make_connect_request(bool installer_mode) {
    std::array<uint8_t, 8> result{0xFC, static_cast<uint8_t>(installer_mode ? 0x5B : 0x5A),
                                  0x01, 0x30, 0x02, 0xCA, 0x01, 0x00};
    result.back() = checksum(result.data(), result.size() - 1);
    return result;
}

std::array<uint8_t, kMaxFrameSize> make_info_request(uint8_t info_code) {
    std::array<uint8_t, kMaxFrameSize> result{};
    result[0] = 0xFC;
    result[1] = 0x42;
    result[2] = 0x01;
    result[3] = 0x30;
    result[4] = 0x10;
    result[5] = info_code;
    finish(result);
    return result;
}

std::optional<std::array<uint8_t, kMaxFrameSize>> make_control_request(const ControlRequest &request) {
    if (request.empty()) return std::nullopt;
    std::array<uint8_t, kMaxFrameSize> result{};
    result[0] = 0xFC;
    result[1] = 0x41;
    result[2] = 0x01;
    result[3] = 0x30;
    result[4] = 0x10;
    result[5] = 0x01;
    if (request.power) {
        result[6] |= 0x01;
        result[8] = static_cast<uint8_t>(*request.power);
    }
    if (request.mode) {
        result[6] |= 0x02;
        result[9] = static_cast<uint8_t>(*request.mode);
    }
    if (request.target_temperature_c) {
        result[6] |= 0x04;
        result[19] = encode_temperature(*request.target_temperature_c);
    }
    if (request.fan) {
        result[6] |= 0x08;
        result[11] = static_cast<uint8_t>(*request.fan);
    }
    if (request.vane) {
        result[6] |= 0x10;
        result[12] = static_cast<uint8_t>(*request.vane);
    }
    finish(result);
    return result;
}

bool apply_response(const Frame &frame, State &state) {
    if (frame.command != 0x62 || frame.payload_length != 16) return false;
    const auto &p = frame.payload;
    switch (p[0]) {
    case 0x02: {
        const auto power = decode_enum(p[3], std::array<Power, 2>{Power::Off, Power::On});
        uint8_t raw_mode = p[4] > 0x08 ? static_cast<uint8_t>(p[4] - 0x08) : p[4];
        const auto mode = decode_enum(raw_mode, kModes);
        const auto fan = decode_enum(p[6], kFans);
        const auto vane = decode_enum(p[7], kVanes);
        if (power) state.power = power;
        if (mode) state.mode = mode;
        if (fan) state.fan = fan;
        if (vane) state.vane = vane;
        const float target = p[11] ? decode_temperature(p[5], p[11]) : 31.0f - p[5];
        if (target >= 10.0f && target <= 31.5f) state.target_temperature_c = target;
        return true;
    }
    case 0x03: {
        const float room = decode_temperature(p[3], p[6]);
        if (room >= 0.0f && room <= 50.0f) state.room_temperature_c = room;
        if (p[5] > 1) {
            const float outside = (static_cast<int>(p[5]) - 128) / 2.0f;
            if (outside >= -50.0f && outside <= 70.0f) state.outside_temperature_c = outside;
        }
        const uint32_t runtime = (static_cast<uint32_t>(p[11]) << 16) |
                                 (static_cast<uint32_t>(p[12]) << 8) | p[13];
        if (runtime != 0) state.runtime_minutes = runtime;
        return true;
    }
    case 0x06:
        state.operating = p[4] != 0;
        state.compressor_frequency_hz = p[4] ? p[3] : 0;
        state.input_power_w = (static_cast<uint32_t>(p[5]) << 8) | p[6];
        state.energy_wh = 100ULL * ((static_cast<uint32_t>(p[7]) << 8) | p[8]);
        return true;
    case 0x04:
        state.error_code = static_cast<uint16_t>(((p[4] & 0x7F) << 8) | p[5]);
        return true;
    case 0x09:
        // Some indoor units report only coarse stage information in this packet.
        state.operating = p[4] != 0;
        return true;
    default:
        return false;
    }
}

}  // namespace cn105
