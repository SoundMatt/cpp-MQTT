// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can download one at http://mozilla.org/MPL/2.0/.

// fusa:req REQ-MQTT-064 REQ-MQTT-066 REQ-MQTT-067
// fusa:file-suppress LINT004 — CLI entry; std::exit() is the intended SIGINT path

#include "stream.hpp"
#include "json_relay.hpp"
#include <mqtt/mqtt.hpp>
#include <v3/client.hpp>
#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

namespace cppmqtt::cli {

namespace {

static std::atomic<bool> g_interrupted{false};
extern "C" void sigint_handler(int) {
    g_interrupted.store(true, std::memory_order_relaxed);
}

const char* env_or(const char* env_name, const char* fallback) {
    const char* v = std::getenv(env_name);
    return (v && *v) ? v : fallback;
}

std::string flag_value(int argc, char* argv[], const char* name, const char* def = "") {
    for (int i = 0; i < argc - 1; ++i) {
        if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
    }
    return def;
}

std::string broker_endpoint(const std::string& flag_val) {
    if (!flag_val.empty()) return flag_val;
    return env_or("MQTT_BROKER", "localhost:1883");
}

} // namespace

int run_connect(int argc, char* argv[], std::ostream& out, std::ostream& err) {
    if (argc > 0 && std::strcmp(argv[0], "--help") == 0) {
        out << "usage: cpp-mqtt connect <endpoint> [--timeout duration]\n";
        return 0;
    }

    std::string endpoint;
    for (int i = 0; i < argc; ++i) {
        if (argv[i][0] != '-') { endpoint = argv[i]; break; }
        if (std::strcmp(argv[i], "--timeout") == 0) { ++i; continue; } // not yet implemented
    }
    if (endpoint.empty()) endpoint = broker_endpoint("");

    auto client = mqtt::v3::dial(endpoint);
    if (!client) {
        err << "connect: failed to connect to " << endpoint << "\n";
        return 1;
    }
    out << "connected: " << endpoint << "\n";
    (void)client->close();
    return 0;
}

// send --format json reads relay::Message NDJSON from stdin and publishes each.
static int send_stream(std::istream& in, std::ostream& err,
                       std::shared_ptr<mqtt::IClient> client) {
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        relay::Message rm;
        try {
            rm = nlohmann::json::parse(line).get<relay::Message>();
        } catch (const std::exception& e) {
            err << "send: invalid relay.Message line: " << e.what() << "\n";
            return 1;
        }
        auto [m, conv_err] = mqtt::from_relay_message(rm);
        if (conv_err) {
            err << "send: from_relay_message: " << conv_err.message() << "\n";
            return 1;
        }
        auto pub_err = client->publish(m.topic, m.qos, m.payload);
        if (pub_err) {
            err << "send: publish: " << pub_err.message() << "\n";
            return 1;
        }
    }
    return 0;
}

int run_send(std::istream& in, std::ostream& /*out*/, std::ostream& err,
             int argc, char* argv[]) {
    std::string format   = flag_value(argc, argv, "--format", "text");
    std::string endpoint = broker_endpoint(flag_value(argc, argv, "--endpoint"));
    std::string topic    = flag_value(argc, argv, "--topic");
    std::string payload  = flag_value(argc, argv, "--payload");
    std::string qos_str  = flag_value(argc, argv, "--qos", "0");

    int qos_int = 0;
    try { qos_int = std::stoi(qos_str); } catch (...) {}
    if (qos_int < 0 || qos_int > 2) {
        err << "send: invalid --qos " << qos_str << " (want 0, 1, or 2)\n";
        return 2;
    }

    auto client = mqtt::v3::dial(endpoint);
    if (!client) {
        err << "send: connect to " << endpoint << " failed\n";
        return 1;
    }

    int rc = 0;
    if (format == "json") {
        rc = send_stream(in, err, client);
    } else {
        if (topic.empty()) {
            err << "send: --topic is required (or use --format json for the streaming sink)\n";
            (void)client->close();
            return 2;
        }
        std::vector<uint8_t> pl(payload.begin(), payload.end());
        auto pub_err = client->publish(topic, static_cast<mqtt::QoS>(qos_int), pl);
        if (pub_err) {
            err << "send: publish: " << pub_err.message() << "\n";
            rc = 1;
        }
    }
    (void)client->close();
    return rc;
}

int run_subscribe(std::ostream& out, std::ostream& err, int argc, char* argv[]) {
    std::string format   = flag_value(argc, argv, "--format", "json");
    std::string endpoint = broker_endpoint(flag_value(argc, argv, "--endpoint"));
    std::string topic    = flag_value(argc, argv, "--topic", "#");
    std::string qos_str  = flag_value(argc, argv, "--qos", "0");
    std::string cnt_str  = flag_value(argc, argv, "--count", "0");

    if (format != "json") {
        err << "subscribe: unsupported format \"" << format << "\"\n";
        return 2;
    }

    int qos_int = 0;
    try { qos_int = std::stoi(qos_str); } catch (...) {}
    if (qos_int < 0 || qos_int > 2) {
        err << "subscribe: invalid --qos " << qos_str << " (want 0, 1, or 2)\n";
        return 2;
    }

    int count = 0;
    try { count = std::stoi(cnt_str); } catch (...) {}

    auto client = mqtt::v3::dial(endpoint);
    if (!client) {
        err << "subscribe: connect to " << endpoint << " failed\n";
        return 1;
    }

    auto [sub, sub_err] = client->subscribe(topic, static_cast<mqtt::QoS>(qos_int));
    if (sub_err || !sub) {
        err << "subscribe: " << sub_err.message() << "\n";
        (void)client->close();
        return 1;
    }

    // Install SIGINT handler and watcher thread to unblock recv() on Ctrl-C.
    g_interrupted.store(false, std::memory_order_relaxed);
    std::signal(SIGINT, sigint_handler);
    auto chan = sub->channel();
    std::atomic<bool> loop_running{true};
    std::thread watcher([&loop_running, chan]() {
        while (loop_running.load(std::memory_order_relaxed) &&
               !g_interrupted.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        chan->close(); // wake blocked recv()
    });

    int rc = 0;
    int n  = 0;
    for (;;) {
        auto msg = chan->recv();
        if (!msg) break;
        relay::Message rm = mqtt::to_relay_message(*msg);
        nlohmann::json j = rm;
        out << j.dump() << "\n";
        ++n;
        if (count > 0 && n >= count) break;
    }

    loop_running.store(false, std::memory_order_relaxed);
    g_interrupted.store(true, std::memory_order_relaxed); // unblock watcher
    watcher.join();

    (void)sub->close();
    (void)client->close();
    return rc;
}

} // namespace cppmqtt::cli
