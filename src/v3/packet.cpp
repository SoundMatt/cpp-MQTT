// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// packet.cpp — MQTT v3.1.1 packet encode/decode.

// fusa:req REQ-MQTT-034 REQ-MQTT-035 REQ-MQTT-036 REQ-MQTT-037 REQ-MQTT-038

#include "packet.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace mqtt {
namespace v3 {

// ── Helpers ───────────────────────────────────────────────────────────────────

static std::vector<uint8_t> encode_u16(uint16_t n) {
    return { static_cast<uint8_t>(n >> 8), static_cast<uint8_t>(n & 0xFF) };
}

static std::vector<uint8_t> encode_str(const std::string& s) {
    std::vector<uint8_t> buf;
    buf.reserve(2 + s.size());
    buf.push_back(static_cast<uint8_t>(s.size() >> 8));
    buf.push_back(static_cast<uint8_t>(s.size() & 0xFF));
    for (char c : s) buf.push_back(static_cast<uint8_t>(c));
    return buf;
}

static std::vector<uint8_t> encode_bytes(const std::vector<uint8_t>& b) {
    std::vector<uint8_t> out;
    out.reserve(2 + b.size());
    out.push_back(static_cast<uint8_t>(b.size() >> 8));
    out.push_back(static_cast<uint8_t>(b.size() & 0xFF));
    out.insert(out.end(), b.begin(), b.end());
    return out;
}

// Assemble packet: fixed header byte + variable-length body.
static std::vector<uint8_t> make_packet(uint8_t header,
                                         const std::vector<uint8_t>& body) {
    auto vl  = encode_varlen(static_cast<int>(body.size()));
    std::vector<uint8_t> pkt;
    pkt.reserve(1 + vl.size() + body.size());
    pkt.push_back(header);
    pkt.insert(pkt.end(), vl.begin(), vl.end());
    pkt.insert(pkt.end(), body.begin(), body.end());
    return pkt;
}

static void append(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

// ── Variable-length encoding ──────────────────────────────────────────────────

std::vector<uint8_t> encode_varlen(int n) {
    if (n == 0) return {0};
    std::vector<uint8_t> buf;
    while (n > 0) {
        uint8_t b = static_cast<uint8_t>(n % 128);
        n /= 128;
        if (n > 0) b |= 0x80;
        buf.push_back(b);
    }
    return buf;
}

int decode_varlen(const uint8_t* buf, std::size_t len, std::size_t* pos) {
    int multiplier = 1;
    int value      = 0;
    for (int i = 0; i < 4; ++i) {
        if (*pos >= len) return -1;
        uint8_t b = buf[(*pos)++];
        value    += (b & 0x7F) * multiplier;
        if ((b & 0x80) == 0) return value;
        multiplier *= 128;
    }
    return -1; // malformed
}

// ── Packet builders ───────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-034
std::vector<uint8_t> build_connect(const std::string& client_id,
                                   uint16_t keepalive_secs,
                                   const Will* will) {
    // Connect flags: CleanSession=1 (bit 1).
    uint8_t connect_flags = 0x02; // CleanSession=1
    if (will) {
        connect_flags |= 0x04; // will flag
        connect_flags |= static_cast<uint8_t>(static_cast<int>(will->qos) << 3);
        if (will->retain) connect_flags |= 0x20;
    }

    std::vector<uint8_t> body = {
        0x00, 0x04, 'M', 'Q', 'T', 'T', // protocol name
        0x04,                             // protocol level = 3.1.1
        connect_flags,
        static_cast<uint8_t>(keepalive_secs >> 8),
        static_cast<uint8_t>(keepalive_secs & 0xFF)
    };

    // Payload: client ID
    append(body, encode_str(client_id));

    // Will topic + payload if set
    if (will) {
        append(body, encode_str(will->topic));
        append(body, encode_bytes(will->payload));
    }

    return make_packet(kPktCONNECT, body);
}

// fusa:req REQ-MQTT-035
std::vector<uint8_t> build_publish(const std::string& topic,
                                   const std::vector<uint8_t>& payload,
                                   uint8_t qos,
                                   bool retain,
                                   uint16_t packet_id) {
    uint8_t header = kPktPUBLISH | static_cast<uint8_t>(qos << 1);
    if (retain) header |= 0x01;

    std::vector<uint8_t> body;
    append(body, encode_str(topic));
    if (qos > 0) {
        append(body, encode_u16(packet_id));
    }
    body.insert(body.end(), payload.begin(), payload.end());
    return make_packet(header, body);
}

// fusa:req REQ-MQTT-036
std::vector<uint8_t> build_subscribe(const std::string& filter,
                                     uint8_t qos,
                                     uint16_t packet_id) {
    std::vector<uint8_t> body;
    append(body, encode_u16(packet_id));
    append(body, encode_str(filter));
    body.push_back(qos);
    return make_packet(kPktSUBSCRIBE, body);
}

std::vector<uint8_t> build_unsubscribe(const std::string& filter,
                                       uint16_t packet_id) {
    std::vector<uint8_t> body;
    append(body, encode_u16(packet_id));
    append(body, encode_str(filter));
    return make_packet(kPktUNSUBSCRIBE, body);
}

std::vector<uint8_t> build_puback(uint16_t packet_id) {
    return make_packet(kPktPUBACK, encode_u16(packet_id));
}

std::vector<uint8_t> build_pubrec(uint16_t packet_id) {
    return make_packet(kPktPUBREC, encode_u16(packet_id));
}

std::vector<uint8_t> build_pubrel(uint16_t packet_id) {
    return make_packet(kPktPUBREL, encode_u16(packet_id));
}

std::vector<uint8_t> build_pubcomp(uint16_t packet_id) {
    return make_packet(kPktPUBCOMP, encode_u16(packet_id));
}

const std::vector<uint8_t> kPingReq   = {kPktPINGREQ,    0x00};
const std::vector<uint8_t> kDisconnect = {kPktDISCONNECT, 0x00};

} // namespace v3
} // namespace mqtt
