#pragma once

#include "cn105/types.hpp"

#include <esp_err.h>
#include <esp_matter.h>

namespace app {
namespace energy {
esp_err_t add(esp_matter::endpoint_t *endpoint);
void initialize_accuracy(uint16_t id);
void publish(uint16_t id, const cn105::State &state);
}

esp_err_t matter_init();
void matter_publish(const cn105::State &state);

}  // namespace app
