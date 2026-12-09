#include "device_name.hpp"

#include <esp_log.h>
#include <esp_mac.h>
#include <mdns.h>
#include <nvs.h>
#include <sdkconfig.h>

#include <cstdio>
#include <cstring>

namespace app {
namespace {
constexpr char kTag[] = "device_name";
char name[kDeviceNameCapacity] = "CN105 Controller";
}

void device_name_init() {
    nvs_handle_t nvs;
#ifdef CN105_DEVICE_NAME
    static_assert(sizeof(CN105_DEVICE_NAME) <= kDeviceNameCapacity);
    std::strcpy(name, CN105_DEVICE_NAME);
    auto result = nvs_open("cn105_identity", NVS_READWRITE, &nvs);
    if (result == ESP_OK) {
        result = nvs_set_str(nvs, "name", name);
        if (result == ESP_OK) result = nvs_commit(nvs);
        nvs_close(nvs);
    }
    if (result != ESP_OK) ESP_LOGW(kTag, "Could not persist the configured name: %s", esp_err_to_name(result));
#else
    if (nvs_open("cn105_identity", NVS_READONLY, &nvs) == ESP_OK) {
        size_t size = sizeof(name);
        const auto result = nvs_get_str(nvs, "name", name, &size);
        nvs_close(nvs);
        if (result == ESP_OK && name[0]) return;
    }

    uint8_t mac[6]{};
    if (esp_read_mac(mac, ESP_MAC_BASE) == ESP_OK) {
        std::snprintf(name, sizeof(name), "CN105 Controller %02X%02X%02X",
                      unsigned(mac[3]), unsigned(mac[4]), unsigned(mac[5]));
    }
#endif
}

const char *device_name() { return name; }

void device_name_advertise() {
#if CONFIG_CN105_LOCAL_HOSTNAME
    static bool advertised = false;
    if (advertised) return;

    // Wait for Matter's DNS-SD listener before sharing its multicast port.
    char hostname[kDeviceNameCapacity]{};
    size_t length = 0;
    bool pending_separator = false;
    for (const char *p = name; *p; ++p) {
        char ch = *p;
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            if (pending_separator) hostname[length++] = '-';
            hostname[length++] = ch;
            pending_separator = false;
        } else if (ch != '\'') {
            pending_separator = length > 0;
        }
    }
    if (!length) return;
    auto error = mdns_init();
    if (error == ESP_OK) error = mdns_hostname_set(hostname);
#if CONFIG_CN105_STATUS_WEB
    if (error == ESP_OK) error = mdns_service_add(name, "_http", "_tcp", 80, nullptr, 0);
#endif
    if (error == ESP_OK) {
        advertised = true;
        ESP_LOGI(kTag, "Device hostname is %s.local", hostname);
    } else {
        ESP_LOGW(kTag, "Could not announce the device name: %s", esp_err_to_name(error));
    }
#endif
}
}
