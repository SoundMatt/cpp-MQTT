add_executable(cppmqtt_tests
    test_relay.cpp
    test_mqtt.cpp
    test_mock.cpp
    test_fusa.cpp
    test_cyber.cpp
    test_v3.cpp
)

target_link_libraries(cppmqtt_tests
    PRIVATE
        cppmqtt_lib
        Catch2::Catch2WithMain
)

target_include_directories(cppmqtt_tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
)

include(CTest)
include(Catch)
catch_discover_tests(cppmqtt_tests)
