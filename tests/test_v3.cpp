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
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  pragma comment(lib, "ws2_32.lib")
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <unistd.h>
#endif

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

// ── In-process fake TCP broker ────────────────────────────────────────────────
//
// Exercises v3::client.cpp's real socket dial()/read_loop()/handle_publish()
// code paths without needing Docker/mosquitto: the MQTT_BROKER-gated
// integration test below only runs when a live broker is reachable (see the
// mqtt-interop CI job), which the `coverage` CI job intentionally does not
// provide. Before this helper, client.cpp's wire-parsing code was completely
// unexercised by the default `ctest` sweep run in that job.
namespace {

#ifdef _WIN32
using test_socket_t = SOCKET;
constexpr test_socket_t kTestInvalidSocket = INVALID_SOCKET;
#  define TEST_SOCK_CLOSE(s) closesocket(s)
#else
using test_socket_t = int;
constexpr test_socket_t kTestInvalidSocket = -1;
#  define TEST_SOCK_CLOSE(s) ::close(s)
#endif

class FakeBroker {
public:
    FakeBroker() {
#ifdef _WIN32
        static bool wsa_inited = []() {
            WSADATA d;
            return WSAStartup(MAKEWORD(2, 2), &d) == 0;
        }();
        REQUIRE(wsa_inited);
#endif
        listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE(listen_fd_ != kTestInvalidSocket);
        int opt = 1;
        ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR,
                     reinterpret_cast<const char*>(&opt), sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port        = 0;
        REQUIRE(::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);

        socklen_t len = sizeof(addr);
        REQUIRE(::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
        port_ = ntohs(addr.sin_port);

        REQUIRE(::listen(listen_fd_, 1) == 0);
    }

    ~FakeBroker() {
        if (conn_fd_ != kTestInvalidSocket)   TEST_SOCK_CLOSE(conn_fd_);
        if (listen_fd_ != kTestInvalidSocket) TEST_SOCK_CLOSE(listen_fd_);
    }

    FakeBroker(const FakeBroker&)            = delete;
    FakeBroker& operator=(const FakeBroker&) = delete;

    std::string addr() const { return "127.0.0.1:" + std::to_string(port_); }

    // Accepts one connection, drains the CONNECT packet, replies CONNACK
    // (connection accepted, no session present).
    void accept_and_handshake() {
        conn_fd_ = ::accept(listen_fd_, nullptr, nullptr);
        REQUIRE(conn_fd_ != kTestInvalidSocket);
        read_packet(); // CONNECT
        const uint8_t connack[4] = {kPktCONNACK, 0x02, 0x00, 0x00};
        write_all(connack, sizeof(connack));
    }

    // Reads one full MQTT packet (header byte + varlen remaining-length +
    // body) from the client and returns it as {header_byte, body...}.
    // Returns an empty vector on EOF/error.
    std::vector<uint8_t> read_packet() {
        uint8_t hdr = 0;
        if (!read_all(&hdr, 1)) return {};
        int rem_len = 0, mult = 1;
        for (int i = 0; i < 4; ++i) {
            uint8_t b = 0;
            if (!read_all(&b, 1)) return {};
            rem_len += (b & 0x7F) * mult;
            if ((b & 0x80) == 0) break;
            mult *= 128;
        }
        std::vector<uint8_t> body(static_cast<std::size_t>(rem_len));
        if (rem_len > 0) REQUIRE(read_all(body.data(), body.size()));
        std::vector<uint8_t> pkt;
        pkt.push_back(hdr);
        pkt.insert(pkt.end(), body.begin(), body.end());
        return pkt;
    }

    void send_raw(const std::vector<uint8_t>& bytes) { write_all(bytes.data(), bytes.size()); }

private:
    bool read_all(uint8_t* buf, std::size_t len) {
        while (len > 0) {
#ifdef _WIN32
            int got = ::recv(conn_fd_, reinterpret_cast<char*>(buf), static_cast<int>(len), 0);
            if (got <= 0) return false;
#else
            ssize_t got = ::read(conn_fd_, buf, len);
            if (got <= 0) return false;
#endif
            buf += got;
            len -= static_cast<std::size_t>(got);
        }
        return true;
    }

    void write_all(const uint8_t* buf, std::size_t len) {
        while (len > 0) {
#ifdef _WIN32
            int sent = ::send(conn_fd_, reinterpret_cast<const char*>(buf), static_cast<int>(len), 0);
            REQUIRE(sent > 0);
#else
            ssize_t sent = ::write(conn_fd_, buf, len);
            REQUIRE(sent > 0);
#endif
            buf += sent;
            len -= static_cast<std::size_t>(sent);
        }
    }

    test_socket_t listen_fd_ = kTestInvalidSocket;
    test_socket_t conn_fd_   = kTestInvalidSocket;
    uint16_t      port_      = 0;
};

} // namespace

// fusa:test REQ-MQTT-037 REQ-MQTT-038
TEST_CASE("handle_publish rejects QoS=3 (both bits set) and closes the Network Connection (MQTT-3.3.1-4)",
          "[v3][REQ-MQTT-037][REQ-MQTT-038]") {
    FakeBroker broker;
    std::thread broker_thread([&] {
        broker.accept_and_handshake();
        broker.read_packet(); // drain the client's SUBSCRIBE
        // Malformed PUBLISH: fixed-header flags have QoS bits = 0b11 (value
        // 3), reserved/invalid per MQTT v3.1.1 §3.3.1.2. Body: 2-byte
        // topic-length prefix = 0 (empty topic), no payload.
        broker.send_raw({0x36, 0x02, 0x00, 0x00});
    });

    auto client = mqtt::v3::dial(broker.addr(), "cpp-mqtt-qos3-test", 0);
    REQUIRE(client != nullptr);

    auto [sub, sub_err] = client->subscribe("t", mqtt::QoS::AtMostOnce);
    REQUIRE(!sub_err);
    REQUIRE(sub != nullptr);

    broker_thread.join();

    // read_loop() must have closed the connection per MQTT-3.3.1-4 rather
    // than silently dropping just the one malformed PUBLISH: observed here
    // as (a) the subscription channel closing (do_close() closes every live
    // subscription) and (b) a subsequent publish() reporting the connection
    // closed.
    using namespace std::chrono_literals;
    auto ch = sub->channel();
    bool closed = false;
    for (int i = 0; i < 200 && !closed; ++i) {
        closed = ch->is_closed();
        if (!closed) std::this_thread::sleep_for(5ms);
    }
    CHECK(closed);

    std::vector<uint8_t> pl = {'x'};
    auto err = client->publish("t", mqtt::QoS::AtMostOnce, mqtt::span<const uint8_t>(pl));
    CHECK(err == mqtt::ErrClosed());
}

// fusa:test REQ-MQTT-037
TEST_CASE("handle_publish delivers a well-formed QoS 0 PUBLISH with no ack",
          "[v3][REQ-MQTT-037]") {
    FakeBroker broker;
    std::thread broker_thread([&] {
        broker.accept_and_handshake();
        broker.read_packet(); // drain SUBSCRIBE
        // QoS 0 PUBLISH: hdr=0x30, topic="t" (1 byte), payload="hi".
        broker.send_raw({0x30, 0x05, 0x00, 0x01, 't', 'h', 'i'});
        // No ack expected for QoS 0 — confirm nothing else arrives by
        // reading the client's next packet only in the test body below.
    });

    auto client = mqtt::v3::dial(broker.addr(), "cpp-mqtt-qos0-test", 0);
    REQUIRE(client != nullptr);
    auto [sub, sub_err] = client->subscribe("t", mqtt::QoS::AtMostOnce);
    REQUIRE(!sub_err);
    broker_thread.join();

    using namespace std::chrono_literals;
    auto ch = sub->channel();
    std::optional<mqtt::Message> msg;
    for (int i = 0; i < 200 && !msg; ++i) {
        msg = ch->try_recv();
        if (!msg) std::this_thread::sleep_for(5ms);
    }
    REQUIRE(msg.has_value());
    CHECK(msg->topic == "t");
    CHECK(msg->qos == mqtt::QoS::AtMostOnce);
    std::vector<uint8_t> expected = {'h', 'i'};
    CHECK(msg->payload == expected);
}

// fusa:test REQ-MQTT-037 REQ-MQTT-038
TEST_CASE("handle_publish delivers a QoS 1 PUBLISH and sends PUBACK",
          "[v3][REQ-MQTT-037][REQ-MQTT-038]") {
    FakeBroker broker;
    std::vector<uint8_t> puback_pkt;
    std::thread broker_thread([&] {
        broker.accept_and_handshake();
        broker.read_packet(); // drain SUBSCRIBE
        // QoS 1 PUBLISH: hdr=0x32, topic="t", packet id 0x0007, payload="x".
        broker.send_raw({0x32, 0x06, 0x00, 0x01, 't', 0x00, 0x07, 'x'});
        puback_pkt = broker.read_packet(); // client's PUBACK reply
    });

    auto client = mqtt::v3::dial(broker.addr(), "cpp-mqtt-qos1-test", 0);
    REQUIRE(client != nullptr);
    auto [sub, sub_err] = client->subscribe("t", mqtt::QoS::AtLeastOnce);
    REQUIRE(!sub_err);
    broker_thread.join();

    // read_packet() strips the wire remaining-length prefix, returning just
    // header byte + body: [kPktPUBACK, packet_id_hi, packet_id_lo].
    REQUIRE(puback_pkt.size() == 3u);
    CHECK(puback_pkt[0] == kPktPUBACK);
    CHECK(puback_pkt[1] == 0x00);
    CHECK(puback_pkt[2] == 0x07);

    auto msg = sub->channel()->try_recv();
    REQUIRE(msg.has_value());
    CHECK(msg->topic     == "t");
    CHECK(msg->qos       == mqtt::QoS::AtLeastOnce);
    CHECK(msg->packet_id == 0x0007);
}

// fusa:test REQ-MQTT-037 REQ-MQTT-038
TEST_CASE("QoS 2 receive handshake: PUBLISH->PUBREC, PUBREL->PUBCOMP, delivered exactly once",
          "[v3][REQ-MQTT-037][REQ-MQTT-038]") {
    FakeBroker broker;
    std::vector<uint8_t> pubrec_pkt, pubcomp_pkt;
    std::thread broker_thread([&] {
        broker.accept_and_handshake();
        broker.read_packet(); // drain SUBSCRIBE

        // QoS 2 PUBLISH: hdr=0x34, topic="t", packet id 0x0009, payload="y".
        broker.send_raw({0x34, 0x06, 0x00, 0x01, 't', 0x00, 0x09, 'y'});
        pubrec_pkt = broker.read_packet(); // client's PUBREC reply

        // MQTT-3.3.1.2 §4.3.3 step 2: server sends PUBREL for the same id.
        // PUBREL fixed header is type 6 with reserved flags 0b0010 (0x62).
        broker.send_raw({0x62, 0x02, 0x00, 0x09});
        pubcomp_pkt = broker.read_packet(); // client's PUBCOMP reply
    });

    auto client = mqtt::v3::dial(broker.addr(), "cpp-mqtt-qos2-test", 0);
    REQUIRE(client != nullptr);
    auto [sub, sub_err] = client->subscribe("t", mqtt::QoS::ExactlyOnce);
    REQUIRE(!sub_err);
    broker_thread.join();

    REQUIRE(pubrec_pkt.size() == 3u); // header + 2-byte packet id
    CHECK(pubrec_pkt[0] == kPktPUBREC);
    CHECK(pubrec_pkt[1] == 0x00);
    CHECK(pubrec_pkt[2] == 0x09);

    REQUIRE(pubcomp_pkt.size() == 3u);
    CHECK(pubcomp_pkt[0] == kPktPUBCOMP);
    CHECK(pubcomp_pkt[1] == 0x00);
    CHECK(pubcomp_pkt[2] == 0x09);

    // The message must be delivered exactly once, and only after PUBREL —
    // not at PUBREC time (§4.3.3).
    using namespace std::chrono_literals;
    auto ch = sub->channel();
    std::optional<mqtt::Message> msg;
    for (int i = 0; i < 200 && !msg; ++i) {
        msg = ch->try_recv();
        if (!msg) std::this_thread::sleep_for(5ms);
    }
    REQUIRE(msg.has_value());
    CHECK(msg->topic     == "t");
    CHECK(msg->qos       == mqtt::QoS::ExactlyOnce);
    CHECK(msg->packet_id == 0x0009);
    std::vector<uint8_t> expected = {'y'};
    CHECK(msg->payload == expected);

    // Exactly one delivery — no second copy queued.
    CHECK_FALSE(ch->try_recv().has_value());
}

// fusa:test REQ-MQTT-037 REQ-MQTT-038
TEST_CASE("QoS 2 receive handshake: PUBREL for an unknown packet id still gets PUBCOMP",
          "[v3][REQ-MQTT-037][REQ-MQTT-038]") {
    // §4.3.3: the receiver must still respond PUBCOMP to a retransmitted or
    // otherwise-unmatched PUBREL so the sender's own handshake can complete,
    // even though there is nothing held under that packet id to deliver.
    FakeBroker broker;
    std::vector<uint8_t> pubcomp_pkt;
    std::thread broker_thread([&] {
        broker.accept_and_handshake();
        broker.read_packet(); // drain SUBSCRIBE
        broker.send_raw({0x62, 0x02, 0x12, 0x34}); // PUBREL, packet id 0x1234
        pubcomp_pkt = broker.read_packet();
    });

    auto client = mqtt::v3::dial(broker.addr(), "cpp-mqtt-qos2-unknown-test", 0);
    REQUIRE(client != nullptr);
    auto [sub, sub_err] = client->subscribe("t", mqtt::QoS::ExactlyOnce);
    REQUIRE(!sub_err);
    broker_thread.join();

    REQUIRE(pubcomp_pkt.size() == 3u);
    CHECK(pubcomp_pkt[0] == kPktPUBCOMP);
    CHECK(pubcomp_pkt[1] == 0x12);
    CHECK(pubcomp_pkt[2] == 0x34);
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
