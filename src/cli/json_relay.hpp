// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// json_relay.hpp — JSON serialisation helpers for relay::Message and mqtt::Message.
// Uses nlohmann/json ADL (to_json / from_json in the correct namespace).
// Payload is base64-encoded to match Go's []byte JSON encoding.

#pragma once

#include <mqtt/mqtt.hpp>
#include <mqtt/relay.hpp>
#include <nlohmann/json.hpp>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

// ── Base64 ────────────────────────────────────────────────────────────────────

namespace cppmqtt::cli {

static const char kB64Chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

inline std::string b64_encode(const std::vector<uint8_t>& data) {
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    uint32_t buf = 0;
    int bits = 0;
    for (uint8_t b : data) {
        buf = (buf << 8) | b;
        bits += 8;
        if (bits >= 6) { bits -= 6; out += kB64Chars[(buf >> bits) & 0x3F]; }
        if (bits >= 6) { bits -= 6; out += kB64Chars[(buf >> bits) & 0x3F]; }
    }
    if (bits > 0) {
        out += kB64Chars[(buf << (6 - bits)) & 0x3F];
        while (out.size() % 4) out += '=';
    }
    return out;
}

inline int b64_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

inline std::vector<uint8_t> b64_decode(const std::string& s) {
    std::vector<uint8_t> out;
    out.reserve(s.size() * 3 / 4);
    uint32_t buf = 0;
    int bits = 0;
    for (char c : s) {
        if (c == '=') break;
        int v = b64_val(c);
        if (v < 0) continue;
        buf = (buf << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((buf >> bits) & 0xFF));
        }
    }
    return out;
}

// ── Timestamp formatting ──────────────────────────────────────────────────────
//
// RELAY spec §4.1 / §18.2: timestamp is RFC 3339 nanosecond (Go's
// time.RFC3339Nano). format_timestamp()/parse_timestamp() preserve
// sub-second precision so round-tripping through `convert`/`send`/
// `subscribe --format json` doesn't silently truncate to whole seconds.

inline std::string format_timestamp(std::chrono::system_clock::time_point tp) {
    // Default-constructed time_point (epoch) is serialised as Go's zero time
    // so relay interop normalisation is consistent across implementations.
    if (tp == std::chrono::system_clock::time_point{}) {
        return "0001-01-01T00:00:00Z";
    }

    auto since_epoch = tp.time_since_epoch();
    auto secs        = std::chrono::duration_cast<std::chrono::seconds>(since_epoch);
    auto nanos       = std::chrono::duration_cast<std::chrono::nanoseconds>(since_epoch - secs).count();
    if (nanos < 0) {
        // Sub-second remainder must stay non-negative for time_points before
        // the epoch (duration_cast toward zero can leave it negative).
        nanos += 1000000000LL;
        secs  -= std::chrono::seconds(1);
    }

    auto t = static_cast<std::time_t>(secs.count());
    struct tm tm_val;
#ifdef _WIN32
    gmtime_s(&tm_val, &t);
#else
    gmtime_r(&t, &tm_val);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm_val);

    char out[48];
    std::snprintf(out, sizeof(out), "%s.%09lldZ", buf, static_cast<long long>(nanos));
    return out;
}

inline std::chrono::system_clock::time_point parse_timestamp(const std::string& s) {
    if (s.empty() || s == "0001-01-01T00:00:00Z") {
        return std::chrono::system_clock::time_point{};
    }
    struct tm tm_val = {};
    std::istringstream ss(s);
    ss >> std::get_time(&tm_val, "%Y-%m-%dT%H:%M:%S");
    if (ss.fail()) return std::chrono::system_clock::time_point{};

    // Optional ".NNNNNNNNN" fractional-second component (1-9 digits, per
    // RFC 3339 — Go's RFC3339Nano always emits 9, but accept any length).
    long long nanos = 0;
    if (ss.peek() == '.') {
        ss.get();
        std::string frac;
        while (true) {
            int c = ss.peek();
            if (c == std::char_traits<char>::eof() || !std::isdigit(c)) break;
            frac += static_cast<char>(ss.get());
        }
        if (!frac.empty()) {
            while (frac.size() < 9) frac += '0';
            if (frac.size() > 9) frac.resize(9);
            nanos = std::stoll(frac);
        }
    }

#ifdef _WIN32
    auto t = _mkgmtime(&tm_val);
#else
    auto t = timegm(&tm_val);
#endif
    auto tp = std::chrono::system_clock::from_time_t(t);
    tp += std::chrono::duration_cast<std::chrono::system_clock::duration>(
        std::chrono::nanoseconds(nanos));
    return tp;
}

} // namespace cppmqtt::cli

// ── nlohmann ADL: relay::Message ─────────────────────────────────────────────

namespace relay {

inline void to_json(nlohmann::json& j, const Message& m) {
    j["protocol"]  = static_cast<int>(m.protocol);
    j["version"]   = {{"major", m.version.major}, {"minor", m.version.minor}, {"patch", m.version.patch}};
    j["id"]        = m.id;
    j["payload"]   = cppmqtt::cli::b64_encode(m.payload);
    j["timestamp"] = cppmqtt::cli::format_timestamp(m.timestamp);
    if (m.seq) j["seq"] = m.seq;
    if (!m.meta.empty()) j["meta"] = m.meta;
}

inline void from_json(const nlohmann::json& j, Message& m) {
    m.protocol = static_cast<Protocol>(j.value("protocol", 0));
    if (j.contains("version")) {
        auto& v = j["version"];
        m.version.major = v.value("major", 0);
        m.version.minor = v.value("minor", 0);
        m.version.patch = v.value("patch", 0);
    }
    m.id      = j.value("id", "");
    m.payload = cppmqtt::cli::b64_decode(j.value("payload", ""));
    m.timestamp = cppmqtt::cli::parse_timestamp(j.value("timestamp", ""));
    m.seq     = j.value("seq", uint64_t{0});
    if (j.contains("meta") && j["meta"].is_object()) {
        for (auto& [k, v] : j["meta"].items()) {
            m.meta[k] = v.get<std::string>();
        }
    }
}

} // namespace relay

// ── nlohmann ADL: mqtt::Message ──────────────────────────────────────────────

namespace mqtt {

inline void to_json(nlohmann::json& j, const Message& m) {
    j["topic"]    = m.topic;
    j["payload"]  = cppmqtt::cli::b64_encode(m.payload);
    j["qos"]      = static_cast<int>(m.qos);
    if (m.retained)    j["retained"]   = m.retained;
    if (m.packet_id)   j["packet_id"]  = m.packet_id;
}

inline void from_json(const nlohmann::json& j, Message& m) {
    m.topic    = j.value("topic", "");
    m.payload  = cppmqtt::cli::b64_decode(j.value("payload", ""));
    m.qos      = static_cast<QoS>(j.value("qos", 0));
    m.retained = j.value("retained", false);
    m.packet_id = j.value("packet_id", uint16_t{0});
}

} // namespace mqtt
