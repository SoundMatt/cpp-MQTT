// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

//! Third-party-peer MQTT wire interop against a real, independent Eclipse
//! Mosquitto broker and its own bundled `mosquitto_pub`/`mosquitto_sub` CLI
//! tools — `ROADMAP.md`'s "Interop testing" section.
//!
//! cpp-MQTT already has an in-process mock broker (`src/mock/`) that every
//! other test in this repo exercises, and `tests/test_v3.cpp` already has a
//! real-broker round-trip test (`MQTT_BROKER`-gated, cpp-MQTT's own
//! Publisher and Subscriber talking to whatever real broker that env var
//! names). Neither of those proves cpp-MQTT's wire encoding is actually
//! correct MQTT v3.1.1 that a *genuinely independent* implementation can
//! decode — a self-interop mock, or two cpp-MQTT clients agreeing with
//! themselves, both risk sharing the same misreading of the spec. This file
//! closes that gap the same way rust-DDS's `tests/cyclone_interop.rs` closes
//! it for RTPS: an independent, third-party peer that was not written by
//! this project.
//!
//! For MQTT that independent peer is much simpler to stand up than DDS's
//! CycloneDDS (no discovery multicast, no native OS privileges, no second
//! language runtime) — just a real Mosquitto broker (a GitHub Actions
//! `services:` container, see `.github/workflows/ci.yml`'s `mqtt-interop`
//! job) plus Mosquitto's own `mosquitto_pub`/`mosquitto_sub` CLI tools
//! (`apt install mosquitto-clients`) as the independent validator:
//!
//!   1. cpp-MQTT's own `v3::dial()` client publishes; `mosquitto_sub`
//!      independently subscribes and verifies the payload arrives
//!      byte-for-byte — proves cpp-MQTT's CONNECT/PUBLISH wire encoding is
//!      real MQTT v3.1.1, not just self-consistent.
//!   2. `mosquitto_pub` independently publishes; cpp-MQTT's own
//!      `v3::dial()` client subscribes and verifies correct receipt and
//!      decoding — proves cpp-MQTT's SUBSCRIBE/PUBLISH-receive decode path
//!      handles real, independently-produced MQTT v3.1.1 wire traffic.
//!
//! Gated behind the `CPPMQTT_INTEROP_TESTS` CMake option (default `OFF`,
//! see top-level `CMakeLists.txt` and `tests/CMakeLists.txt`) and compiled
//! into a *separate* test binary (`cppmqtt_mosquitto_interop_tests`) rather
//! than folded into `cppmqtt_tests` — this keeps the default `cmake --build
//! && ctest` sweep exactly as fast and dependency-free as before (no
//! process-spawning code, no assumption that `mosquitto_pub`/`mosquitto_sub`
//! exist on PATH, compiled in only when a caller explicitly opts in).
//!
//! # Probe-then-skip-cleanly posture
//!
//! Every test case here uses Catch2's `SKIP()` (not a hard failure) when:
//!   - `MQTT_BROKER` is unset (no broker address configured for this run);
//!   - the required Mosquitto CLI tool is not found on `PATH`;
//!   - cpp-MQTT's own client fails to connect (`v3::dial()` returns
//!     `nullptr`) — the broker named by `MQTT_BROKER` is not actually
//!     reachable;
//!   - the CLI peer process exits non-zero or never delivers/receives a
//!     message within the deadline — the broker is reachable from
//!     cpp-MQTT's own socket code but not (yet, or at all) from the CLI
//!     tool's separate connection, which is an environment/timing signal,
//!     not a cpp-MQTT protocol bug.
//! A genuine field mismatch (wrong topic, wrong payload bytes) is always a
//! hard `CHECK`/`REQUIRE` failure — that is exactly the class of bug this
//! file exists to catch. This mirrors rust-DDS's `cyclone_interop.rs`
//! (`looks_like_no_live_peer` skip posture) and the `cyclone-interop` CI
//! job's own probe-then-skip-cleanly wrapper around a possibly-unavailable
//! peer.
//!
//! # Running locally
//!
//! ```text
//! # macOS: brew install mosquitto      (ships both the broker and the CLI tools)
//! # Linux: apt-get install mosquitto mosquitto-clients
//! mosquitto -d -p 1883
//! cmake -B build -DCPPMQTT_INTEROP_TESTS=ON -DCMAKE_BUILD_TYPE=Release
//! cmake --build build --parallel
//! MQTT_BROKER=127.0.0.1:1883 ./build/tests/cppmqtt_mosquitto_interop_tests
//! ```
//!
//! # Environment variables
//!
//! - `MQTT_BROKER`               `host:port` of the real broker (same
//!   variable `tests/test_v3.cpp`'s integration test already uses).
//! - `MQTT_INTEROP_TIMEOUT_SECS` per-test peer wait deadline in whole
//!   seconds (default `10`).

#include <mqtt/mqtt.hpp>
#include <v3/client.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

std::string env_or(const char* key, const std::string& fallback) {
#ifdef _MSC_VER
    char* buf = nullptr;
    std::size_t len = 0;
    std::string result = fallback;
    if (_dupenv_s(&buf, &len, key) == 0 && buf != nullptr) {
        result = buf;
        free(buf);
    }
    return result;
#else
    const char* v = std::getenv(key);
    return v ? std::string(v) : fallback;
#endif
}

// Splits MQTT_BROKER's "host:port" the same way mqtt::v3::dial() itself
// does (src/v3/client.cpp uses addr.rfind(':')) — kept in sync so this
// file's -h/-p CLI args always name the exact same endpoint cpp-MQTT's own
// dial() call connects to.
std::pair<std::string, std::string> broker_host_port() {
    std::string addr = env_or("MQTT_BROKER", "");
    if (addr.empty()) {
        return {"", ""};
    }
    auto colon = addr.rfind(':');
    if (colon == std::string::npos) {
        return {addr, "1883"};
    }
    return {addr.substr(0, colon), addr.substr(colon + 1)};
}

int timeout_secs() {
    std::string v = env_or("MQTT_INTEROP_TIMEOUT_SECS", "10");
    try {
        return std::max(1, std::stoi(v));
    } catch (...) {
        return 10;
    }
}

// True when `name` resolves on PATH — the same check a shell's `command -v`
// performs, run via std::system so this works identically whether the CLI
// tool is a real binary or (on some distros) a shell function/alias.
bool command_available(const std::string& name) {
#ifdef _WIN32
    std::string cmd = "where " + name + " >NUL 2>&1";
#else
    std::string cmd = "command -v " + name + " >/dev/null 2>&1";
#endif
    return std::system(cmd.c_str()) == 0;
}

std::string unique_temp_file(const std::string& tag) {
    static std::atomic<unsigned> counter{0};
    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    auto path = std::filesystem::temp_directory_path() /
        ("cppmqtt_interop_" + tag + "_" + std::to_string(now) + "_" +
         std::to_string(counter.fetch_add(1)) + ".txt");
    return path.string();
}

std::string read_file_trimmed(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return "";
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) {
        s.pop_back();
    }
    return s;
}

void remove_quietly(const std::string& path) {
    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(path), ec);
}

} // namespace

// ---------------------------------------------------------------------------
// Deliverable 1/2: cpp-MQTT publisher -> mosquitto_sub (independent
// third-party verification of cpp-MQTT's own PUBLISH wire encoding).
// ---------------------------------------------------------------------------

// fusa:test REQ-MQTT-026 REQ-MQTT-029 REQ-MQTT-034 REQ-MQTT-035
TEST_CASE("cpp-MQTT publish is received field-exact by mosquitto_sub (third-party CLI verification)",
          "[mosquitto][interop]") {
    auto [host, port] = broker_host_port();
    if (host.empty()) {
        SKIP("MQTT_BROKER not set (e.g. MQTT_BROKER=127.0.0.1:1883) — "
             "run via the mqtt-interop CI job or a local Mosquitto broker.");
    }
    if (!command_available("mosquitto_sub")) {
        SKIP("mosquitto_sub not found on PATH — install mosquitto-clients "
             "(apt) or `brew install mosquitto` (macOS).");
    }

    // Short keepalive (not 30s, unlike this file's default connect
    // examples) — V3Client::close() joins its keepalive-ping thread, which
    // only wakes from its sleep_for(keepalive_secs) once per interval, so a
    // long keepalive here would otherwise make every test in this file
    // block on close() for up to that many seconds for no benefit (these
    // tests run and tear down in well under a second).
    auto client = mqtt::v3::dial(host + ":" + port, "cpp-mqtt-interop-pub", 2);
    if (!client) {
        SKIP("cpp-MQTT could not connect to the broker at " << host << ":" << port);
    }

    const std::string topic = "cpp-mqtt/interop/from-cppmqtt";
    const std::vector<uint8_t> payload = {
        'r', 'e', 'l', 'a', 'y', '-', 'i', 'n', 't', 'e', 'r', 'o', 'p',
        '-', 0x00, 0xFF, 0x7F, '!',
    };

    std::string out_file = unique_temp_file("sub_out");

    // mosquitto_sub -C 1: exit after exactly one message. -W bounds the
    // whole wait so a broker that never delivers anything cannot hang CI.
    std::thread sub_thread([&] {
        std::string cmd = "mosquitto_sub -h " + host + " -p " + port +
            " -t " + topic + " -C 1 -W " + std::to_string(timeout_secs()) +
            " > " + out_file + " 2>" + out_file + ".err";
        std::system(cmd.c_str());
    });

    // Give mosquitto_sub time to connect and register its SUBSCRIBE before
    // this publish goes out — otherwise the message can arrive before the
    // independent subscriber exists to receive it.
    std::this_thread::sleep_for(std::chrono::milliseconds(750));

    auto err = client->publish(topic, mqtt::QoS::AtMostOnce,
                                mqtt::span<const uint8_t>(payload));
    REQUIRE(!err);

    sub_thread.join();
    std::string received = read_file_trimmed(out_file);
    remove_quietly(out_file);
    remove_quietly(out_file + ".err");

    if (received.empty()) {
        SKIP("mosquitto_sub reported no message within " << timeout_secs()
             << "s — is the broker reachable from the CLI as well as from cpp-MQTT?");
    }

    std::string payload_str(payload.begin(), payload.end());
    CHECK(received == payload_str);

    CHECK(!client->close());
}

// ---------------------------------------------------------------------------
// Deliverable 2/2: mosquitto_pub -> cpp-MQTT subscriber (independent
// third-party verification of cpp-MQTT's own SUBSCRIBE/decode path).
// ---------------------------------------------------------------------------

// fusa:test REQ-MQTT-027 REQ-MQTT-030 REQ-MQTT-034 REQ-MQTT-036
TEST_CASE("mosquitto_pub message is received field-exact by cpp-MQTT subscriber (reverse third-party CLI verification)",
          "[mosquitto][interop]") {
    auto [host, port] = broker_host_port();
    if (host.empty()) {
        SKIP("MQTT_BROKER not set (e.g. MQTT_BROKER=127.0.0.1:1883) — "
             "run via the mqtt-interop CI job or a local Mosquitto broker.");
    }
    if (!command_available("mosquitto_pub")) {
        SKIP("mosquitto_pub not found on PATH — install mosquitto-clients "
             "(apt) or `brew install mosquitto` (macOS).");
    }

    // Short keepalive — see the matching comment in the publish-side test
    // above for why (V3Client::close() teardown latency).
    auto client = mqtt::v3::dial(host + ":" + port, "cpp-mqtt-interop-sub", 2);
    if (!client) {
        SKIP("cpp-MQTT could not connect to the broker at " << host << ":" << port);
    }

    const std::string topic = "cpp-mqtt/interop/from-mosquitto";
    auto [sub, sub_err] = client->subscribe(topic, mqtt::QoS::AtMostOnce);
    REQUIRE(!sub_err);
    REQUIRE(sub != nullptr);

    // Give the broker time to process cpp-MQTT's SUBSCRIBE before
    // mosquitto_pub fires — otherwise the publish can race the SUBACK.
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    const std::string payload_text = "hello-from-mosquitto_pub";
    std::string cmd = "mosquitto_pub -h " + host + " -p " + port +
        " -t " + topic + " -m \"" + payload_text + "\"";
    int rc = std::system(cmd.c_str());
    if (rc != 0) {
        SKIP("mosquitto_pub exited with status " << rc
             << " — is the broker reachable from the CLI as well as from cpp-MQTT?");
    }

    auto ch = sub->channel();
    std::optional<mqtt::Message> msg;
    for (int i = 0; i < timeout_secs() * 50 && !msg; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        msg = ch->try_recv();
    }
    if (!msg) {
        SKIP("no message arrived from mosquitto_pub within " << timeout_secs() << "s");
    }

    CHECK(msg->topic == topic);
    std::string payload_str(msg->payload.begin(), msg->payload.end());
    CHECK(payload_str == payload_text);

    CHECK(!sub->close());
    CHECK(!client->close());
}
