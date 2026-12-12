#include "ota_recovery.hpp"

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#include <esp_image_format.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <atomic>

namespace app::recovery {
namespace {
constexpr char kTag[] = "ota_recovery";
std::atomic<bool> awaiting_health{false};

bool has_state(const esp_partition_t *slot, esp_ota_img_states_t expected) {
    esp_ota_img_states_t state{};
    return slot && esp_ota_get_state_partition(slot, &state) == ESP_OK && state == expected;
}

bool valid_image(const esp_partition_t *slot) {
    if (!has_state(slot, ESP_OTA_IMG_VALID)) return false;
    esp_partition_pos_t position{};
    position.offset = slot->address;
    position.size = slot->size;
    esp_image_metadata_t image{};
    return esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &image) == ESP_OK;
}

void deadline(void *) {
    // A reset while PENDING_VERIFY makes the bootloader abort this trial.
    // Avoid writing OTA metadata concurrently with the Matter task.
    if (pending()) {
        ESP_LOGE(kTag, "OTA health deadline expired, restarting for bootloader rollback");
        esp_restart();
    }
}
}

bool pending() { return awaiting_health.load(); }

bool can_stage(const esp_partition_t *target) {
    const auto *running = esp_ota_get_running_partition();
    // During a download the running app becomes the sole recovery image.
    return !pending() && running && target && running != target &&
           esp_ota_get_app_partition_count() == 2 &&
           target == esp_ota_get_next_update_partition(running) &&
           running == esp_ota_get_boot_partition() && valid_image(running);
}

bool verified_fallback() {
    const auto *running = esp_ota_get_running_partition();
    return running && running == esp_ota_get_boot_partition() &&
           esp_ota_get_app_partition_count() == 2 &&
           has_state(esp_ota_get_next_update_partition(running), ESP_OTA_IMG_VALID) &&
           esp_ota_check_rollback_is_possible();
}

void start() {
    const auto *running = esp_ota_get_running_partition();
    if (!has_state(running, ESP_OTA_IMG_PENDING_VERIFY)) {
        if (!has_state(running, ESP_OTA_IMG_VALID))
            ESP_LOGE(kTag, "Unconfirmed boot metadata. Check bootloader and slots over USB");
        return;
    }
    awaiting_health = true;
    if (!verified_fallback()) {
        ESP_LOGE(kTag, "No verified rollback slot. Preserve running app for USB recovery");
        return;
    }
    esp_timer_create_args_t args{};
    args.callback = deadline;
    args.name = "ota_deadline";
    esp_timer_handle_t timer{};
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_once(timer, 300ULL * 1000000));
    ESP_LOGI(kTag, "Verified rollback slot, starting five-minute health check");
}

void confirm() {
    if (!pending() || !verified_fallback()) return;
    const auto *running = esp_ota_get_running_partition();
    if (!has_state(running, ESP_OTA_IMG_PENDING_VERIFY)) return;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK && has_state(running, ESP_OTA_IMG_VALID)) {
        awaiting_health = false;
        ESP_LOGI(kTag, "OTA boot verified after network and CN105 came online");
    } else {
        ESP_LOGE(kTag, "OTA confirmation failed");
    }
}
}
#endif
