// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// fusa:test REQ-MQTT-034 REQ-MQTT-035 REQ-MQTT-036 REQ-MQTT-037 REQ-MQTT-038

#include <mqtt/mqtt.hpp>
#include <v3/packet.hpp>
#include <v3/client.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace mqtt::v3;

// ── Packet encoding unit tests ────────────────────────────────────────────────

// fusa:test REQ-MQTT-034
TEST_CASE("build_connect produces valid MQTT v3.1.1 CONNECT packet", "[v3][REQ-MQTT-034]") {
    auto pkt = build_connect("test-client", 30);

    // Fixed header: 0x10, remaining length, then body
    REQUIRE(pkt.size() >= 14u);
    CHECK(pkt[0] == kPktCONNECT);

    // Protocol name at offset 2 (after 1-byte header + 1-byte remaining length for small packets)
    // For "test-client" (11 chars): body = 10 + 2+11 = 23 bytes, remaining length = 23 = 0x17
    CHECK(pkt[1] == 0x17u); // remaining length for "test-client" connect

    // Protocol name: 0x00 0x04 'M' 'Q' 'T' 'T'
    CHECK(pkt[2] == 0x00);
    CHECK(pkt[3] == 0x04);
    CHECK(pkt[4] == 'M');
    CHECK(pkt[5] == 'Q');
    CHECK(pkt[6] == 'T');
    CHECK(pkt[7] == 'T');
    CHECK(pkt[8] == 0x04); // protocol level 3.1.1

    // Connect flags: CleanSession=1 (bit 1 = 0x02)
    CHECK((pkt[9] & 0x02) != 0); // CleanSession bit set

    // Keepalive: 30 = 0x001E
    CHECK(pkt[10] == 0x00);
    CHECK(pkt[11] == 0x1E);
}

// fusa:test REQ-MQTT-035
TEST_CASE("build_publish QoS 0: no packet ID in packet", "[v3][REQ-MQTT-035]") {
    std::vector<uint8_t> pl = {0xDE, 0xAD};
    auto pkt = build_publish("test/topic", pl, 0, false, 0);

    CHECK(pkt[0] == kPktPUBLISH); // QoS=0, no DUP, no retain

    // Decode topic length at body start (offset 2 after 1 header + 1 varlen for small)
    std::size_t off = 2;
    uint16_t topic_len = (static_cast<uint16_t>(pkt[off]) << 8) | pkt[off+1];
    CHECK(topic_len == 10); // "test/topic"
    off += 2 + topic_len;
    // QoS 0: no packet ID
    CHECK(pkt[off] == 0xDE);
    CHECK(pkt[off+1] == 0xAD);
}

// fusa:test REQ-MQTT-035
TEST_CASE("build_publish QoS 1: packet ID included", "[v3][REQ-MQTT-035]") {
    std::vector<uint8_t> pl = {0xBE, 0xEF};
    auto pkt = build_publish("t", pl, 1, false, 0x0042);

    CHECK((pkt[0] & 0xF0) == (kPktPUBLISH & 0xF0));
    CHECK((pkt[0] >> 1) & 0x03); // QoS=1

    std::size_t off = 2;
    uint16_t topic_len = (static_cast<uint16_t>(pkt[off]) << 8) | pkt[off+1];
    CHECK(topic_len == 1); // "t"
    off += 2 + topic_len;
    // Packet ID
    uint16_t pkt_id = (static_cast<uint16_t>(pkt[off]) << 8) | pkt[off+1];
    CHECK(pkt_id == 0x0042);
}

// fusa:test REQ-MQTT-036
TEST_CASE("build_subscribe has correct structure", "[v3][REQ-MQTT-036]") {
    auto pkt = build_subscribe("sensors/#", 1, 0x0001);

    CHECK(pkt[0] == kPktSUBSCRIBE);

    std::size_t off = 2;
    // Packet ID
    uint16_t pkt_id = (static_cast<uint16_t>(pkt[off]) << 8) | pkt[off+1];
    CHECK(pkt_id == 0x0001);
    off += 2;
    // Filter length
    uint16_t filter_len = (static_cast<uint16_t>(pkt[off]) << 8) | pkt[off+1];
    CHECK(filter_len == 9); // "sensors/#"
    off += 2;
    std::string filter(reinterpret_cast<const char*>(pkt.data() + off), filter_len);
    CHECK(filter == "sensors/#");
    off += filter_len;
    CHECK(pkt[off] == 1); // QoS=1
}

TEST_CASE("build_puback produces 4-byte packet", "[v3][REQ-MQTT-038]") {
    auto pkt = build_puback(0x1234);
    REQUIRE(pkt.size() == 4u);
    CHECK(pkt[0] == kPktPUBACK);
    CHECK(pkt[1] == 0x02); // remaining length
    CHECK(pkt[2] == 0x12);
    CHECK(pkt[3] == 0x34);
}

TEST_CASE("PINGREQ and DISCONNECT are fixed 2-byte packets", "[v3]") {
    REQUIRE(kPingReq.size()    == 2u);
    REQUIRE(kDisconnect.size() == 2u);
    CHECK(kPingReq[0]    == kPktPINGREQ);
    CHECK(kDisconnect[0] == kPktDISCONNECT);
}

TEST_CASE("encode_varlen: zero encodes as single 0x00 byte", "[v3]") {
    auto v = encode_varlen(0);
    REQUIRE(v.size() == 1u);
    CHECK(v[0] == 0);
}

TEST_CASE("encode_varlen: 128 encodes as 2 bytes", "[v3]") {
    auto v = encode_varlen(128);
    REQUIRE(v.size() == 2u);
    CHECK(v[0] == 0x80);
    CHECK(v[1] == 0x01);
}

TEST_CASE("decode_varlen round-trips encode_varlen", "[v3]") {
    for (int n : {0, 1, 127, 128, 16383, 2097151}) {
        auto v   = encode_varlen(n);
        std::size_t pos = 0;
        int decoded = decode_varlen(v.data(), v.size(), &pos);
        CHECK(decoded == n);
        CHECK(pos == v.size());
    }
}

// fusa:test REQ-MQTT-056
TEST_CASE("encode_varlen: accepts exactly the MQTT max Remaining Length (268435455)",
          "[v3][REQ-MQTT-056]") {
    auto v = encode_varlen(268435455);
    REQUIRE(v.size() == 4u);
    // Canonical MQTT 3.1.1 §2.2.3 max-length encoding: 0xFF 0xFF 0xFF 0x7F.
    CHECK(v[0] == 0xFF);
    CHECK(v[1] == 0xFF);
    CHECK(v[2] == 0xFF);
    CHECK(v[3] == 0x7F);

    // And it round-trips through decode_varlen back to the same value.
    std::size_t pos = 0;
    CHECK(decode_varlen(v.data(), v.size(), &pos) == 268435455);
    CHECK(pos == 4u);
}

// fusa:test REQ-MQTT-056
TEST_CASE("encode_varlen: never emits a malformed/unterminated field for oversized input",
          "[v3][REQ-MQTT-056]") {
    // Callers (V3Client::publish) must reject bodies over the max before
    // reaching encode_varlen; this checks the encoder itself is still safe
    // as defense-in-depth and never regresses to a >4-byte or
    // still-continuing 4-byte field.
    for (int n : {268435456, 300000000, 1000000000}) {
        auto v = encode_varlen(n);
        REQUIRE(v.size() == 4u);
        // The 4th (final) byte must have its continuation bit clear —
        // otherwise a decoder would (correctly, per §2.2.3) treat this as
        // still-incomplete and try to read a 5th byte from whatever comes
        // next on the wire, which is exactly the parser-desync failure
        // mode this fix closes.
        CHECK((v[3] & 0x80) == 0);

        // decode_varlen must accept the result as well-formed (it is a
        // valid, if clamped, varint) — it must never return -1 (malformed).
        std::size_t pos = 0;
        int decoded = decode_varlen(v.data(), v.size(), &pos);
        CHECK(decoded != -1);
        CHECK(pos == 4u);
    }
}

// fusa:test REQ-MQTT-056
TEST_CASE("decode_varlen rejects an unterminated 4-byte (would-be 5-byte) field",
          "[v3][REQ-MQTT-056]") {
    // Continuation bit set on all 4 bytes: per MQTT 3.1.1 §2.2.3 a Remaining
    // Length field is at most 4 bytes, so a decoder must treat a value whose
    // encoding does not terminate within 4 bytes as malformed rather than
    // reading a 5th byte from the stream (which would desync the parser on
    // whatever the next packet's bytes happen to be).
    const uint8_t malformed[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    std::size_t pos = 0;
    CHECK(decode_varlen(malformed, sizeof(malformed), &pos) == -1);
}

// ── Integration tests (gated on MQTT_BROKER env var) ─────────────────────────

#ifdef _MSC_VER
#  define GET_ENV(key) std::string(getenv((key)) ? getenv((key)) : "")
#else
#  define GET_ENV(key) std::string(::getenv((key)) ? ::getenv((key)) : "")
#endif

TEST_CASE("v3 TCP client: connect, publish, subscribe (MQTT_BROKER integration)", "[v3][integration]") {
    std::string broker_addr = GET_ENV("MQTT_BROKER");
    if (broker_addr.empty()) {
        // Integration test requires MQTT_BROKER=host:port — pass silently if not set.
        return;
    }

    auto client = mqtt::v3::dial(broker_addr, "cpp-mqtt-test", 30);
    REQUIRE(client != nullptr);

    // Subscribe
    auto [sub, sub_err] = client->subscribe("cpp-mqtt/test/+",
                                              mqtt::QoS::AtMostOnce);
    REQUIRE(!sub_err);
    REQUIRE(sub != nullptr);

    // Publish
    std::vector<uint8_t> pl = {'h', 'i'};
    CHECK(!client->publish("cpp-mqtt/test/hello",
                            mqtt::QoS::AtMostOnce,
                            mqtt::span<const uint8_t>(pl)));

    // Receive (give broker 500ms to echo back)
    using namespace std::chrono_literals;
    auto ch = sub->channel();
    std::optional<mqtt::Message> msg;
    for (int i = 0; i < 50 && !msg; ++i) {
        std::this_thread::sleep_for(10ms);
        msg = ch->try_recv();
    }
    REQUIRE(msg.has_value());
    CHECK(msg->topic   == "cpp-mqtt/test/hello");
    CHECK(msg->payload == pl);

    CHECK(!client->close());
}
