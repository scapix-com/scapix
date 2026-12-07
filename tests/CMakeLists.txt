# Tests of SCAPIX_BRIDGE language bridge: tests/${SCAPIX_BRIDGE}/

file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${SCAPIX_BRIDGE}/*")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${sources})

add_executable(scapix_tests ${sources})

# Catch2 is built with this standard: std::string_view support must match the tests.
set(CMAKE_CXX_STANDARD 20)

find_package(Catch2 REQUIRED)
target_link_libraries(scapix_tests PRIVATE scapix Catch2::Catch2WithMain)

if(SCAPIX_BRIDGE STREQUAL "objc")
    target_link_libraries(scapix_tests PRIVATE "-framework Foundation")
endif()

# JavaScript tests run in Node.js (CMAKE_CROSSCOMPILING_EMULATOR from Emscripten toolchain).

add_test(NAME scapix_tests COMMAND scapix_tests)

# Deadlocks fail tests by timeout.
set_tests_properties(scapix_tests PROPERTIES TIMEOUT 120)
