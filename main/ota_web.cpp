#include "ota_pq.hpp"
#include "ota_pq_public_key.hpp"

#include <esp_http_server.h>
#include <esp_image_format.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <platform/ConfigurationManager.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

namespace app {
namespace {
constexpr char kProfile[] = CONFIG_IDF_TARGET "-web";
constexpr int64_t kUploadTimeoutUs = 90LL * 1000 * 1000;

esp_err_t reject(httpd_req_t *request, const char *status, const char *message) {
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "text/plain");
    httpd_resp_sendstr(request, message);
    return ESP_FAIL; // Close requests that may still have an unread body.
}

bool receive(httpd_req_t *request, char *data, size_t size, int64_t deadline) {
    while (size && esp_timer_get_time() < deadline) {
        const int count = httpd_req_recv(request, data, size);
        if (count <= 0) return false;
        data += count;
        size -= count;
    }
    return size == 0;
}

bool write_image(httpd_req_t *request, const esp_partition_t *slot, const ota_pq::Release &release,
                 int64_t deadline) {
    esp_ota_handle_t update;
    if (ota_pq::begin_web_image(slot, &update) != ESP_OK) return false;
    char buffer[1024];
    for (size_t remaining = release.image_size; remaining;) {
        const auto bytes = std::min(remaining, sizeof(buffer));
        if (!receive(request, buffer, bytes, deadline) || esp_ota_write(update, buffer, bytes) != ESP_OK) {
            esp_ota_abort(update);
            return false;
        }
        remaining -= bytes;
    }
    ota_pq::Digest digest;
    if (!ota_pq::read_digest(slot, release.image_size, digest) || digest != release.digest) {
        esp_ota_abort(update);
        return false;
    }
    if (esp_ota_end(update) != ESP_OK) return false;
    esp_partition_pos_t position{};
    position.offset = slot->address;
    position.size = slot->size;
    esp_image_metadata_t image{};
    return esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &image) == ESP_OK &&
           image.image_len == release.image_size;
}
}

esp_err_t upload_signed_firmware(httpd_req_t *request) {
    char type[32]{};
    if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
        std::strcmp(type, "application/octet-stream") != 0) {
        return reject(request, "415 Unsupported Media Type", "Use application/octet-stream.");
    }
    const auto *running = esp_ota_get_running_partition();
    const auto *slot = esp_ota_get_next_update_partition(running);
    esp_ota_img_states_t state{};
    if (!slot || slot == running || esp_ota_get_boot_partition() != running ||
        esp_ota_get_state_partition(running, &state) != ESP_OK || state != ESP_OTA_IMG_VALID) {
        return reject(request, "409 Conflict", "The running slot must be confirmed before updating.");
    }
    if (request->content_len <= sizeof(ota_pq::Trailer) ||
        request->content_len - sizeof(ota_pq::Trailer) > slot->size) {
        return reject(request, "413 Content Too Large", "The package does not fit the OTA slot.");
    }
    const int64_t deadline = esp_timer_get_time() + kUploadTimeoutUs;
    auto trailer = std::unique_ptr<ota_pq::Trailer>(new (std::nothrow) ota_pq::Trailer);
    if (!trailer) return reject(request, "503 Service Unavailable", "Insufficient memory.");
    if (!receive(request, reinterpret_cast<char *>(trailer->data()), trailer->size(), deadline)) {
        return reject(request, "400 Bad Request", "Manifest upload incomplete.");
    }
    ota_pq::Release release{};
    uint32_t version;
    if (!ota_pq::verify_release(*trailer, ota_pq::kTrustedKey, CONFIG_DEVICE_VENDOR_ID, CONFIG_DEVICE_PRODUCT_ID,
                                kProfile, release) ||
        chip::DeviceLayer::ConfigurationMgr().GetSoftwareVersion(version) != CHIP_NO_ERROR ||
        release.version <= version || release.image_size != request->content_len - trailer->size()) {
        return reject(request, "403 Forbidden", "Firmware signature, identity, version, or size did not verify.");
    }
    trailer.reset();
    // Only an authenticated release can contend with automatic OTA.
    ota_pq::UpdateSlotLock lock;
    if (!lock) return reject(request, "409 Conflict", "An update is in progress.");

    // begin_web_image rechecks slot eligibility under the lock.
    if (!write_image(request, slot, release, deadline)) {
        return reject(request, "422 Unprocessable Content", "Firmware upload or image verification failed.");
    }
    if (ota_pq::select_web_image(slot) != ESP_OK) {
        return reject(request, "500 Internal Server Error", "Could not select the verified slot.");
    }
    httpd_resp_sendstr(request, "Signed firmware accepted. Restarting.");
    vTaskDelay(pdMS_TO_TICKS(150));
    esp_restart();
    return ESP_OK;
}
}
