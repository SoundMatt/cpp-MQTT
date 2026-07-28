cmake_minimum_required(VERSION 3.21)

project(cppmqtt
    VERSION 0.5.0
    DESCRIPTION "C++ MQTT client library — RELAY-conformant"
    HOMEPAGE_URL "https://github.com/SoundMatt/cpp-MQTT"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Strict warnings
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(
        -Wall -Wextra -Wpedantic
        -Wshadow -Wnon-virtual-dtor
        -Wold-style-cast -Wcast-align
        -Wunused -Woverloaded-virtual
        -Wno-unused-parameter
    )
endif()
if(MSVC)
    add_compile_options(
        /W4
        /wd4100   # unreferenced formal parameter
        /wd4996   # deprecated CRT functions
    )
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(cmake/FetchDeps.cmake)

# ── Library ───────────────────────────────────────────────────────────────────

add_library(cppmqtt_lib STATIC
    src/relay.cpp
    src/mqtt.cpp
    src/mock/broker.cpp
    src/v3/packet.cpp
    src/v3/client.cpp
)

target_include_directories(cppmqtt_lib
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

find_package(Threads REQUIRED)
target_link_libraries(cppmqtt_lib PUBLIC Threads::Threads)

if(WIN32)
    target_link_libraries(cppmqtt_lib PUBLIC ws2_32)
endif()

# ── Tests ─────────────────────────────────────────────────────────────────────

# Off by default: gates tests/test_mosquitto_interop.cpp, which compiles
# into a separate cppmqtt_mosquitto_interop_tests binary that spawns the
# real Mosquitto `mosquitto_pub`/`mosquitto_sub` CLI tools as an independent
# third-party oracle against a real broker named by $MQTT_BROKER. Declared
# before add_subdirectory(tests) below so tests/CMakeLists.txt sees it. See
# tests/test_mosquitto_interop.cpp's module doc comment and
# .github/workflows/ci.yml's `mqtt-interop` job.
option(CPPMQTT_INTEROP_TESTS
    "Build live third-party MQTT broker interop tests (requires mosquitto-clients CLI + a reachable broker at $MQTT_BROKER)"
    OFF)

option(CPPMQTT_BUILD_TESTS "Build tests" ON)
if(CPPMQTT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ── CLI binary ────────────────────────────────────────────────────────────────

option(CPPMQTT_BUILD_CLI "Build cpp-mqtt RELAY-conformant CLI binary" ON)
if(CPPMQTT_BUILD_CLI)
    add_executable(cpp-mqtt
        src/cli/main.cpp
        src/cli/convert.cpp
        src/cli/stream.cpp
    )
    target_compile_definitions(cpp-mqtt PRIVATE
        CPPMQTT_VERSION="${PROJECT_VERSION}"
    )
    target_include_directories(cpp-mqtt PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(cpp-mqtt PRIVATE
        cppmqtt_lib
        nlohmann_json::nlohmann_json
    )
    install(TARGETS cpp-mqtt DESTINATION bin)
endif()

message(STATUS "cpp-MQTT v${PROJECT_VERSION} — C++${CMAKE_CXX_STANDARD} / ${CMAKE_BUILD_TYPE}")
message(STATUS "  Compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
