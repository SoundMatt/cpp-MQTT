// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// packet.hpp — MQTT v3.1.1 packet encode/decode declarations.

// fusa:req REQ-MQTT-034 REQ-MQTT-035 REQ-MQTT-036

#pragma once

#include <mqtt/mqtt.hpp>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#  include <winsock2.h>
#  pragma comment(lib, "ws2_32.lib")
#else
#  include <sys/types.h>
#endif

namespace mqtt {
namespace v3 {

// MQTT v3.1.1 fixed-header packet type constants.
constexpr uint8_t kPktCONNECT     = 0x10;
constexpr uint8_t kPktCONNACK     = 0x20;
constexpr uint8_t kPktPUBLISH     = 0x30;
constexpr uint8_t kPktPUBACK      = 0x40;
constexpr uint8_t kPktPUBREC      = 0x50;
constexpr uint8_t kPktPUBREL      = 0x62; // type 6 + reserved flags 0b0010
constexpr uint8_t kPktPUBCOMP     = 0x70;
constexpr uint8_t kPktSUBSCRIBE   = 0x82; // type 8 + reserved flags 0b0010
constexpr uint8_t kPktSUBACK      = 0x90;
constexpr uint8_t kPktUNSUBSCRIBE = 0xA2; // type 10 + reserved flags 0b0010
constexpr uint8_t kPktUNSUBACK    = 0xB0;
constexpr uint8_t kPktPINGREQ     = 0xC0;
constexpr uint8_t kPktPINGRESP    = 0xD0;
constexpr uint8_t kPktDISCONNECT  = 0xE0;

// Will holds last-will-and-testament parameters.
struct Will {
    std::string          topic;
    std::vector<uint8_t> payload;
    QoS                  qos{QoS::AtMostOnce};
    bool                 retain{false};
};

// ── Packet builders ───────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-034
std::vector<uint8_t> build_connect(const std::string& client_id,
                                   uint16_t keepalive_secs,
                                   const Will* will = nullptr);

// fusa:req REQ-MQTT-035
std::vector<uint8_t> build_publish(const std::string& topic,
                                   const std::vector<uint8_t>& payload,
                                   uint8_t qos,
                                   bool retain,
                                   uint16_t packet_id);

// fusa:req REQ-MQTT-036
std::vector<uint8_t> build_subscribe(const std::string& filter,
                                     uint8_t qos,
                                     uint16_t packet_id);

std::vector<uint8_t> build_unsubscribe(const std::string& filter,
                                       uint16_t packet_id);

std::vector<uint8_t> build_puback(uint16_t packet_id);
std::vector<uint8_t> build_pubrec(uint16_t packet_id);
std::vector<uint8_t> build_pubrel(uint16_t packet_id);
std::vector<uint8_t> build_pubcomp(uint16_t packet_id);

extern const std::vector<uint8_t> kPingReq;
extern const std::vector<uint8_t> kDisconnect;

// ── Variable-length encoding ──────────────────────────────────────────────────

std::vector<uint8_t> encode_varlen(int n);
// Returns -1 on error; advances *pos.
int decode_varlen(const uint8_t* buf, std::size_t len, std::size_t* pos);

} // namespace v3
} // namespace mqtt
