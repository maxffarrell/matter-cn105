cmake_minimum_required(VERSION 3.16)

if(DEFINED ENV{IDF_PATH} AND NOT MATTER_CN105_HOST_BUILD)
    # Resolve defaults on every configure. Cached defaults survive a package version bump.
    if(NOT DEFINED PROJECT_VER AND NOT DEFINED PROJECT_VER_NUMBER)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/package.json" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/ota-release.py")
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/ota-release.py" --print-build-version
            OUTPUT_VARIABLE release_version OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE version_status)
        if(NOT version_status EQUAL 0)
            message(FATAL_ERROR "Could not read the firmware version from package.json")
        endif()
        list(GET release_version 0 PROJECT_VER)
        list(GET release_version 1 PROJECT_VER_NUMBER)
    elseif(NOT DEFINED PROJECT_VER OR NOT DEFINED PROJECT_VER_NUMBER)
        message(FATAL_ERROR "Override PROJECT_VER and PROJECT_VER_NUMBER together")
    endif()
    # Export the effective pair for the offline signer without pinning the next build.
    set(CN105_BUILD_VERSION "${PROJECT_VER}" CACHE INTERNAL "Firmware version label")
    set(CN105_BUILD_NUMBER "${PROJECT_VER_NUMBER}" CACHE INTERNAL "Matter software version")
    set(MATTER_CN105_OTA_PQ_PUBLIC_KEY "" CACHE FILEPATH "Raw ML-DSA-87 OTA verification key")
    set(MATTER_CN105_GITHUB_OTA_REPO "" CACHE STRING "Public GitHub owner/repo for direct OTA")
    set(MATTER_CN105_GITHUB_OTA_PROFILE "" CACHE STRING "Firmware profile for direct OTA")
    include($ENV{IDF_PATH}/tools/cmake/project.cmake)
    project(matter_cn105)

    set(MATTER_CN105_MANUFACTURER "" CACHE STRING "Matter Basic Information manufacturer")
    set(MATTER_CN105_MODEL "" CACHE STRING "Matter Basic Information model")
    idf_component_get_property(matter_component espressif__esp_matter COMPONENT_LIB)
    if(MATTER_CN105_MANUFACTURER)
        target_compile_definitions(${matter_component} PRIVATE
            CHIP_DEVICE_CONFIG_DEVICE_VENDOR_NAME="${MATTER_CN105_MANUFACTURER}")
    endif()
    if(MATTER_CN105_MODEL)
        target_compile_definitions(${matter_component} PRIVATE
            CHIP_DEVICE_CONFIG_DEVICE_PRODUCT_NAME="${MATTER_CN105_MODEL}")
    endif()
    idf_build_set_property(CXX_COMPILE_OPTIONS "-std=gnu++17;-Os;-DCHIP_HAVE_CONFIG_H" APPEND)
    idf_build_set_property(C_COMPILE_OPTIONS "-Os" APPEND)

    set(MATTER_CN105_DEVICE_NAME "" CACHE STRING "Device name for Matter, the dashboard and .local")
    set(MATTER_CN105_NODE_LABEL "" CACHE STRING "Legacy alias for the device name")
    set(MATTER_CN105_SETUP_FILE "" CACHE FILEPATH "Private Matter commissioning parameters")
    set(device_name "${MATTER_CN105_DEVICE_NAME}")
    if(NOT device_name)
        set(device_name "${MATTER_CN105_NODE_LABEL}")
    endif()
    if(device_name)
        string(LENGTH "${device_name}" device_name_length)
        if(device_name_length GREATER 32)
            message(FATAL_ERROR "The device name must fit in 32 bytes")
        endif()
        if(MATTER_CN105_DEVICE_NAME AND NOT device_name MATCHES "^[A-Za-z0-9][A-Za-z0-9 _'-]*$")
            message(FATAL_ERROR "Use letters, numbers, spaces, apostrophes, hyphens or underscores in the device name")
        endif()
        idf_component_get_property(app_component main COMPONENT_LIB)
        target_compile_definitions(${app_component} PRIVATE CN105_DEVICE_NAME="${device_name}")
    endif()
    if(MATTER_CN105_SETUP_FILE)
        include("${MATTER_CN105_SETUP_FILE}")
        target_compile_definitions(${matter_component} PRIVATE
            CHIP_DEVICE_CONFIG_USE_TEST_SETUP_PIN_CODE=${CN105_SETUP_PIN}
            CHIP_DEVICE_CONFIG_USE_TEST_SETUP_DISCRIMINATOR=${CN105_SETUP_DISCRIMINATOR}
            CHIP_DEVICE_CONFIG_USE_TEST_SPAKE2P_SALT="${CN105_SETUP_SALT}"
            CHIP_DEVICE_CONFIG_USE_TEST_SPAKE2P_VERIFIER="${CN105_SETUP_VERIFIER}")
    endif()

    if(CONFIG_ENABLE_OTA_REQUESTOR AND NOT MATTER_CN105_OTA_PQ_PUBLIC_KEY)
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
