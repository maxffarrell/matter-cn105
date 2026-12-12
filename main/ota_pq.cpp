#include "ota_pq.hpp"
#include "ota_recovery.hpp"
#include "ota_pq_public_key.hpp"

#ifndef CN105_GITHUB_OTA
#include <app/clusters/ota-requestor/OTARequestorInterface.h>
#include <platform/PlatformManager.h>
#endif
#include <esp_image_format.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <platform/ConfigurationManager.h>
#include <psa/crypto.h>
#include <sdkconfig.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <new>

namespace app::ota_pq {
namespace {
std::atomic<bool> exclusive_update{false};
}

UpdateSlotLock::UpdateSlotLock() {
#ifndef CN105_GITHUB_OTA
    chip::DeviceLayer::PlatformMgr().LockChipStack();
    auto *requestor = chip::GetRequestorInstance();
    // The HTTP recovery path must also work when the Matter requestor never started.
    using State = chip::OTARequestorInterface::OTAUpdateStateEnum;
    const auto state = requestor ? requestor->GetCurrentUpdateState() : State::kUnknown;
    const bool available = state == State::kIdle || state == State::kUnknown;
    if (available) acquired_ = !exclusive_update.exchange(true);
    chip::DeviceLayer::PlatformMgr().UnlockChipStack();
#else
    acquired_ = !exclusive_update.exchange(true);
#endif
}

UpdateSlotLock::~UpdateSlotLock() {
    if (acquired_) exclusive_update = false;
}

bool read_digest(const esp_partition_t *partition, size_t image_size, app::ota_pq::Digest &digest) {
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&hash, PSA_ALG_SHA_512) != PSA_SUCCESS) {
        return false;
    }
    uint8_t buffer[512];
    for (size_t offset = 0; offset < image_size;) {
        const size_t count = std::min(sizeof(buffer), image_size - offset);
        if (esp_partition_read(partition, offset, buffer, count) != ESP_OK ||
            psa_hash_update(&hash, buffer, count) != PSA_SUCCESS) {
            psa_hash_abort(&hash);
            return false;
        }
        offset += count;
    }
    size_t written = 0;
    const auto result = psa_hash_finish(&hash, digest.data(), digest.size(), &written);
    psa_hash_abort(&hash);
    return result == PSA_SUCCESS && written == digest.size();
}

}

#ifndef CN105_GITHUB_OTA
namespace {
constexpr char kTag[] = "ota_pq";

bool authorize(const esp_partition_t *partition, chip::OTARequestorInterface &requestor) {
    uint32_t current_version = 0;
    if (chip::DeviceLayer::ConfigurationMgr().GetSoftwareVersion(current_version) != CHIP_NO_ERROR) {
        return false;
    }
    const uint32_t target_version = requestor.GetTargetVersion();
    if (target_version <= current_version) return false;

    esp_partition_pos_t position{};
    position.offset = partition->address;
    position.size = partition->size;
    esp_image_metadata_t image{};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &image) != ESP_OK ||
        image.image_len > partition->size ||
        partition->size - image.image_len < sizeof(app::ota_pq::Trailer)) {
        return false;
    }

    std::unique_ptr<app::ota_pq::Trailer> trailer(new (std::nothrow) app::ota_pq::Trailer);
    app::ota_pq::Digest digest;
    return trailer &&
        esp_partition_read(partition, image.image_len, trailer->data(), trailer->size()) == ESP_OK &&
        app::ota_pq::read_digest(partition, image.image_len, digest) &&
        app::ota_pq::verify(*trailer, digest, app::ota_pq::kTrustedKey,
                            CONFIG_DEVICE_VENDOR_ID, CONFIG_DEVICE_PRODUCT_ID, target_version, image.image_len);
}
}

extern "C" esp_err_t __real_esp_ota_set_boot_partition(const esp_partition_t *partition);

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
extern "C" esp_err_t __real_esp_ota_begin(const esp_partition_t *, size_t, esp_ota_handle_t *);
extern "C" esp_err_t __wrap_esp_ota_begin(const esp_partition_t *partition, size_t size, esp_ota_handle_t *handle) {
    if (app::ota_pq::exclusive_update.load()) return ESP_ERR_INVALID_STATE;
    if (!app::recovery::can_stage(partition)) return ESP_ERR_INVALID_STATE;
    return __real_esp_ota_begin(partition, size, handle);
}
#endif

// ESP-Matter selects the new boot slot through this ESP-IDF call after BDX.
extern "C" esp_err_t __wrap_esp_ota_set_boot_partition(const esp_partition_t *partition) {
    if (app::ota_pq::exclusive_update.load()) return ESP_ERR_INVALID_STATE;
    auto *requestor = chip::GetRequestorInstance();
    if (!requestor ||
        requestor->GetCurrentUpdateState() != chip::OTARequestorInterface::OTAUpdateStateEnum::kApplying) {
        return ESP_ERR_OTA_VALIDATE_FAILED;
    }
    if (!partition || partition != esp_ota_get_next_update_partition(nullptr) || !authorize(partition, *requestor)) {
        ESP_LOGE(kTag, "OTA refused: ML-DSA-87 authorization failed");
        requestor->CancelImageUpdate();
        return ESP_ERR_OTA_VALIDATE_FAILED;
    }

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    if (!app::recovery::can_stage(partition)) return ESP_ERR_INVALID_STATE;
#endif
    ESP_LOGI(kTag, "OTA authorized by ML-DSA-87");
    return __real_esp_ota_set_boot_partition(partition);
}
#endif

#if CONFIG_CN105_SIGNED_WEB_OTA
namespace app::ota_pq {
esp_err_t begin_web_image(const esp_partition_t *partition, esp_ota_handle_t *handle) {
    if (!recovery::can_stage(partition)) return ESP_ERR_INVALID_STATE;
#ifdef CN105_GITHUB_OTA
    return esp_ota_begin(partition, OTA_WITH_SEQUENTIAL_WRITES, handle);
#else
    return __real_esp_ota_begin(partition, OTA_WITH_SEQUENTIAL_WRITES, handle);
#endif
}

esp_err_t select_web_image(const esp_partition_t *partition) {
    if (!recovery::can_stage(partition)) return ESP_ERR_INVALID_STATE;
#ifdef CN105_GITHUB_OTA
    return esp_ota_set_boot_partition(partition);
#else
    return __real_esp_ota_set_boot_partition(partition);
#endif
}
}
#endif
