#pragma once

#include "cn105/types.hpp"

namespace app::energy {
// CN105 status 0x06 carries two unsigned 16-bit fields, in W and tenths of kWh.
constexpr int64_t kMaxPowerMw = 65535LL * 1000;
constexpr int64_t kMaxEnergyMwh = 65535LL * 100000;

inline std::optional<int64_t> active_power_mw(const cn105::State &state) {
    if (!state.connected || !state.input_power_w) return std::nullopt;
    return int64_t{*state.input_power_w} * 1000;
}

inline std::optional<int64_t> imported_energy_mwh(const cn105::State &state) {
    if (!state.connected || !state.energy_wh) return std::nullopt;
    return static_cast<int64_t>(*state.energy_wh) * 1000;
}
} // namespace app::energy
