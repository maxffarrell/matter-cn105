if(CONFIG_CN105_STATUS_WEB)
    set(status_sources "status_web.cpp")
    set(status_assets "status.html")
endif()

idf_component_register(
    SRCS "app_main.cpp" "app_matter.cpp" "cn105_uart.cpp" ${status_sources}
    INCLUDE_DIRS "."
    EMBED_TXTFILES ${status_assets}
    REQUIRES cn105_core nvs_flash esp_driver_uart esp_timer
    PRIV_REQUIRES app_update esp_http_server
)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
