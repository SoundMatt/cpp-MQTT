// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// mqtt.hpp — MQTT-specific types, interfaces, and helpers.
// RELAY spec v1.10 compliant.

#pragma once

#include "relay.hpp"
#include "channel.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

// C++17 span shim — use std::span in C++20+, a lightweight view otherwise.
#if defined(__cpp_lib_span) && __cpp_lib_span >= 202002L
#include <span>
namespace mqtt { template<typename T> using span = std::span<T>; }
#else
namespace mqtt {
template<typename T>
struct span {
    T const* data_{};
    std::size_t size_{};

    span() noexcept = default;
    span(T const* d, std::size_t s) noexcept : data_(d), size_(s) {}

    // Construct from vector<U> where U == T or U == remove_const_t<T>.
    // This template never instantiates std::vector<const U>.
    template<typename U,
             typename std::enable_if<
                 std::is_same<T, U>::value || std::is_same<T, const U>::value,
                 int>::type = 0>
    span(const std::vector<U>& v) noexcept // NOLINT(google-explicit-constructor)
        : data_(v.data()), size_(v.size()) {}

    T const* data()  const noexcept { return data_; }
    std::size_t size() const noexcept { return size_; }
    bool empty()     const noexcept { return size_ == 0; }
    T const* begin() const noexcept { return data_; }
    T const* end()   const noexcept { return data_ + size_; }
};
} // namespace mqtt
#endif

namespace mqtt {

// ── Spec version ──────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-001
inline constexpr const char* kSpecVersion = relay::kSpecVersion; // bound to relay

// ── Error codes ───────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-002 REQ-MQTT-003 REQ-MQTT-004 REQ-MQTT-005 REQ-MQTT-006 REQ-MQTT-007
enum class Errc : int {
    closed            = 1,
    not_connected     = 2,
    timeout           = 3,
    payload_too_large = 4,
    topic_empty       = 5,
    qos_unsupported   = 6,
};

const std::error_category& error_category() noexcept;
std::error_code            make_error_code(Errc e) noexcept;

// Sentinel errors — wrap relay sentinels with mqtt-specific messages.
// The error_category::equivalent() method maps them to relay conditions.
inline std::error_code ErrClosed()          noexcept { return make_error_code(Errc::closed); }
inline std::error_code ErrNotConnected()    noexcept { return make_error_code(Errc::not_connected); }
inline std::error_code ErrTimeout()         noexcept { return make_error_code(Errc::timeout); }
inline std::error_code ErrPayloadTooLarge() noexcept { return make_error_code(Errc::payload_too_large); }
inline std::error_code ErrTopicEmpty()      noexcept { return make_error_code(Errc::topic_empty); }
inline std::error_code ErrQoSUnsupported()  noexcept { return make_error_code(Errc::qos_unsupported); }

// ── QoS ──────────────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-008
enum class QoS : int {
    AtMostOnce  = 0,
    AtLeastOnce = 1,
    ExactlyOnce = 2,
};

// ── Message ───────────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-011
struct UserProperty {
    std::string key;
    std::string value;
};

// fusa:req REQ-MQTT-009 REQ-MQTT-010
struct Message {
    // Core fields
    std::string          topic;
    std::vector<uint8_t> payload;
    QoS                  qos{QoS::AtMostOnce};
    bool                 retained{false};
    uint16_t             packet_id{0};

    // MQTT v5 properties — zero values mean "not set"
    std::string               response_topic;
    std::vector<uint8_t>      correlation_data;
    std::vector<UserProperty> user_properties;
    std::string               content_type;
    uint32_t                  expiry_interval{0};

    // fusa:req REQ-MQTT-012
    relay::Message to_message() const;
};

// Free-function conversion helpers — RELAY spec §18.2 ToMessage/FromMessage.
//
// fusa:req REQ-MQTT-012
relay::Message to_message(const Message& m);

// fusa:req REQ-MQTT-013
std::pair<Message, std::error_code> from_message(const relay::Message& m);

// Deprecated aliases retained for source compatibility with cpp-MQTT <= v0.3.
// Prefer to_message()/from_message() (RELAY spec §18.2 naming).
[[deprecated("renamed to mqtt::to_message() per RELAY spec §18.2")]]
inline relay::Message to_relay_message(const Message& m) { return to_message(m); }

[[deprecated("renamed to mqtt::from_message() per RELAY spec §18.2")]]
inline std::pair<Message, std::error_code> from_relay_message(const relay::Message& m) {
    return from_message(m);
}

// ── Topic matching ────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-014 REQ-MQTT-015 REQ-MQTT-016 REQ-MQTT-017 REQ-MQTT-018
//
// match_topic reports whether filter matches topic per MQTT §4.7.
//
// filter may contain '+' (matches exactly one topic level) and '#' (matches
// zero or more topic levels, must be the last character). Topics beginning
// with '$' are not matched by wildcards at the top level, per §4.7.2.
bool match_topic(std::string_view filter, std::string_view topic);

// ── ISubscription ─────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-019
class ISubscription {
public:
    virtual ~ISubscription() = default;
    virtual std::shared_ptr<mqtt::Chan<Message>> channel() = 0;
    virtual std::error_code unsubscribe() = 0;
    // fusa:req REQ-MQTT-028
    virtual std::error_code close() = 0;
};

// ── IClient ───────────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-020
class IClient {
public:
    virtual ~IClient() = default;

    // fusa:req REQ-MQTT-026 REQ-MQTT-029 REQ-MQTT-031
    virtual std::error_code publish(
        std::string_view topic,
        QoS qos,
        span<const uint8_t> payload) = 0;

    // fusa:req REQ-MQTT-027 REQ-MQTT-030 REQ-MQTT-031
    virtual std::pair<std::shared_ptr<ISubscription>, std::error_code>
        subscribe(std::string_view topic,
                  QoS qos,
                  std::vector<relay::SubscriberOption> opts = {}) = 0;

    // fusa:req REQ-MQTT-025
    virtual std::error_code close() = 0;
};

// ── RELAY adapter ─────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-021 REQ-MQTT-039 REQ-MQTT-040 REQ-MQTT-041
std::unique_ptr<relay::INode> adapt(std::shared_ptr<IClient> client);

// ── Optional capability interfaces (RELAY §9) ─────────────────────────────────

// fusa:req REQ-MQTT-022 REQ-MQTT-023 REQ-MQTT-024
using relay::IHealthProvider;
using relay::IMetricsProvider;
using relay::IDrainer;

} // namespace mqtt

// Allow implicit construction of std::error_code from mqtt::Errc.
namespace std {
template<>
struct is_error_code_enum<mqtt::Errc> : true_type {};
} // namespace std
