if(ESP_PLATFORM)
    idf_component_register(
        SRCS "src/protocol.cpp" "src/session.cpp"
        INCLUDE_DIRS "include"
        REQUIRES cn105
    )
    target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
    target_include_directories(${COMPONENT_LIB} SYSTEM PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../cn105")
else()
    add_library(cn105_core
        src/protocol.cpp
        src/session.cpp
    )
    target_include_directories(cn105_core PUBLIC include)
    target_link_libraries(cn105_core PUBLIC cn105_protocol)
    target_compile_options(cn105_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
