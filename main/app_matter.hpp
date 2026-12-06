#pragma once

#include "cn105/types.hpp"

#include <esp_err.h>
#include <esp_matter.h>

namespace app {

esp_err_t matter_init();
void matter_publish(const cn105::State &state);

}  // namespace app
