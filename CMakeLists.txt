cmake_minimum_required(VERSION 3.16)

if(DEFINED ENV{IDF_PATH} AND NOT MATTER_CN105_HOST_BUILD)
    set(PROJECT_VER "0.1.0" CACHE STRING "Matter software version label")
    set(PROJECT_VER_NUMBER 1 CACHE STRING "Matter software version number")
    include($ENV{IDF_PATH}/tools/cmake/project.cmake)
    project(matter_cn105)
    idf_build_set_property(CXX_COMPILE_OPTIONS "-std=gnu++17;-Os;-DCHIP_HAVE_CONFIG_H" APPEND)
    idf_build_set_property(C_COMPILE_OPTIONS "-Os" APPEND)

    if(CONFIG_ENABLE_OTA_REQUESTOR)
        idf_build_get_property(ota_python PYTHON)
        idf_component_get_property(matter_dir espressif__esp_matter COMPONENT_DIR)
        if(CONFIG_APP_PROJECT_VER_FROM_CONFIG)
            set(ota_version "${CONFIG_APP_PROJECT_VER}")
            set(ota_version_number "${CONFIG_DEVICE_SOFTWARE_VERSION_NUMBER}")
        else()
            set(ota_version "${PROJECT_VER}")
            set(ota_version_number "${PROJECT_VER_NUMBER}")
        endif()
        set(ota_tool "${matter_dir}/connectedhomeip/connectedhomeip/src/app/ota_image_tool.py")
        add_custom_target(matter_ota
            COMMAND "${ota_python}" "${ota_tool}" create
                -v "${CONFIG_DEVICE_VENDOR_ID}" -p "${CONFIG_DEVICE_PRODUCT_ID}"
                -vn "${ota_version_number}" -vs "${ota_version}" -da sha256
                "${CMAKE_BINARY_DIR}/matter_cn105.bin" "${CMAKE_BINARY_DIR}/matter_cn105.ota"
            DEPENDS gen_project_binary
            VERBATIM
        )
    endif()
else()
    project(matter_cn105_host LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    enable_testing()
    add_subdirectory(components/cn105_core)
    add_subdirectory(test)
endif()
