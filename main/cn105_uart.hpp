#pragma once

#include "cn105/types.hpp"

#include <functional>

namespace app {

using StateCallback = std::function<void(const cn105::State &)>;

bool cn105_uart_start(StateCallback callback);
bool cn105_enqueue(const cn105::ControlRequest &request);

}  // namespace app
