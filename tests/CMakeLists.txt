add_executable(cppmqtt_tests
    test_relay.cpp
    test_mqtt.cpp
    test_mock.cpp
    test_fusa.cpp
    test_cyber.cpp
    test_v3.cpp
    test_cli.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/cli/convert.cpp
)

target_link_libraries(cppmqtt_tests
    PRIVATE
        cppmqtt_lib
        Catch2::Catch2WithMain
        nlohmann_json::nlohmann_json
)

target_include_directories(cppmqtt_tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
)

include(CTest)
include(Catch)
catch_discover_tests(cppmqtt_tests)

# ── Live third-party Mosquitto broker interop tests (CPPMQTT_INTEROP_TESTS) ──
#
# Separate binary, built only when explicitly requested — see
# CMakeLists.txt's CPPMQTT_INTEROP_TESTS option and
# test_mosquitto_interop.cpp's module doc comment.
if(CPPMQTT_INTEROP_TESTS)
    add_executable(cppmqtt_mosquitto_interop_tests
        test_mosquitto_interop.cpp
    )

    target_link_libraries(cppmqtt_mosquitto_interop_tests
        PRIVATE
            cppmqtt_lib
            Catch2::Catch2WithMain
    )

    target_include_directories(cppmqtt_mosquitto_interop_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/../include
            ${CMAKE_CURRENT_SOURCE_DIR}/../src
    )

    # SKIP_RETURN_CODE 4: Catch2's own exit code when every test case in a
    # run was skipped via SKIP() (see catch_session.cpp) — without this,
    # ctest treats that non-zero exit as a hard failure instead of "Not
    # Run", even though test_mosquitto_interop.cpp's SKIP()s (no
    # MQTT_BROKER, no broker reachable, no mosquitto CLI on PATH) are
    # deliberately not failures.
    catch_discover_tests(cppmqtt_mosquitto_interop_tests
        PROPERTIES SKIP_RETURN_CODE 4
    )
endif()
