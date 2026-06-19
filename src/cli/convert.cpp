// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// fusa:req REQ-MQTT-065

#include "convert.hpp"
#include "json_relay.hpp"
#include <mqtt/mqtt.hpp>
#include <nlohmann/json.hpp>
#include <cstring>
#include <sstream>
#include <string>

namespace cppmqtt::cli {

namespace {

// validate_message returns the §5 sentinel error name on failure.
// Mirrors go-mqtt convert.go validateMessage().
const char* validate_message(const mqtt::Message& m) {
    if (m.topic.empty()) return "ErrTopicEmpty";
    if (m.qos < mqtt::QoS::AtMostOnce || m.qos > mqtt::QoS::ExactlyOnce)
        return "ErrQoSUnsupported";
    return nullptr;
}

} // namespace

int run_convert(std::istream& in, std::ostream& out, std::ostream& err,
                int argc, char* argv[]) {
    const char* protocol = nullptr;
    const char* format   = "json";

    for (int i = 0; i < argc - 1; ++i) {
        if (std::strcmp(argv[i], "--protocol") == 0) protocol = argv[i + 1];
        if (std::strcmp(argv[i], "--format")   == 0) format   = argv[i + 1];
    }

    if (!protocol) {
        err << "convert: --protocol is required\n";
        return 2;
    }
    // case-insensitive compare
    std::string proto_upper(protocol);
    for (auto& c : proto_upper) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    if (proto_upper != "MQTT") {
        err << "convert: unsupported protocol \"" << protocol << "\" (want MQTT)\n";
        return 2;
    }
    if (std::strcmp(format, "json") != 0) {
        err << "convert: unsupported format \"" << format << "\"\n";
        return 2;
    }

    std::string body((std::istreambuf_iterator<char>(in)),
                      std::istreambuf_iterator<char>());

    mqtt::Message m;
    try {
        nlohmann::json j = nlohmann::json::parse(body);
        m = j.get<mqtt::Message>();
    } catch (const std::exception& e) {
        err << "convert: invalid canonical value: " << e.what() << "\n";
        return 1;
    }

    if (const char* sentinel = validate_message(m)) {
        err << sentinel << "\n";
        return 1;
    }

    relay::Message rm = mqtt::to_relay_message(m);
    rm.timestamp = {};  // normalise timestamp for cross-implementation comparison

    nlohmann::json j = rm;
    out << j.dump(4) << "\n";
    return 0;
}

} // namespace cppmqtt::cli
