#pragma once

#include <sdkconfig.h>
#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#include <esp_ota_ops.h>

namespace app::recovery {
void start();
bool pending();
bool can_stage(const esp_partition_t *target);
bool verified_fallback();
void confirm();
}
#endif
