// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// fusa:test REQ-MQTT-061 REQ-MQTT-062 REQ-MQTT-063 REQ-MQTT-065

#include <catch2/catch_test_macros.hpp>

#include <cli/convert.hpp>
#include <cli/json_relay.hpp>
#include <mqtt/mqtt.hpp>

#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <vector>

// ── Helpers ───────────────────────────────────────────────────────────────────

static int call_convert(const std::string& stdin_body,
                        std::string& stdout_body,
                        std::string& stderr_body,
                        std::vector<std::string> raw_args) {
    std::istringstream in(stdin_body);
    std::ostringstream out, err;
    std::vector<char*> argv;
    for (auto& s : raw_args) argv.push_back(s.data());
    int rc = cppmqtt::cli::run_convert(in, out, err,
                                       static_cast<int>(argv.size()), argv.data());
    stdout_body = out.str();
    stderr_body = err.str();
    return rc;
}

// ── base64 round-trip ─────────────────────────────────────────────────────────

TEST_CASE("base64 encode/decode round-trip", "[cli][base64]") {
    // fusa:test REQ-MQTT-065
    std::vector<uint8_t> data = {0x00, 0x01, 0x02, 0x03, 0xFF, 0xFE};
    auto encoded = cppmqtt::cli::b64_encode(data);
    REQUIRE(!encoded.empty());
    auto decoded = cppmqtt::cli::b64_decode(encoded);
    REQUIRE(decoded == data);
}

TEST_CASE("base64 encodes empty payload as empty string", "[cli][base64]") {
    // fusa:test REQ-MQTT-065
    std::vector<uint8_t> empty{};
    REQUIRE(cppmqtt::cli::b64_encode(empty).empty());
    REQUIRE(cppmqtt::cli::b64_decode("").empty());
}

TEST_CASE("base64 encodes 'hello' correctly", "[cli][base64]") {
    // fusa:test REQ-MQTT-065
    std::vector<uint8_t> hello{'h', 'e', 'l', 'l', 'o'};
    REQUIRE(cppmqtt::cli::b64_encode(hello) == "aGVsbG8=");
    auto decoded = cppmqtt::cli::b64_decode("aGVsbG8=");
    REQUIRE(decoded == hello);
}

// ── timestamp formatting ──────────────────────────────────────────────────────

TEST_CASE("format_timestamp: default-constructed time_point yields Go zero time", "[cli][timestamp]") {
    // fusa:test REQ-MQTT-065
    auto s = cppmqtt::cli::format_timestamp(std::chrono::system_clock::time_point{});
    REQUIRE(s == "0001-01-01T00:00:00Z");
}

TEST_CASE("format_timestamp emits RFC 3339 nanosecond precision", "[cli][timestamp]") {
    // fusa:test REQ-MQTT-065
    using namespace std::chrono;
    // 123456789ns is a whole number of microseconds so the value survives
    // system_clock::duration platforms whose native resolution is coarser
    // than nanoseconds (e.g. libc++'s microsecond system_clock).
    auto tp = system_clock::time_point(
        duration_cast<system_clock::duration>(seconds(1700000000) + microseconds(123456)));
    auto s  = cppmqtt::cli::format_timestamp(tp);
    REQUIRE(s == "2023-11-14T22:13:20.123456000Z");
}

TEST_CASE("parse_timestamp recovers sub-second precision", "[cli][timestamp]") {
    // fusa:test REQ-MQTT-065
    auto tp = cppmqtt::cli::parse_timestamp("2023-11-14T22:13:20.123456000Z");
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(tp.time_since_epoch()).count();
    REQUIRE(us == 1700000000LL * 1000000LL + 123456LL);
}

TEST_CASE("format_timestamp/parse_timestamp round-trip preserves sub-second precision", "[cli][timestamp]") {
    // fusa:test REQ-MQTT-065
    using namespace std::chrono;
    auto original = system_clock::time_point(
        duration_cast<system_clock::duration>(seconds(1750000042) + microseconds(987654)));
    auto s        = cppmqtt::cli::format_timestamp(original);
    auto round_tripped = cppmqtt::cli::parse_timestamp(s);
    REQUIRE(round_tripped == original);
}

TEST_CASE("parse_timestamp still accepts whole-second (no fraction) timestamps", "[cli][timestamp]") {
    // fusa:test REQ-MQTT-065
    using namespace std::chrono;
    auto tp = cppmqtt::cli::parse_timestamp("2023-11-14T22:13:20Z");
    auto expected = system_clock::time_point(seconds(1700000000));
    REQUIRE(tp == expected);
}

// ── relay::Message JSON serialisation ────────────────────────────────────────

TEST_CASE("relay::Message round-trips through JSON", "[cli][json]") {
    // fusa:test REQ-MQTT-065
    relay::Message m;
    m.protocol       = relay::Protocol::MQTT;
    m.version        = {0, 2, 0};
    m.id             = "test-id";
    m.payload        = {0x48, 0x69}; // "Hi"
    m.timestamp      = {};
    m.seq            = 7;
    m.meta["mqtt.qos"]      = "0";
    m.meta["mqtt.retained"] = "false";

    nlohmann::json j = m;
    REQUIRE(j["protocol"]  == 4);
    REQUIRE(j["id"]        == "test-id");
    REQUIRE(j["seq"]                  == 7);
    REQUIRE(j["meta"]["mqtt.qos"]     == "0");
    REQUIRE(j["payload"]              == "SGk=");  // base64("Hi")

    relay::Message m2 = j.get<relay::Message>();
    REQUIRE(m2.protocol == relay::Protocol::MQTT);
    REQUIRE(m2.id       == "test-id");
    REQUIRE(m2.payload  == std::vector<uint8_t>{0x48, 0x69});
    REQUIRE(m2.seq      == 7);
    REQUIRE(m2.meta.at("mqtt.qos") == "0");
}

// ── convert command ───────────────────────────────────────────────────────────

TEST_CASE("convert: missing --protocol returns 2", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    std::string out, err;
    std::vector<std::string> args = {"--format", "json"};
    REQUIRE(call_convert("{}", out, err, args) == 2);
    REQUIRE(err.find("--protocol") != std::string::npos);
}

TEST_CASE("convert: unsupported protocol returns 2", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    std::string out, err;
    std::vector<std::string> args = {"--protocol", "CAN"};
    REQUIRE(call_convert("{}", out, err, args) == 2);
    REQUIRE(err.find("MQTT") != std::string::npos);
}

TEST_CASE("convert: invalid JSON returns 1", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    std::string out, err;
    std::vector<std::string> args = {"--protocol", "MQTT"};
    REQUIRE(call_convert("not-json", out, err, args) == 1);
}

TEST_CASE("convert: empty topic returns 1 with ErrTopicEmpty on stderr", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    std::string out, err;
    std::vector<std::string> args = {"--protocol", "MQTT"};
    std::string body = R"({"topic":"","qos":0})";
    int rc = call_convert(body, out, err, args);
    REQUIRE(rc == 1);
    REQUIRE(err.find("ErrTopicEmpty") != std::string::npos);
}

TEST_CASE("convert: valid mqtt::Message produces relay::Message JSON", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    // Payload "hello" base64-encoded
    std::string body = R"({"topic":"sensors/temp","payload":"aGVsbG8=","qos":1,"retained":false})";
    std::string out, err;
    std::vector<std::string> args = {"--protocol", "MQTT"};
    int rc = call_convert(body, out, err, args);
    REQUIRE(rc == 0);
    REQUIRE(err.empty());

    auto j = nlohmann::json::parse(out);
    REQUIRE(j["protocol"]         == 4);              // MQTT
    REQUIRE(j["id"]               == "sensors/temp"); // topic stored in id field
    REQUIRE(j["meta"]["mqtt.qos"] == "1");
    REQUIRE(j["timestamp"]        == "0001-01-01T00:00:00Z"); // normalised
    // payload round-trips
    auto decoded = cppmqtt::cli::b64_decode(j["payload"].get<std::string>());
    std::string payload_str(decoded.begin(), decoded.end());
    REQUIRE(payload_str == "hello");
}

TEST_CASE("convert: retained flag is preserved in relay meta", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    std::string body = R"({"topic":"t/1","payload":"","qos":0,"retained":true})";
    std::string out, err;
    std::vector<std::string> args = {"--protocol", "MQTT"};
    REQUIRE(call_convert(body, out, err, args) == 0);
    auto j = nlohmann::json::parse(out);
    REQUIRE(j["meta"]["mqtt.retained"] == "true");
}

TEST_CASE("convert: QoS 0, 1, 2 all accepted", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    for (int q : {0, 1, 2}) {
        std::string body = R"({"topic":"t","payload":"","qos":)" + std::to_string(q) + "}";
        std::string out, err;
        std::vector<std::string> args = {"--protocol", "MQTT"};
        REQUIRE(call_convert(body, out, err, args) == 0);
        auto j = nlohmann::json::parse(out);
        REQUIRE(j["meta"]["mqtt.qos"] == std::to_string(q));
    }
}

TEST_CASE("convert: protocol matching is case-insensitive", "[cli][convert]") {
    // fusa:test REQ-MQTT-065
    std::string body = R"({"topic":"t","payload":"","qos":0})";
    std::string out, err;
    for (const char* proto : {"MQTT", "mqtt", "Mqtt"}) {
        std::vector<std::string> args = {"--protocol", proto};
        REQUIRE(call_convert(body, out, err, args) == 0);
    }
}

// ── mqtt::Message JSON deserialisation ───────────────────────────────────────

TEST_CASE("mqtt::Message from_json decodes topic and payload", "[cli][json]") {
    // fusa:test REQ-MQTT-061
    nlohmann::json j = {
        {"topic",   "test/topic"},
        {"payload", "aGVsbG8="},  // base64("hello")
        {"qos",     1},
        {"retained", false}
    };
    mqtt::Message m = j.get<mqtt::Message>();
    REQUIRE(m.topic == "test/topic");
    REQUIRE(m.qos   == mqtt::QoS::AtLeastOnce);
    std::string s(m.payload.begin(), m.payload.end());
    REQUIRE(s == "hello");
}

TEST_CASE("mqtt::Message to_json encodes fields correctly", "[cli][json]") {
    // fusa:test REQ-MQTT-062
    mqtt::Message m;
    m.topic    = "a/b";
    m.payload  = {0x41, 0x42}; // "AB"
    m.qos      = mqtt::QoS::AtLeastOnce;
    m.retained = true;

    nlohmann::json j = m;
    REQUIRE(j["topic"]    == "a/b");
    REQUIRE(j["qos"]      == 1);
    REQUIRE(j["retained"] == true);
    REQUIRE(j["payload"]  == "QUI="); // base64("AB")
}
