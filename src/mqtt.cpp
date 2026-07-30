// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#include <mqtt/mqtt.hpp>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// fusa:req REQ-MQTT-001 REQ-MQTT-002 REQ-MQTT-003 REQ-MQTT-004 REQ-MQTT-005
// fusa:req REQ-MQTT-006 REQ-MQTT-007 REQ-MQTT-008 REQ-MQTT-009 REQ-MQTT-010
// fusa:req REQ-MQTT-011 REQ-MQTT-012 REQ-MQTT-013 REQ-MQTT-014 REQ-MQTT-015
// fusa:req REQ-MQTT-016 REQ-MQTT-017 REQ-MQTT-018 REQ-MQTT-021
// fusa:req REQ-MQTT-039 REQ-MQTT-040 REQ-MQTT-041 REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044
// fusa:req REQ-MQTT-045 REQ-MQTT-048 REQ-MQTT-049 REQ-MQTT-051 REQ-MQTT-057

namespace mqtt {

// ── Error category ────────────────────────────────────────────────────────────

namespace {

class MqttErrorCategory : public std::error_category {
public:
    const char* name() const noexcept override { return "mqtt"; }

    std::string message(int ev) const override {
        switch (static_cast<Errc>(ev)) {
        case Errc::closed:            return "mqtt: closed";
        case Errc::not_connected:     return "mqtt: not connected";
        case Errc::timeout:           return "mqtt: timeout";
        case Errc::payload_too_large: return "mqtt: payload too large";
        case Errc::topic_empty:       return "mqtt: topic must not be empty";
        case Errc::qos_unsupported:   return "mqtt: QoS level not supported";
        default:                      return "mqtt: unknown error";
        }
    }

    // Maps mqtt errors to relay error conditions for errors.Is() equivalence.
    bool equivalent(const std::error_code& code, int condition) const noexcept override {
        // condition is a relay::Errc value
        if (&code.category() != this) return false;
        auto e = static_cast<Errc>(code.value());
        auto r = static_cast<relay::Errc>(condition);
        switch (e) {
        case Errc::closed:            return r == relay::Errc::closed;
        case Errc::not_connected:     return r == relay::Errc::not_connected;
        case Errc::timeout:           return r == relay::Errc::timeout;
        case Errc::payload_too_large: return r == relay::Errc::payload_too_large;
        case Errc::topic_empty:       return r == relay::Errc::not_connected;
        case Errc::qos_unsupported:   return r == relay::Errc::not_connected;
        default:                      return false;
        }
    }
};

} // anonymous namespace

const std::error_category& error_category() noexcept {
    static MqttErrorCategory cat;
    return cat;
}

std::error_code make_error_code(Errc e) noexcept {
    return {static_cast<int>(e), error_category()};
}

// ── Message conversions ───────────────────────────────────────────────────────

// fusa:req REQ-MQTT-012
relay::Message Message::to_message() const {
    // Qualified to avoid unqualified lookup resolving to this very member
    // function (member lookup would otherwise shadow the free function of
    // the same name inside its own body).
    return mqtt::to_message(*this);
}

// fusa:req REQ-MQTT-012 REQ-MQTT-057
relay::Message to_message(const Message& m) {
    relay::Message rm;
    rm.protocol  = relay::Protocol::MQTT;
    rm.id        = m.topic;
    rm.payload   = m.payload;
    rm.timestamp = std::chrono::system_clock::now();
    // REQ-MQTT-057: always overwrite reserved keys regardless of prior meta content
    rm.meta["mqtt.qos"]      = std::to_string(static_cast<int>(m.qos));
    rm.meta["mqtt.retained"] = m.retained ? "true" : "false";
    return rm;
}

// fusa:req REQ-MQTT-013
std::pair<Message, std::error_code> from_message(const relay::Message& rm) {
    Message m;
    m.topic   = rm.id;
    m.payload = rm.payload;

    auto it = rm.meta.find("mqtt.qos");
    if (it != rm.meta.end()) {
        if (it->second == "1") m.qos = QoS::AtLeastOnce;
        else if (it->second == "2") m.qos = QoS::ExactlyOnce;
        // else AtMostOnce (default)
    }

    auto rit = rm.meta.find("mqtt.retained");
    if (rit != rm.meta.end() && rit->second == "true") {
        m.retained = true;
    }

    return {m, {}};
}

// ── Topic matching ────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-014 REQ-MQTT-015 REQ-MQTT-016 REQ-MQTT-017 REQ-MQTT-018
//
// Direct C++ port of go-mqtt's MatchTopic function (MQTT §4.7).
bool match_topic(std::string_view filter, std::string_view topic) {
    // Exact match.
    if (filter == topic) return true;

    // '$' system topics are not matched by bare '#' or '+' at the first level.
    bool topic_is_system = !topic.empty() && topic[0] == '$';

    // '#' alone — matches all non-system topics.
    if (filter == "#") {
        return !topic_is_system;
    }

    // Match level-by-level with '+' as single-level wildcard and a trailing
    // '#' as a multi-level wildcard (MQTT §4.7.1 — '+' and '#' may be
    // combined, e.g. "sport/+/#" matches "sport/tennis/player1").
    // Split filter and topic by '/'.
    auto split = [](std::string_view s, char delim, std::vector<std::string_view>& out) {
        out.clear();
        std::size_t start = 0;
        for (std::size_t i = 0; i <= s.size(); ++i) {
            if (i == s.size() || s[i] == delim) {
                out.push_back(s.substr(start, i - start));
                start = i + 1;
            }
        }
    };

    std::vector<std::string_view> f_parts, t_parts;
    split(filter, '/', f_parts);
    split(topic, '/', t_parts);

    // Trailing '#' matches the current level and everything beneath it.
    bool has_multi = !f_parts.empty() && f_parts.back() == "#";
    if (has_multi) {
        // A leading wildcard never matches a '$' system topic.
        if (topic_is_system && (f_parts[0] == "+" || f_parts[0] == "#")) return false;
        // Topic must have at least the fixed (pre-'#') levels present.
        if (t_parts.size() < f_parts.size() - 1) return false;
        for (std::size_t i = 0; i + 1 < f_parts.size(); ++i) {
            if (f_parts[i] == "+") {
                if (i == 0 && topic_is_system) return false;
                continue;
            }
            if (f_parts[i] != t_parts[i]) return false;
        }
        return true;
    }

    if (f_parts.size() != t_parts.size()) return false;

    for (std::size_t i = 0; i < f_parts.size(); ++i) {
        if (f_parts[i] == "+") {
            // '+' at the first level does not match '$' topics.
            if (i == 0 && topic_is_system) return false;
            continue;
        }
        if (f_parts[i] != t_parts[i]) return false;
    }
    return true;
}

// ── RELAY adapter ─────────────────────────────────────────────────────────────

// fusa:req REQ-MQTT-021 REQ-MQTT-039 REQ-MQTT-040 REQ-MQTT-041
class NodeAdapter : public relay::INode {
public:
    explicit NodeAdapter(std::shared_ptr<IClient> client)
        : client_(std::move(client)) {}

    relay::Protocol protocol() const noexcept override {
        return relay::Protocol::MQTT;
    }

    std::error_code send(relay::Context ctx, const relay::Message& msg) override {
        if (!client_) return relay::ErrNotConnected();
        if (ctx.done()) return relay::ErrTimeout();

        QoS qos = QoS::AtMostOnce;
        auto it = msg.meta.find("mqtt.qos");
        if (it != msg.meta.end()) {
            if (it->second == "1") qos = QoS::AtLeastOnce;
            else if (it->second == "2") qos = QoS::ExactlyOnce;
        }

        span<const uint8_t> payload(msg.payload.data(), msg.payload.size());
        return client_->publish(msg.id, qos, payload);
    }

    std::pair<std::shared_ptr<relay::Channel<relay::Message>>, std::error_code>
    subscribe(relay::SubscriberOptions opts = {}) override {
        if (!client_) {
            return {nullptr, relay::ErrNotConnected()};
        }

        std::size_t depth = opts.channel_depth > 0 ? opts.channel_depth : 64u;
        auto relay_chan = std::make_shared<relay::Channel<relay::Message>>(depth);

        auto [sub, err] = client_->subscribe("#", QoS::AtMostOnce, {});
        if (err) return {nullptr, err};

        auto mqtt_chan = sub->channel();
        auto bp        = opts.back_pressure;
        auto mqtt_sub  = std::move(sub);

        // Background thread: convert mqtt::Message → relay::Message.
        std::thread([mqtt_chan, relay_chan, mqtt_sub, bp]() mutable {
            while (true) {
                auto opt = mqtt_chan->recv();
                if (!opt) break; // channel closed

                relay::Message rm = to_message(*opt);

                switch (bp) {
                case relay::BackPressurePolicy::DropOldest:
                    relay_chan->send_drop_oldest(std::move(rm));
                    break;
                case relay::BackPressurePolicy::Block:
                    relay_chan->push(std::move(rm));
                    break;
                default: // DropNewest
                    relay_chan->try_send(std::move(rm));
                    break;
                }
            }
            relay_chan->close();
        }).detach();

        return {relay_chan, {}};
    }

    std::error_code close() noexcept override {
        if (!client_) return {};
        return client_->close();
    }

private:
    std::shared_ptr<IClient> client_;
};

std::unique_ptr<relay::INode> adapt(std::shared_ptr<IClient> client) {
    return std::make_unique<NodeAdapter>(std::move(client));
}

} // namespace mqtt
