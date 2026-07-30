// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// fusa:test REQ-MQTT-001 REQ-MQTT-002 REQ-MQTT-003 REQ-MQTT-004 REQ-MQTT-005
// fusa:test REQ-MQTT-006 REQ-MQTT-007 REQ-MQTT-008 REQ-MQTT-009 REQ-MQTT-010
// fusa:test REQ-MQTT-011 REQ-MQTT-012 REQ-MQTT-013 REQ-MQTT-014 REQ-MQTT-015
// fusa:test REQ-MQTT-016 REQ-MQTT-017 REQ-MQTT-018 REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044

#include <mqtt/mqtt.hpp>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace mqtt;

// ── Spec version ── REQ-MQTT-001 ──────────────────────────────────────────────

TEST_CASE("kSpecVersion is 1.10", "[mqtt][REQ-MQTT-001]") {
    CHECK(std::string(kSpecVersion) == "1.10");
}

// ── Error sentinels ── REQ-MQTT-002 through REQ-MQTT-007 ─────────────────────

TEST_CASE("ErrClosed is truthy", "[mqtt][REQ-MQTT-002]") {
    CHECK(ErrClosed());
}

TEST_CASE("ErrNotConnected is truthy", "[mqtt][REQ-MQTT-003]") {
    CHECK(ErrNotConnected());
}

TEST_CASE("ErrTimeout is truthy", "[mqtt][REQ-MQTT-004]") {
    CHECK(ErrTimeout());
}

TEST_CASE("ErrPayloadTooLarge is truthy", "[mqtt][REQ-MQTT-005]") {
    CHECK(ErrPayloadTooLarge());
}

TEST_CASE("ErrTopicEmpty is truthy", "[mqtt][REQ-MQTT-006]") {
    CHECK(ErrTopicEmpty());
}

TEST_CASE("ErrQoSUnsupported is truthy", "[mqtt][REQ-MQTT-007]") {
    CHECK(ErrQoSUnsupported());
}

TEST_CASE("All mqtt error sentinels are distinct", "[mqtt][REQ-MQTT-002]") {
    CHECK(ErrClosed()          != ErrNotConnected());
    CHECK(ErrClosed()          != ErrTimeout());
    CHECK(ErrClosed()          != ErrPayloadTooLarge());
    CHECK(ErrClosed()          != ErrTopicEmpty());
    CHECK(ErrClosed()          != ErrQoSUnsupported());
    CHECK(ErrNotConnected()    != ErrTimeout());
    CHECK(ErrNotConnected()    != ErrPayloadTooLarge());
    CHECK(ErrTimeout()         != ErrPayloadTooLarge());
    CHECK(ErrTopicEmpty()      != ErrQoSUnsupported());
}

TEST_CASE("mqtt errors have non-empty messages", "[mqtt][REQ-MQTT-002]") {
    CHECK_FALSE(ErrClosed().message().empty());
    CHECK_FALSE(ErrNotConnected().message().empty());
    CHECK_FALSE(ErrTimeout().message().empty());
    CHECK_FALSE(ErrPayloadTooLarge().message().empty());
    CHECK_FALSE(ErrTopicEmpty().message().empty());
    CHECK_FALSE(ErrQoSUnsupported().message().empty());
}

TEST_CASE("mqtt::ErrClosed maps to relay::Errc::closed condition", "[mqtt][REQ-MQTT-002]") {
    // The mqtt error category's equivalent() must map to relay conditions.
    // We test via the error_condition comparison.
    auto ec = ErrClosed();
    CHECK(ec == make_error_code(Errc::closed));
}

// ── QoS enum ── REQ-MQTT-008 ──────────────────────────────────────────────────

TEST_CASE("QoS values AtMostOnce=0, AtLeastOnce=1, ExactlyOnce=2", "[mqtt][REQ-MQTT-008]") {
    CHECK(static_cast<int>(QoS::AtMostOnce)  == 0);
    CHECK(static_cast<int>(QoS::AtLeastOnce) == 1);
    CHECK(static_cast<int>(QoS::ExactlyOnce) == 2);
}

// ── Message struct ── REQ-MQTT-009 REQ-MQTT-010 REQ-MQTT-011 ─────────────────

TEST_CASE("Message default construction has correct zero values", "[mqtt][REQ-MQTT-009]") {
    Message m;
    CHECK(m.topic.empty());
    CHECK(m.payload.empty());
    CHECK(m.qos      == QoS::AtMostOnce);
    CHECK(m.retained == false);
    CHECK(m.packet_id == 0);
}

TEST_CASE("Message carries MQTT v5 property fields", "[mqtt][REQ-MQTT-010]") {
    Message m;
    m.response_topic    = "reply/topic";
    m.content_type      = "application/json";
    m.expiry_interval   = 60;
    m.correlation_data  = {0xDE, 0xAD};
    m.user_properties.push_back({"key", "value"});

    CHECK(m.response_topic   == "reply/topic");
    CHECK(m.content_type     == "application/json");
    CHECK(m.expiry_interval  == 60u);
    CHECK(m.correlation_data == std::vector<uint8_t>{0xDE, 0xAD});
    REQUIRE(m.user_properties.size() == 1);
    CHECK(m.user_properties[0].key   == "key");
    CHECK(m.user_properties[0].value == "value");
}

TEST_CASE("UserProperty has key and value fields", "[mqtt][REQ-MQTT-011]") {
    UserProperty up{"foo", "bar"};
    CHECK(up.key   == "foo");
    CHECK(up.value == "bar");
}

// ── to_message / from_message ── REQ-MQTT-012 REQ-MQTT-013 ───────────────────

TEST_CASE("Message::to_message produces relay::Message with MQTT protocol", "[mqtt][REQ-MQTT-012]") {
    Message m;
    m.topic   = "sensors/temperature";
    m.payload = {0x01, 0x02, 0x03};
    m.qos     = QoS::AtLeastOnce;
    m.retained = true;

    auto rm = m.to_message();

    CHECK(rm.protocol   == relay::Protocol::MQTT);
    CHECK(rm.id         == "sensors/temperature");
    CHECK(rm.payload    == m.payload);
    CHECK(rm.meta.count("mqtt.qos")      == 1);
    CHECK(rm.meta.count("mqtt.retained") == 1);
    CHECK(rm.meta.at("mqtt.qos")      == "1");
    CHECK(rm.meta.at("mqtt.retained") == "true");
}

TEST_CASE("to_message: QoS 0 encodes as '0'", "[mqtt][REQ-MQTT-012]") {
    Message m;
    m.topic = "t";
    m.qos   = QoS::AtMostOnce;
    auto rm = to_message(m);
    CHECK(rm.meta.at("mqtt.qos") == "0");
    CHECK(rm.meta.at("mqtt.retained") == "false");
}

TEST_CASE("to_message: QoS 2 encodes as '2'", "[mqtt][REQ-MQTT-012]") {
    Message m;
    m.topic = "t";
    m.qos   = QoS::ExactlyOnce;
    auto rm = to_message(m);
    CHECK(rm.meta.at("mqtt.qos") == "2");
}

TEST_CASE("from_message: round-trip topic, payload, qos, retained", "[mqtt][REQ-MQTT-013]") {
    relay::Message rm;
    rm.protocol = relay::Protocol::MQTT;
    rm.id       = "vehicle/speed";
    rm.payload  = {0xAA, 0xBB};
    rm.meta["mqtt.qos"]      = "1";
    rm.meta["mqtt.retained"] = "true";

    auto [m, err] = from_message(rm);
    CHECK(!err);
    CHECK(m.topic    == "vehicle/speed");
    CHECK(m.payload  == std::vector<uint8_t>{0xAA, 0xBB});
    CHECK(m.qos      == QoS::AtLeastOnce);
    CHECK(m.retained == true);
}

TEST_CASE("from_message: QoS 2 decodes correctly", "[mqtt][REQ-MQTT-013]") {
    relay::Message rm;
    rm.id = "t";
    rm.meta["mqtt.qos"] = "2";
    auto [m, err] = from_message(rm);
    CHECK(!err);
    CHECK(m.qos == QoS::ExactlyOnce);
}

TEST_CASE("from_message: missing meta keys produce defaults", "[mqtt][REQ-MQTT-013]") {
    relay::Message rm;
    rm.id = "t";
    auto [m, err] = from_message(rm);
    CHECK(!err);
    CHECK(m.qos      == QoS::AtMostOnce);
    CHECK(m.retained == false);
}

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
TEST_CASE("to_relay_message/from_relay_message deprecated aliases still work", "[mqtt][REQ-MQTT-012][REQ-MQTT-013]") {
    Message m;
    m.topic = "t";
    m.qos   = QoS::AtLeastOnce;

    auto rm         = to_relay_message(m);
    auto [m2, err2] = from_relay_message(rm);

    CHECK(rm.meta.at("mqtt.qos") == "1");
    CHECK(!err2);
    CHECK(m2.qos == QoS::AtLeastOnce);
}
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// ── match_topic ── REQ-MQTT-014 through REQ-MQTT-018 ─────────────────────────

TEST_CASE("match_topic: exact match returns true", "[mqtt][REQ-MQTT-014]") {
    CHECK(match_topic("sensors/temp", "sensors/temp"));
    CHECK(match_topic("a/b/c",        "a/b/c"));
    CHECK(match_topic("x",            "x"));
}

TEST_CASE("match_topic: exact match different topics returns false", "[mqtt][REQ-MQTT-014]") {
    CHECK_FALSE(match_topic("sensors/temp", "sensors/humidity"));
    CHECK_FALSE(match_topic("a/b",          "a/b/c"));
}

TEST_CASE("match_topic: '#' matches all non-system topics", "[mqtt][REQ-MQTT-015]") {
    CHECK(match_topic("#", "sensors/temp"));
    CHECK(match_topic("#", "a"));
    CHECK(match_topic("#", "a/b/c/d"));
    CHECK(match_topic("#", ""));
}

TEST_CASE("match_topic: '#' does not match system topics", "[mqtt][REQ-MQTT-018]") {
    CHECK_FALSE(match_topic("#", "$SYS/broker/clients"));
    CHECK_FALSE(match_topic("#", "$"));
}

TEST_CASE("match_topic: 'prefix/#' matches prefix and subtopics", "[mqtt][REQ-MQTT-017]") {
    CHECK(match_topic("sensors/#", "sensors/temp"));
    CHECK(match_topic("sensors/#", "sensors/temp/c"));
    CHECK(match_topic("sensors/#", "sensors"));
    CHECK_FALSE(match_topic("sensors/#", "sensors2/temp"));
    CHECK_FALSE(match_topic("sensors/#", "other/temp"));
}

TEST_CASE("match_topic: 'prefix/#' does not match system topic when prefix is non-system", "[mqtt][REQ-MQTT-018]") {
    CHECK_FALSE(match_topic("sensors/#", "$SYS/x"));
}

TEST_CASE("match_topic: '+' matches exactly one level", "[mqtt][REQ-MQTT-016]") {
    CHECK(match_topic("+",        "sensors"));
    CHECK(match_topic("+/temp",   "sensors/temp"));
    CHECK(match_topic("a/+/c",    "a/b/c"));
    CHECK(match_topic("a/+/c",    "a/x/c"));
    CHECK_FALSE(match_topic("+/temp", "sensors/temp/extra"));
    CHECK_FALSE(match_topic("+",      "a/b"));
}

TEST_CASE("match_topic: '+' at first level does not match system topics", "[mqtt][REQ-MQTT-018]") {
    CHECK_FALSE(match_topic("+/broker", "$SYS/broker"));
    CHECK_FALSE(match_topic("+",        "$SYS"));
}

TEST_CASE("match_topic: multi-level '+' wildcards", "[mqtt][REQ-MQTT-016]") {
    CHECK(match_topic("+/+/c", "a/b/c"));
    CHECK(match_topic("+/+",   "a/b"));
    CHECK_FALSE(match_topic("+/+", "a/b/c"));
}

TEST_CASE("match_topic: '+' combined with trailing '#'", "[mqtt][REQ-MQTT-016][REQ-MQTT-017]") {
    // MQTT §4.7.1 permits combining '+' and '#'.
    CHECK(match_topic("a/+/#",     "a/b/c"));
    CHECK(match_topic("a/+/#",     "a/b/c/d"));
    CHECK(match_topic("sport/+/#", "sport/tennis/player1"));
    CHECK(match_topic("+/#",       "a/b"));
    CHECK_FALSE(match_topic("a/+/#", "a"));
    CHECK_FALSE(match_topic("a/+/#", "x/b/c"));
    CHECK_FALSE(match_topic("+/#",   "$SYS/broker"));
}

TEST_CASE("match_topic: system topic exact match allowed even with $", "[mqtt][REQ-MQTT-018]") {
    CHECK(match_topic("$SYS/broker/clients", "$SYS/broker/clients"));
}

TEST_CASE("match_topic: '$' prefix with '#' in system prefix matches subtopics", "[mqtt][REQ-MQTT-017]") {
    // filter starts with '$' so system topic IS matched
    CHECK(match_topic("$SYS/#", "$SYS/broker/clients"));
    CHECK(match_topic("$SYS/#", "$SYS"));
}

// ── Back-pressure policy values ── REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044 ────

TEST_CASE("BackPressurePolicy values match relay enum", "[mqtt][REQ-MQTT-042][REQ-MQTT-043][REQ-MQTT-044]") {
    CHECK(static_cast<int>(relay::BackPressurePolicy::DropNewest) == 0);
    CHECK(static_cast<int>(relay::BackPressurePolicy::DropOldest) == 1);
    CHECK(static_cast<int>(relay::BackPressurePolicy::Block)      == 2);
}

// ── Interfaces are abstract ── REQ-MQTT-019 REQ-MQTT-020 ─────────────────────

TEST_CASE("ISubscription is abstract", "[mqtt][REQ-MQTT-019]") {
    CHECK(std::is_abstract<ISubscription>::value);
}

TEST_CASE("IClient is abstract", "[mqtt][REQ-MQTT-020]") {
    CHECK(std::is_abstract<IClient>::value);
}
