#pragma once

#include <cstdint>
#include <optional>

namespace cn105 {

enum class Power : uint8_t { Off = 0x00, On = 0x01 };
enum class Mode : uint8_t { Heat = 0x01, Dry = 0x02, Cool = 0x03, Fan = 0x07, Auto = 0x08 };
enum class Fan : uint8_t { Auto = 0x00, Quiet = 0x01, Speed1 = 0x02, Speed2 = 0x03, Speed3 = 0x05, Speed4 = 0x06 };
enum class Vane : uint8_t { Auto = 0x00, Position1 = 0x01, Position2 = 0x02, Position3 = 0x03,
                            Position4 = 0x04, Position5 = 0x05, Swing = 0x07 };

struct State {
    bool connected = false;
    std::optional<Power> power;
    std::optional<Mode> mode;
    std::optional<float> target_temperature_c;
    std::optional<float> room_temperature_c;
    std::optional<float> outside_temperature_c;
    std::optional<Fan> fan;
    std::optional<Vane> vane;
    std::optional<bool> operating;
    std::optional<uint16_t> compressor_frequency_hz;
    std::optional<uint32_t> input_power_w;
    std::optional<uint64_t> energy_wh;
    std::optional<uint32_t> runtime_minutes;
    std::optional<uint16_t> error_code;
    uint32_t valid_frames = 0;
    uint32_t checksum_errors = 0;
    uint32_t timeouts = 0;
};

struct ControlRequest {
    std::optional<Power> power;
    std::optional<Mode> mode;
    std::optional<float> target_temperature_c;
    std::optional<Fan> fan;
    std::optional<Vane> vane;

    bool empty() const {
        return !power && !mode && !target_temperature_c && !fan && !vane;
    }
};

}  // namespace cn105
