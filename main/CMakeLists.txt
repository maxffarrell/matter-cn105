idf_component_register(
    SRCS "app_main.cpp" "app_matter.cpp" "cn105_uart.cpp"
    INCLUDE_DIRS "."
    REQUIRES cn105_core nvs_flash esp_driver_uart esp_timer
)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
