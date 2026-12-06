if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/protocol.cpp" "src/session.cpp"
        INCLUDE_DIRS "include"
    )
    target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
else()
    add_library(cn105_core
        src/protocol.cpp
        src/session.cpp
    )
    target_include_directories(cn105_core PUBLIC include)
    target_compile_options(cn105_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(ESP_PLATFORM)
    set(cn105_core_target ${COMPONENT_LIB})
else()
    set(cn105_core_target cn105_core)
endif()

target_include_directories(${cn105_core_target} SYSTEM PUBLIC vendor/MitsubishiCN105ESPHome)
