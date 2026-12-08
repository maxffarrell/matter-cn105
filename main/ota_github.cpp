#include "ota_github.hpp"

#include "ota_pq.hpp"
#include "ota_pq_public_key.hpp"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_image_format.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>
#include <platform/ConfigurationManager.h>
#include <platform/PlatformManager.h>
#include <sdkconfig.h>

#include <algorithm>
#include <cstring>
#include <strings.h>
#include <ctime>
#include <memory>
#include <new>
#include <type_traits>

namespace app {
namespace {
constexpr char kTag[] = "ota_github";
constexpr char kProfile[] = CN105_GITHUB_OTA_PROFILE;
#define CN105_GITHUB_OTA_ASSET(ext) "https://github.com/" CN105_GITHUB_OTA_REPO \
    "/releases/latest/download/" CN105_GITHUB_OTA_PROFILE ext
constexpr int kMaxRedirects = 4;
constexpr int64_t kDownloadTimeoutUs = 180LL * 1000 * 1000;
constexpr uint32_t kIntervalMs = 6 * 60 * 60 * 1000;
constexpr uint32_t kJitterMs = 30 * 60 * 1000;
constexpr time_t kMinimumTime = 1735689600; // 2025-01-01 UTC
using Http = std::unique_ptr<std::remove_pointer_t<esp_http_client_handle_t>,
                             decltype(&esp_http_client_cleanup)>;

struct Redirect {
    char url[4096]{};
};

esp_err_t capture_redirect(esp_http_client_event_t *event) {
    if (!event->user_data || event->event_id != HTTP_EVENT_ON_HEADER || strcasecmp(event->header_key, "Location") != 0) {
        return ESP_OK;
    }
    auto &redirect = *static_cast<Redirect *>(event->user_data);
    const size_t length = std::strlen(event->header_value);
    if (length >= sizeof(redirect.url)) return ESP_ERR_INVALID_SIZE;
    std::memcpy(redirect.url, event->header_value, length + 1);
    return ESP_OK;
}

bool allowed_redirect(std::string_view url) {
    return url.rfind("https://github.com/", 0) == 0 ||
           url.rfind("https://release-assets.githubusercontent.com/", 0) == 0 ||
           url.rfind("https://objects.githubusercontent.com/", 0) == 0;
}

Http fetch(const char *asset, size_t size) {
    // ESP-IDF keeps the handler and user_data until cleanup. The returned client has no handler.
    auto redirect = std::unique_ptr<Redirect>(new (std::nothrow) Redirect);
    if (!redirect) return {nullptr, esp_http_client_cleanup};

    esp_http_client_config_t config{};
    config.url = asset;
    config.event_handler = capture_redirect;
    config.user_data = redirect.get();
    config.timeout_ms = 5000;
    // A GitHub CDN redirect includes a signed query that exceeds the default TX buffer.
    // Leave room for the full bounded redirect URL, HTTP method, and protocol suffix.
    config.buffer_size_tx = sizeof(redirect->url) + 32;
    config.disable_auto_redirect = true;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    Http client(esp_http_client_init(&config), esp_http_client_cleanup);
    if (!client) return client;

    for (int i = 0; i <= kMaxRedirects; ++i) {
        redirect->url[0] = '\0';
        if (esp_http_client_open(client.get(), 0) != ESP_OK) break;
        const auto length = esp_http_client_fetch_headers(client.get());
        const int status = esp_http_client_get_status_code(client.get());
        if (status == 200 && length == static_cast<int64_t>(size) &&
            esp_http_client_set_user_data(client.get(), nullptr) == ESP_OK) return client;
        if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) break;
        if (!allowed_redirect(redirect->url)) break;
        if (esp_http_client_close(client.get()) != ESP_OK ||
            esp_http_client_set_url(client.get(), redirect->url) != ESP_OK) break;
    }
    ESP_LOGW(kTag, "GitHub release asset unavailable or wrong size");
    return {nullptr, esp_http_client_cleanup};
}

bool stage_image(esp_http_client_handle_t client, const ota_pq::Release &release,
                 const esp_partition_t *slot) {
    esp_ota_handle_t update;
    if (esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &update) != ESP_OK) return false;
    const int64_t deadline = esp_timer_get_time() + kDownloadTimeoutUs;
    char buffer[1024];
    size_t remaining = release.image_size;
    while (remaining != 0 && esp_timer_get_time() < deadline) {
        const int count = esp_http_client_read(client, buffer, std::min(remaining, sizeof(buffer)));
        if (count <= 0 || esp_ota_write(update, buffer, count) != ESP_OK) break;
        remaining -= count;
    }
    if (remaining != 0 || !esp_http_client_is_complete_data_received(client)) {
        esp_ota_abort(update);
        return false;
    }
    ota_pq::Digest digest;
    if (!ota_pq::read_digest(slot, release.image_size, digest) || digest != release.digest) {
        esp_ota_abort(update);
        ESP_LOGW(kTag, "GitHub OTA refused: staged image did not match its signed manifest");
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

void check_release(nvs_handle_t nvs) {
    uint32_t running_version;
    if (chip::DeviceLayer::ConfigurationMgr().GetSoftwareVersion(running_version) != CHIP_NO_ERROR) return;
    uint32_t attempted = 0;
    auto err = nvs_get_u32(nvs, "attempted", &attempted);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return;

    ota_pq::Release release{};
    {
        auto trailer = std::unique_ptr<ota_pq::Trailer>(new (std::nothrow) ota_pq::Trailer);
        if (!trailer) return;
        auto client = fetch(CN105_GITHUB_OTA_ASSET(".manifest"), trailer->size());
        if (!client || esp_http_client_read_response(client.get(),
                          reinterpret_cast<char *>(trailer->data()), trailer->size()) != static_cast<int>(trailer->size()) ||
            !esp_http_client_is_complete_data_received(client.get())) return;
        if (!ota_pq::verify_release(*trailer, ota_pq::kTrustedKey, CONFIG_DEVICE_VENDOR_ID,
                                    CONFIG_DEVICE_PRODUCT_ID, kProfile, release)) {
            ESP_LOGW(kTag, "GitHub OTA refused: manifest failed ML-DSA-87 authorization");
            return;
        }
    }
    if (release.version <= running_version || release.version <= attempted) return;

    ota_pq::UpdateSlotLock lock;
    if (!lock) return;
    const auto *slot = esp_ota_get_next_update_partition(nullptr);
    if (!slot || slot == esp_ota_get_running_partition() ||
        release.image_size == 0 || release.image_size > slot->size) return;
    {
        auto client = fetch(CN105_GITHUB_OTA_ASSET(".bin"), release.image_size);
        if (!client || !stage_image(client.get(), release, slot)) return;
    }

    // Suppress repeated boot attempts at the same version if the bootloader rolls it back.
    if (nvs_set_u32(nvs, "attempted", release.version) != ESP_OK || nvs_commit(nvs) != ESP_OK) return;
    err = esp_ota_set_boot_partition(slot);
    if (err != ESP_OK) {
        nvs_set_u32(nvs, "attempted", attempted);
        nvs_commit(nvs);
        ESP_LOGE(kTag, "Could not select verified boot slot: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(kTag, "GitHub OTA authorized by ML-DSA-87, restarting into version %lu",
             static_cast<unsigned long>(release.version));
    esp_restart();
}

void rollback_unconfirmed_boot(intptr_t) {
    // Run alongside Matter's boot confirmation on its event thread to serialize the two writes.
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) return;
    ESP_LOGE(kTag, "GitHub OTA boot never passed the Matter and CN105 health check, rolling back");
    const auto error = esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP_LOGE(kTag, "Rollback could not select the previous slot: %s", esp_err_to_name(error));
}

void update_task(void *) {
    nvs_handle_t nvs;
    if (nvs_open("cn105_gh_ota", NVS_READWRITE, &nvs) != ESP_OK) {
        ESP_LOGE(kTag, "Could not open update state");
        vTaskDelete(nullptr);
        return;
    }
    const esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("time.cloudflare.com");
    if (esp_netif_sntp_init(&sntp) != ESP_OK) ESP_LOGW(kTag, "Could not start network time sync");

    // Allow the network and the main Matter task to initialize before checking for an update.
    vTaskDelay(pdMS_TO_TICKS(60000));
    const int64_t boot_deadline = esp_timer_get_time() + 240LL * 1000 * 1000;
    while (true) {
        esp_ota_img_states_t state{};
        const auto state_error = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state);
        if (state_error == ESP_OK && state == ESP_OTA_IMG_NEW) {
            // An older bootloader can boot an application marked NEW without entering the rollback flow.
            ESP_LOGE(kTag, "Running bootloader did not enter rollback verification; direct OTA disabled");
            break;
        }
        if (state_error != ESP_OK && state_error != ESP_ERR_NOT_FOUND) {
            ESP_LOGE(kTag, "Could not determine the running slot state: %s", esp_err_to_name(state_error));
            break;
        }
        const bool pending = state_error == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
        if (pending && esp_timer_get_time() >= boot_deadline &&
            chip::DeviceLayer::PlatformMgr().ScheduleWork(rollback_unconfirmed_boot) != CHIP_NO_ERROR) {
            ESP_LOGE(kTag, "Could not schedule recovery for the unconfirmed GitHub OTA boot");
        }
        esp_netif_ip_info_t ip{};
        auto *wifi = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (pending || !wifi || esp_netif_get_ip_info(wifi, &ip) != ESP_OK ||
            !ip.ip.addr || time(nullptr) < kMinimumTime) {
            vTaskDelay(pdMS_TO_TICKS(30000));
            continue;
        }
        check_release(nvs);
        vTaskDelay(pdMS_TO_TICKS(kIntervalMs + esp_random() % kJitterMs));
    }
    nvs_close(nvs);
    vTaskDelete(nullptr);
}
}

esp_err_t github_ota_start() {
    return xTaskCreate(update_task, "github_ota", 8192, nullptr, tskIDLE_PRIORITY + 1, nullptr) == pdPASS
        ? ESP_OK : ESP_ERR_NO_MEM;
}
}
