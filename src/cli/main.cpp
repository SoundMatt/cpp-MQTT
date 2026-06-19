// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// Binary cpp-mqtt — RELAY-conformant CLI for the cpp-MQTT library.
// Implements the mandatory RELAY CLI contract (spec §11).
//
// fusa:req REQ-MQTT-061 REQ-MQTT-062 REQ-MQTT-063

#include "convert.hpp"
#include "stream.hpp"
#include <mqtt/mqtt.hpp>
#include <nlohmann/json.hpp>
#include <cstring>
#include <iostream>
#include <string_view>

// Version is injected by CMake via compile definition CPPMQTT_VERSION.
#ifndef CPPMQTT_VERSION
#define CPPMQTT_VERSION "dev"
#endif

static constexpr const char* kToolName    = "cpp-mqtt";
static constexpr const char* kToolVersion = CPPMQTT_VERSION;
static constexpr int         kProtocolInt = 4; // MQTT §3

namespace {

void run_version(int argc, char* argv[]) {
    bool json_out = false;
    for (int i = 0; i < argc - 1; ++i) {
        if (std::strcmp(argv[i], "--format") == 0) {
            std::string_view fmt{argv[i + 1]};
            if (fmt == "json")       { json_out = true; }
            else if (fmt != "text")  { std::cerr << "version: unsupported format\n"; std::exit(2); }
        }
    }
    if (json_out) {
        nlohmann::json j = {
            {"tool",         kToolName},
            {"protocol",     "MQTT"},
            {"protocol_int", kProtocolInt},
            {"version",      kToolVersion},
            {"spec_version", mqtt::kSpecVersion},
            {"language",     "cpp"},
            {"runtime",      "C++17"}
        };
        std::cout << j.dump(4) << "\n";
    } else {
        std::cout << "tool:         " << kToolName      << "\n"
                  << "protocol:     MQTT\n"
                  << "version:      " << kToolVersion   << "\n"
                  << "spec_version: " << mqtt::kSpecVersion << "\n";
    }
}

void run_capabilities() {
    nlohmann::json j = {
        {"kind",                "capabilities"},
        {"tool",                kToolName},
        {"protocol",            "MQTT"},
        {"protocol_int",        kProtocolInt},
        {"version",             kToolVersion},
        {"spec_version",        mqtt::kSpecVersion},
        {"commands",            {"version", "capabilities", "status", "connect",
                                 "convert", "send", "subscribe"}},
        {"transports",          {"tcp"}},
        {"features",            nlohmann::json::array()},
        {"interfaces",          {"IClient", "ISubscription"}},
        {"optional_interfaces", {"IHealthProvider", "IMetricsProvider", "IDrainer"}},
        {"adapt",               true}
    };
    std::cout << j.dump(4) << "\n";
}

void run_status(int argc, char* argv[]) {
    bool json_out = false;
    for (int i = 0; i < argc - 1; ++i) {
        if (std::strcmp(argv[i], "--format") == 0)
            json_out = (std::strcmp(argv[i + 1], "json") == 0);
    }
    if (json_out) {
        nlohmann::json j = {
            {"protocol",  "MQTT"},
            {"tool",      kToolName},
            {"version",   kToolVersion},
            {"healthy",   true},
            {"connected", false},
            {"endpoint",  ""},
            {"details",   nlohmann::json::object()}
        };
        std::cout << j.dump(4) << "\n";
    } else {
        std::cout << "tool:      " << kToolName    << "\n"
                  << "protocol:  MQTT\n"
                  << "version:   " << kToolVersion << "\n"
                  << "healthy:   true\n"
                  << "connected: false\n";
    }
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <command>\n"
                  << "commands: version, capabilities, status, connect, convert, send, subscribe\n";
        return 2;
    }

    const std::string_view cmd{argv[1]};

    if (cmd == "version") {
        run_version(argc - 2, argv + 2);
    } else if (cmd == "capabilities") {
        run_capabilities();
    } else if (cmd == "status") {
        run_status(argc - 2, argv + 2);
    } else if (cmd == "connect") {
        return cppmqtt::cli::run_connect(argc - 2, argv + 2, std::cout, std::cerr);
    } else if (cmd == "convert") {
        return cppmqtt::cli::run_convert(std::cin, std::cout, std::cerr, argc - 2, argv + 2);
    } else if (cmd == "send") {
        return cppmqtt::cli::run_send(std::cin, std::cout, std::cerr, argc - 2, argv + 2);
    } else if (cmd == "subscribe") {
        return cppmqtt::cli::run_subscribe(std::cout, std::cerr, argc - 2, argv + 2);
    } else {
        std::cerr << "unknown command: " << cmd << "\n";
        return 2;
    }
    return 0;
}
