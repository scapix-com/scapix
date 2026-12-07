# Tests of SCAPIX_BRIDGE language bridge: tests/${SCAPIX_BRIDGE}/

file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${SCAPIX_BRIDGE}/*")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${sources})

if(SCAPIX_BRIDGE STREQUAL "js")
    # Catch2 (built in this directory scope) needs exceptions: Emscripten doesn't catch them by default.
    add_compile_options(-fwasm-exceptions)
    add_link_options(-fwasm-exceptions)
endif()

add_executable(scapix_tests ${sources})

# Catch2 is built with this standard: std::string_view support must match the tests.
set(CMAKE_CXX_STANDARD 20)

find_package(Catch2 REQUIRED)
target_link_libraries(scapix_tests PRIVATE scapix Catch2::Catch2WithMain)

if(SCAPIX_BRIDGE STREQUAL "objc")
    target_link_libraries(scapix_tests PRIVATE "-framework Foundation")
elseif(SCAPIX_BRIDGE STREQUAL "js")
    # Runs in Node.js (CMAKE_CROSSCOMPILING_EMULATOR from Emscripten toolchain).
    target_link_options(scapix_tests PRIVATE -lembind)
endif()

add_test(NAME scapix_tests COMMAND scapix_tests)

# Deadlocks fail tests by timeout.
set_tests_properties(scapix_tests PROPERTIES TIMEOUT 120)
