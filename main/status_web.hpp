#pragma once

#include "cn105/types.hpp"

#include <esp_err.h>

namespace app {
esp_err_t status_web_start();
void status_web_publish(const cn105::State &state);
}  // namespace app
