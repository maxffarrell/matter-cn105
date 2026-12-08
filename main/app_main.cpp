#include "app_matter.hpp"
#include "cn105_uart.hpp"
#include "device_name.hpp"
#ifdef CN105_GITHUB_OTA
#include "ota_github.hpp"
#endif
#if CONFIG_CN105_STATUS_WEB
#include "status_web.hpp"
#endif

#include <esp_err.h>
#include <esp_log.h>
#include <nvs_flash.h>
#include <sdkconfig.h>

namespace {
constexpr const char *kTag = "matter_cn105";
constexpr int kRxPin = CONFIG_CN105_UART_RX_PIN;
constexpr int kTxPin = CONFIG_CN105_UART_TX_PIN;
constexpr bool kUartConfigured = kRxPin >= 0 && kTxPin >= 0;
static_assert((kRxPin < 0) == (kTxPin < 0), "Set both CN105 UART pins or leave both unset");
static_assert(!kUartConfigured || kRxPin != kTxPin, "CN105 UART requires distinct RX and TX pins");

#ifdef CONFIG_IDF_TARGET_ESP32C3
constexpr bool c3_flash_pin(int pin) {
    return pin >= 12 && pin <= 17;
}
static_assert(!c3_flash_pin(kRxPin) && !c3_flash_pin(kTxPin), "ESP32-C3 GPIO12–17 are reserved for flash");
#endif
}

extern "C" void app_main() {
    esp_err_t error = nvs_flash_init();
    if (error == ESP_ERR_NVS_NO_FREE_PAGES || error == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        error = nvs_flash_init();
    }
    ESP_ERROR_CHECK(error);
    app::device_name_init();
    ESP_ERROR_CHECK(app::matter_init());
    app::device_name_advertise();
#if CONFIG_CN105_STATUS_WEB
    error = app::status_web_start();
    if (error != ESP_OK) ESP_LOGW(kTag, "Status dashboard unavailable: %s", esp_err_to_name(error));
#endif
#ifdef CN105_GITHUB_OTA
    error = app::github_ota_start();
    if (error != ESP_OK) ESP_LOGW(kTag, "GitHub OTA unavailable: %s", esp_err_to_name(error));
#endif
    if (!kUartConfigured) {
        ESP_LOGI(kTag, "CN105 UART disabled. Configure the adapter GPIOs to enable heat pump control.");
        return;
    }
    if (!app::cn105_uart_start(app::matter_publish)) {
        ESP_LOGE(kTag, "CN105 UART task failed to start");
        abort();
    }
}
