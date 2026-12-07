if(NOT CONFIG_ENABLE_OTA_REQUESTOR OR CONFIG_ENABLE_DELTA_OTA OR CONFIG_ENABLE_ENCRYPTED_OTA
   OR NOT IDF_TARGET STREQUAL "esp32c3")
    message(FATAL_ERROR "ML-DSA OTA requires the ESP32-C3 full-image Matter OTA Requestor")
endif()

file(SIZE "${MATTER_CN105_OTA_PQ_PUBLIC_KEY}" key_size)
if(NOT key_size EQUAL 2592)
    message(FATAL_ERROR "MATTER_CN105_OTA_PQ_PUBLIC_KEY must contain a 2592-byte raw ML-DSA-87 public key")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MATTER_CN105_OTA_PQ_PUBLIC_KEY}")
file(READ "${MATTER_CN105_OTA_PQ_PUBLIC_KEY}" key_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," key_bytes "${key_hex}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ota_pq_public_key.hpp" CONTENT
[=[
#pragma once
#include "ota_pq_manifest.hpp"
namespace app::ota_pq {
inline constexpr PublicKey kTrustedKey = { @key_bytes@ };
}
]=] @ONLY)

include(FetchContent)
FetchContent_Declare(mldsa_native
    URL https://codeload.github.com/pq-code-package/mldsa-native/tar.gz/c9999d77599a9f0f0281ad745ad59a83f177b22c
    URL_HASH SHA256=188ab60e397777464eea17f718be9474f6c72c8f0902ca8b4c66ee94b15494f3
    SOURCE_SUBDIR mldsa)
FetchContent_MakeAvailable(mldsa_native)

target_sources(${COMPONENT_LIB} PRIVATE ota_pq.cpp ota_pq_manifest.cpp
    "${mldsa_native_SOURCE_DIR}/mldsa/mldsa_native.c")
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${mldsa_native_SOURCE_DIR}/mldsa")
target_compile_definitions(${COMPONENT_LIB} PRIVATE MLD_CONFIG_FILE="ota_pq_mldsa_config.h")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_ota_set_boot_partition")
