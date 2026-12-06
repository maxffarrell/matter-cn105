add_executable(cn105_tests cn105_tests.cpp)
target_link_libraries(cn105_tests PRIVATE cn105_core)
target_compile_options(cn105_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME cn105_tests COMMAND cn105_tests)
