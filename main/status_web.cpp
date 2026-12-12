#include "status_web.hpp"

#include "device_name.hpp"
#include "ota_recovery.hpp"

#include <esp_http_server.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

#include <array>
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <type_traits>

extern const char dashboard_html[] asm("_binary_status_html_start");

namespace app {
#if CONFIG_CN105_SIGNED_WEB_OTA
esp_err_t upload_signed_firmware(httpd_req_t *request);
#endif
namespace {
struct Snapshot {
    cn105::State state;
    int64_t timestamp_us = 0;
};

Snapshot latest;
portMUX_TYPE snapshot_lock = portMUX_INITIALIZER_UNLOCKED;

struct JsonNumber {
    std::array<char, 24> buffer{};
    const char *get() const { return buffer[0] ? buffer.data() : "null"; }
};

template <class T>
JsonNumber number(const std::optional<T> &value) {
    JsonNumber result;
    if (!value) return result;
    if constexpr (std::is_same_v<T, float>) {
        if (std::isfinite(*value)) {
            std::snprintf(result.buffer.data(), result.buffer.size(), "%ld", std::lround(*value * 100));
        }
    } else {
        std::snprintf(result.buffer.data(), result.buffer.size(), "%" PRIu64, static_cast<uint64_t>(*value));
    }
    return result;
}

esp_err_t serve_dashboard(httpd_req_t *request) {
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    // Escape the configured name once per page, then stream the unchanged HTML segments.
    constexpr char token[] = "{{DEVICE_NAME}}";
    char escaped[(kDeviceNameCapacity - 1) * 5 + 1]{};
    char *out = escaped;
    for (const char *p = device_name(); *p; ++p) {
        const char *entity = *p == '&' ? "&amp;" : *p == '<' ? "&lt;" : *p == '>' ? "&gt;" : nullptr;
        if (entity) {
            std::strcpy(out, entity);
            out += std::strlen(entity);
        } else {
            *out++ = *p;
        }
    }
    const char *chunk = dashboard_html;
    while (const char *match = std::strstr(chunk, token)) {
        if (httpd_resp_send_chunk(request, chunk, match - chunk) != ESP_OK ||
            httpd_resp_sendstr_chunk(request, escaped) != ESP_OK) return ESP_FAIL;
        chunk = match + sizeof(token) - 1;
    }
    if (httpd_resp_sendstr_chunk(request, chunk) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(request, nullptr, 0);
}

#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
esp_err_t serve_recovery(httpd_req_t *request) {
    const auto *running = esp_ota_get_running_partition();
    const auto *other = esp_ota_get_next_update_partition(running);
    if (!running || !other) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Missing slot");
    esp_ota_img_states_t state{};
    const bool confirmed = esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_VALID;
    char body[256];
    std::snprintf(body, sizeof(body),
        "{\"running_offset\":%" PRIu32 ",\"other_offset\":%" PRIu32 ",\"other_size\":%" PRIu32
        ",\"confirmed\":%s,\"pending\":%s,\"fallback_verified\":%s}",
        running->address, other->address, other->size, confirmed ? "true" : "false",
        recovery::pending() ? "true" : "false", recovery::verified_fallback() ? "true" : "false");
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_sendstr(request, body);
}
#endif

esp_err_t serve_state(httpd_req_t *request) {
    portENTER_CRITICAL(&snapshot_lock);
    const auto snapshot = latest;
    portEXIT_CRITICAL(&snapshot_lock);

    const auto age = snapshot.timestamp_us
        ? std::optional<uint64_t>((esp_timer_get_time() - snapshot.timestamp_us) / 1000000)
        : std::nullopt;
    const auto &state = snapshot.state;
    char body[720];
    const int size = std::snprintf(
        body, sizeof(body),
        "{\"connected\":%s,\"age_s\":%s,\"power\":%s,\"mode\":%s,"
        "\"room_centi_c\":%s,\"target_centi_c\":%s,\"outside_centi_c\":%s,"
        "\"fan\":%s,\"vane\":%s,\"operating\":%s,\"compressor_hz\":%s,"
        "\"power_w\":%s,\"energy_wh\":%s,\"runtime_min\":%s,\"error_code\":%s,"
        "\"valid_frames\":%" PRIu32 ",\"checksum_errors\":%" PRIu32 ",\"timeouts\":%" PRIu32 "}",
        state.connected ? "true" : "false",
        number(age).get(), number(state.power).get(), number(state.mode).get(),
        number(state.room_temperature_c).get(), number(state.target_temperature_c).get(),
        number(state.outside_temperature_c).get(), number(state.fan).get(),
        number(state.vane).get(),
        state.operating ? (*state.operating ? "true" : "false") : "null",
        number(state.compressor_frequency_hz).get(), number(state.input_power_w).get(),
        number(state.energy_wh).get(), number(state.runtime_minutes).get(), number(state.error_code).get(),
        state.valid_frames, state.checksum_errors, state.timeouts);
    if (size < 0 || static_cast<size_t>(size) >= sizeof(body)) {
        return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, "Status unavailable");
    }
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, body, size);
}
}  // namespace

void status_web_publish(const cn105::State &state) {
    const auto timestamp = esp_timer_get_time();
    portENTER_CRITICAL(&snapshot_lock);
    latest = {state, timestamp};
    portEXIT_CRITICAL(&snapshot_lock);
}

esp_err_t status_web_start() {
    auto config = httpd_config_t HTTPD_DEFAULT_CONFIG();
    config.max_open_sockets = 3;
    config.max_uri_handlers = 2;
#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    config.max_uri_handlers++;
#endif
    config.backlog_conn = 2;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 2;
    config.send_wait_timeout = 3;
#if CONFIG_CN105_SIGNED_WEB_OTA
    config.max_uri_handlers++;
    config.stack_size = 8192;
#endif

    httpd_handle_t server = nullptr;
    auto result = httpd_start(&server, &config);
    if (result != ESP_OK) return result;

    const httpd_uri_t page{.uri = "/", .method = HTTP_GET, .handler = serve_dashboard, .user_ctx = nullptr};
    const httpd_uri_t api{.uri = "/api/state", .method = HTTP_GET, .handler = serve_state, .user_ctx = nullptr};
    result = httpd_register_uri_handler(server, &page);
    if (result == ESP_OK) result = httpd_register_uri_handler(server, &api);
#if CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    const httpd_uri_t recovery_api{
        .uri = "/api/recovery", .method = HTTP_GET, .handler = serve_recovery, .user_ctx = nullptr,
    };
    if (result == ESP_OK) result = httpd_register_uri_handler(server, &recovery_api);
#endif
#if CONFIG_CN105_SIGNED_WEB_OTA
    const httpd_uri_t ota{
        .uri = "/api/ota", .method = HTTP_POST, .handler = upload_signed_firmware, .user_ctx = nullptr,
    };
    if (result == ESP_OK) result = httpd_register_uri_handler(server, &ota);
#endif
    if (result != ESP_OK) httpd_stop(server);
    return result;
}
}  // namespace app
