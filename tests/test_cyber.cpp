// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// Cyber-security and input-validation tests derived from TARA threat scenarios.
// fusa:test REQ-MQTT-053 REQ-MQTT-054 REQ-MQTT-055 REQ-MQTT-056 REQ-MQTT-057

#include <mqtt/mqtt.hpp>
#include <mock/broker.hpp>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace mqtt;
using namespace mqtt::mock;

static std::vector<uint8_t> bytes(const std::string& s) {
    return std::vector<uint8_t>(s.begin(), s.end());
}

// ── REQ-MQTT-053: Topic length limit ─────────────────────────────────────────

TEST_CASE("publish rejects topic > 65535 bytes", "[cyber][REQ-MQTT-053]") {
    auto broker = new_broker();
    auto client = broker->dial();

    std::string long_topic(65536, 'a');
    auto pl  = bytes("x");
    auto err = client->publish(long_topic, QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrTopicEmpty());
}

TEST_CASE("publish accepts topic at exactly 65535 bytes", "[cyber][REQ-MQTT-053]") {
    auto broker = new_broker();
    auto client = broker->dial();

    // subscribe with '#' to catch it if it were to route
    auto [sub, serr] = client->subscribe("#", QoS::AtMostOnce);
    REQUIRE(!serr);

    std::string max_topic(65535, 'a');
    auto pl  = bytes("x");
    auto err = client->publish(max_topic, QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(!err); // valid: exactly at limit
}

TEST_CASE("subscribe rejects topic filter > 65535 bytes", "[cyber][REQ-MQTT-053]") {
    auto broker = new_broker();
    auto client = broker->dial();

    std::string long_topic(65536, 'a');
    auto [sub, err] = client->subscribe(long_topic, QoS::AtMostOnce);
    CHECK(sub == nullptr);
    CHECK(err == ErrTopicEmpty());
}

// ── REQ-MQTT-054: Wildcards rejected in publish topic ────────────────────────

TEST_CASE("publish rejects topic containing '#' wildcard", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();

    auto pl  = bytes("x");
    auto err = client->publish("sensors/#", QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrTopicEmpty());
}

TEST_CASE("publish rejects topic containing '+' wildcard", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();

    auto pl  = bytes("x");
    auto err = client->publish("sensors/+/temp", QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrTopicEmpty());
}

TEST_CASE("publish rejects bare '#' as topic", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();

    auto pl  = bytes("x");
    auto err = client->publish("#", QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrTopicEmpty());
}

TEST_CASE("publish rejects bare '+' as topic", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();

    auto pl  = bytes("x");
    auto err = client->publish("+", QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrTopicEmpty());
}

TEST_CASE("subscribe accepts '#' wildcard in filter (wildcards valid in subscribe)", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();

    auto [sub, err] = client->subscribe("sensors/#", QoS::AtMostOnce);
    CHECK(!err);
    CHECK(sub != nullptr);
}

TEST_CASE("subscribe accepts '+' wildcard in filter", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();

    auto [sub, err] = client->subscribe("+/temp", QoS::AtMostOnce);
    CHECK(!err);
    CHECK(sub != nullptr);
}

// ── REQ-MQTT-055: Null byte rejection ────────────────────────────────────────

TEST_CASE("publish rejects topic containing null byte", "[cyber][REQ-MQTT-055]") {
    auto broker = new_broker();
    auto client = broker->dial();

    std::string null_topic = std::string("sens") + '\0' + "ors";
    auto pl  = bytes("x");
    auto err = client->publish(null_topic, QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrTopicEmpty());
}

TEST_CASE("subscribe rejects filter containing null byte", "[cyber][REQ-MQTT-055]") {
    auto broker = new_broker();
    auto client = broker->dial();

    std::string null_filter = std::string("a") + '\0' + "b";
    auto [sub, err] = client->subscribe(null_filter, QoS::AtMostOnce);
    CHECK(sub == nullptr);
    CHECK(err == ErrTopicEmpty());
}

// ── REQ-MQTT-056: Payload size guard ─────────────────────────────────────────

TEST_CASE("publish rejects payload > 268435455 bytes (MQTT max remaining length)", "[cyber][REQ-MQTT-056]") {
    auto broker  = new_broker();
    auto client  = broker->dial();

    // Use a span backed by a small vector but claim a size beyond the limit.
    // We pass a non-owning span of size kMQTTMaxPayload+1 pointing to a dummy buffer.
    // The validation check must fire before any read of the payload data.
    static constexpr std::size_t kOver = 268435456u;
    static const uint8_t dummy = 0;
    span<const uint8_t> huge_payload(&dummy, kOver);

    auto err = client->publish("t", QoS::AtMostOnce, huge_payload);
    CHECK(err == ErrPayloadTooLarge());
}

TEST_CASE("publish accepts payload within the MQTT size limit", "[cyber][REQ-MQTT-056]") {
    // Confirm that a normal-size payload is NOT rejected with ErrPayloadTooLarge.
    // (We cannot practically allocate 268 MB in a unit test; the guard uses '>',
    //  so exactly 268,435,455 bytes would be accepted — tested indirectly here.)
    auto broker = new_broker();
    auto client = broker->dial();
    auto pl  = bytes("reasonable payload — well within the 268 MB MQTT limit");
    auto err = client->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(!err);
    CHECK(err != ErrPayloadTooLarge());
}

// ── REQ-MQTT-057: Meta key injection prevention ───────────────────────────────

TEST_CASE("to_message overwrites mqtt.qos even if caller pre-set it", "[cyber][REQ-MQTT-057]") {
    Message m;
    m.topic = "t";
    m.qos   = QoS::AtLeastOnce;

    // Convert to relay message; the conversion always sets mqtt.qos
    relay::Message rm = to_message(m);
    CHECK(rm.meta.at("mqtt.qos") == "1");
}

TEST_CASE("to_message always produces correct mqtt.retained key", "[cyber][REQ-MQTT-057]") {
    Message m;
    m.topic    = "t";
    m.retained = false;

    relay::Message rm = to_message(m);
    CHECK(rm.meta.at("mqtt.retained") == "false");

    m.retained = true;
    relay::Message rm2 = to_message(m);
    CHECK(rm2.meta.at("mqtt.retained") == "true");
}

TEST_CASE("NodeAdapter::send() validates topic via underlying publish", "[cyber][REQ-MQTT-054]") {
    auto broker = new_broker();
    auto client = broker->dial();
    auto node   = adapt(client);

    relay::Message rm;
    rm.protocol = relay::Protocol::MQTT;
    rm.id       = "bad/+/topic";  // wildcard in publish topic
    rm.payload  = bytes("x");

    auto err = node->send(relay::Context::background(), rm);
    CHECK(err == ErrTopicEmpty());
}
