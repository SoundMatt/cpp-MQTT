// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// client.hpp — MQTT v3.1.1 TCP client public API.

#pragma once

#include <mqtt/mqtt.hpp>
#include <memory>
#include <string>

namespace mqtt {
namespace v3 {

// dial connects to an MQTT v3.1.1 broker at addr ("host:port") and performs
// the CONNECT/CONNACK handshake. Returns nullptr on failure.
//
// fusa:req REQ-MQTT-034 REQ-MQTT-035 REQ-MQTT-036 REQ-MQTT-037 REQ-MQTT-038
std::shared_ptr<IClient> dial(const std::string& addr,
                              const std::string& client_id = "cpp-mqtt",
                              uint16_t keepalive_secs = 30);

} // namespace v3
} // namespace mqtt
