#pragma once

#include "ota_pq_manifest.hpp"

#include <esp_partition.h>
#include <esp_err.h>
#include <esp_ota_ops.h>
#include <sdkconfig.h>

namespace app::ota_pq {
bool read_digest(const esp_partition_t *partition, size_t image_size, Digest &digest);

class UpdateSlotLock {
public:
    UpdateSlotLock();
    ~UpdateSlotLock();
    UpdateSlotLock(const UpdateSlotLock &) = delete;
    UpdateSlotLock &operator=(const UpdateSlotLock &) = delete;
    explicit operator bool() const { return acquired_; }

private:
    bool acquired_ = false;
};

#if CONFIG_CN105_SIGNED_WEB_OTA
esp_err_t begin_web_image(const esp_partition_t *partition, esp_ota_handle_t *handle);
esp_err_t select_web_image(const esp_partition_t *partition);
#endif
}
