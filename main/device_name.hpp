#pragma once

#include <cstddef>

namespace app {
inline constexpr std::size_t kDeviceNameCapacity = 33;
void device_name_init();
void device_name_advertise();
const char *device_name();
}
