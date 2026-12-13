if(CONFIG_CN105_STATUS_WEB)
    set(status_sources "status_web.cpp")
    set(status_assets "status.html")
endif()

if(MATTER_CN105_GITHUB_OTA_REPO OR MATTER_CN105_GITHUB_OTA_PROFILE)
    if(NOT MATTER_CN105_OTA_PQ_PUBLIC_KEY OR
       NOT MATTER_CN105_GITHUB_OTA_REPO MATCHES "^[A-Za-z0-9_-]+/[A-Za-z0-9_.-]+$" OR
       NOT MATTER_CN105_GITHUB_OTA_PROFILE MATCHES "^[a-z0-9][a-z0-9_-]*$")
        message(FATAL_ERROR "Direct OTA requires a PQ key, a public owner/repo and a lowercase firmware profile")
    endif()
    string(LENGTH "${MATTER_CN105_GITHUB_OTA_PROFILE}" github_profile_length)
    if(github_profile_length GREATER 64)
        message(FATAL_ERROR "The direct OTA profile must fit in 64 bytes")
    endif()
    set(github_requires esp_http_client esp_netif)
endif()

if(MATTER_CN105_OTA_PQ_PUBLIC_KEY)
    set(ota_requires bootloader_support mbedtls)
endif()
if(CONFIG_CN105_SIGNED_WEB_OTA)
    if(NOT MATTER_CN105_OTA_PQ_PUBLIC_KEY OR CONFIG_CN105_UART_RX_PIN LESS 0 OR CONFIG_CN105_UART_TX_PIN LESS 0)
        message(FATAL_ERROR "Signed web OTA requires an enrolled ML-DSA-87 public key and configured CN105 UART")
    endif()
    list(APPEND status_sources "ota_web.cpp")
endif()

idf_component_register(
    SRCS "ota_recovery.cpp" "app_main.cpp" "app_matter.cpp" "matter_energy.cpp" "cn105_uart.cpp" "device_name.cpp" ${status_sources}
    INCLUDE_DIRS "."
    EMBED_TXTFILES ${status_assets}
    REQUIRES cn105_core nvs_flash esp_driver_uart esp_timer
    PRIV_REQUIRES bootloader_support esp_netif app_update esp_http_server espressif__mdns ${ota_requires} ${github_requires}
)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")

if(MATTER_CN105_OTA_PQ_PUBLIC_KEY)
    include(ota_pq.cmake)
endif()

if(github_requires)
    target_sources(${COMPONENT_LIB} PRIVATE ota_github.cpp)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE CN105_GITHUB_OTA
        CN105_GITHUB_OTA_REPO="${MATTER_CN105_GITHUB_OTA_REPO}"
        CN105_GITHUB_OTA_PROFILE="${MATTER_CN105_GITHUB_OTA_PROFILE}")
endif()
