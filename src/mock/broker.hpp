// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// broker.hpp — in-process MQTT broker for zero-dependency testing.

#pragma once

#include <mqtt/mqtt.hpp>
#include <chrono>
#include <memory>
#include <string>

namespace mqtt {
namespace mock {

// Broker is an in-process MQTT broker. Create one with new_broker(), then
// connect clients with dial(). Broker is safe for concurrent use.
//
// Broker implements relay::IHealthProvider, relay::IMetricsProvider, and
// relay::IDrainer per RELAY spec §9.
//
// fusa:req REQ-MQTT-022 REQ-MQTT-023 REQ-MQTT-024 REQ-MQTT-032 REQ-MQTT-033
class Broker : public IHealthProvider, public IMetricsProvider, public IDrainer {
public:
    virtual ~Broker() = default;

    // fusa:req REQ-MQTT-022
    relay::Health health() const override = 0;

    // fusa:req REQ-MQTT-023
    relay::Metrics metrics() const override = 0;

    // fusa:req REQ-MQTT-024
    std::error_code close_with_drain(std::chrono::milliseconds timeout) override = 0;

    // dial() creates and returns a new IClient connected to this broker.
    virtual std::shared_ptr<IClient> dial() = 0;
};

// new_broker() creates an in-process Broker ready for use.
// fusa:req REQ-MQTT-022 REQ-MQTT-023 REQ-MQTT-024
std::shared_ptr<Broker> new_broker();

} // namespace mock
} // namespace mqtt
