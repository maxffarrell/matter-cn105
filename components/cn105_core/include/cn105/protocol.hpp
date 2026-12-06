#pragma once

#include "cn105/types.hpp"
#include "frame_parser.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace cn105 {

constexpr size_t kMaxFrameSize = 22;

struct Frame {
    uint8_t command = 0;
    uint8_t payload_length = 0;
    std::array<uint8_t, 16> payload{};
};

class FrameParser {
public:
    std::optional<Frame> feed(uint8_t byte);
    void reset();
    bool last_checksum_failed() const { return last_checksum_failed_; }

private:
    cn105_protocol::FrameParser parser_;
    bool last_checksum_failed_ = false;
};

uint8_t checksum(const uint8_t *data, size_t size);
float decode_temperature(uint8_t legacy, uint8_t half_degree, int legacy_offset = 10);
uint8_t encode_temperature(float temperature_c);

std::array<uint8_t, 8> make_connect_request(bool installer_mode = false);
std::array<uint8_t, kMaxFrameSize> make_info_request(uint8_t info_code);
std::optional<std::array<uint8_t, kMaxFrameSize>> make_control_request(const ControlRequest &request);

bool apply_response(const Frame &frame, State &state);

}  // namespace cn105
