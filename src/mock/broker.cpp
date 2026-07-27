// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// broker.cpp — in-process MQTT broker for zero-dependency testing.

// fusa:req REQ-MQTT-022 REQ-MQTT-023 REQ-MQTT-024 REQ-MQTT-025 REQ-MQTT-026
// fusa:req REQ-MQTT-027 REQ-MQTT-028 REQ-MQTT-029 REQ-MQTT-030 REQ-MQTT-031
// fusa:req REQ-MQTT-032 REQ-MQTT-033 REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044
// fusa:req REQ-MQTT-046 REQ-MQTT-050 REQ-MQTT-052 REQ-MQTT-053 REQ-MQTT-054
// fusa:req REQ-MQTT-055 REQ-MQTT-056

#include "broker.hpp"
#include <mqtt/mqtt.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace mqtt {
namespace mock {

// Forward declarations
class BrokerImpl;

// ── MockSubscription ──────────────────────────────────────────────────────────

class MockSubscription : public ISubscription {
public:
    MockSubscription(std::string filter,
                     std::size_t depth,
                     relay::BackPressurePolicy bp,
                     BrokerImpl* broker)
        : filter_(std::move(filter))
        , chan_(std::make_shared<Chan<Message>>(depth))
        , bp_(bp)
        , broker_(broker) {}

    const std::string& filter() const { return filter_; }

    std::shared_ptr<Chan<Message>> channel() override { return chan_; }

    // drained() reports whether this subscription's delivery channel has
    // nothing left to deliver (empty or closed).
    bool drained() const { return chan_->size() == 0 || chan_->is_closed(); }

    // pending() returns the number of messages still queued for delivery.
    std::size_t pending() const { return chan_->size(); }

    std::error_code unsubscribe() override;  // implemented after BrokerImpl

    // fusa:req REQ-MQTT-028
    std::error_code close() override {
        (void)unsubscribe();
        std::lock_guard<std::mutex> lk(send_mu_);
        closed_ = true;
        chan_->close();
        return {};
    }

    // deliver sends msg to the subscription channel under the back-pressure policy.
    // Protected by send_mu_ to prevent send-on-closed-channel race.
    // fusa:req REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044
    bool deliver(const Message& msg) {
        std::lock_guard<std::mutex> lk(send_mu_);
        if (closed_) return false;

        switch (bp_) {
        case relay::BackPressurePolicy::DropOldest:
            return chan_->send_drop_oldest(msg);
        case relay::BackPressurePolicy::Block:
            return chan_->send(msg);
        default: // DropNewest
            return chan_->try_send(msg) == Chan<Message>::SendResult::Ok;
        }
    }

private:
    std::string                    filter_;
    std::shared_ptr<Chan<Message>> chan_;
    relay::BackPressurePolicy      bp_;
    BrokerImpl*                    broker_;
    std::mutex                     send_mu_;
    bool                           closed_{false};
};

// ── BrokerImpl ────────────────────────────────────────────────────────────────

class BrokerImpl : public Broker {
public:
    BrokerImpl() = default;

    // fusa:req REQ-MQTT-022
    relay::Health health() const override {
        if (closed_.load(std::memory_order_acquire)) {
            return {relay::HealthStatus::Down, "broker closed"};
        }
        return {relay::HealthStatus::OK, ""};
    }

    // fusa:req REQ-MQTT-023
    relay::Metrics metrics() const override {
        relay::Metrics m;
        m.write_count     = write_count_.load(std::memory_order_relaxed);
        m.deliver_count   = deliver_count_.load(std::memory_order_relaxed);
        m.drop_count      = drop_count_.load(std::memory_order_relaxed);
        m.bytes_written   = bytes_written_.load(std::memory_order_relaxed);
        m.bytes_delivered = bytes_delivered_.load(std::memory_order_relaxed);
        m.error_count     = error_count_.load(std::memory_order_relaxed);
        return m;
    }

    // close_with_drain() blocks until every live subscriber's delivery
    // channel has been fully drained, or until timeout elapses — whichever
    // comes first — then closes the broker (relay-spec.md §9.2).
    //
    // fusa:req REQ-MQTT-024
    std::error_code close_with_drain(std::chrono::milliseconds timeout) override {
        const auto deadline = std::chrono::steady_clock::now() + timeout;

        std::vector<MockSubscription*> live;
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto& kv : subs_) {
                for (auto* s : kv.second) live.push_back(s);
            }
        }

        bool timed_out = false;
        for (auto* sub : live) {
            while (!sub->drained()) {
                if (std::chrono::steady_clock::now() >= deadline) {
                    timed_out = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (timed_out) break;
        }

        if (timed_out) {
            // §9.2: deadline expired with messages still undelivered — close
            // immediately, counting whatever remains queued as dropped.
            for (auto* sub : live) {
                drop_count_.fetch_add(static_cast<uint64_t>(sub->pending()),
                                       std::memory_order_relaxed);
            }
            closed_.store(true, std::memory_order_release);
            return ErrTimeout();
        }

        closed_.store(true, std::memory_order_release);
        return {};
    }

    std::shared_ptr<IClient> dial() override;

    void register_sub(MockSubscription* sub) {
        std::lock_guard<std::mutex> lk(mu_);
        subs_[sub->filter()].push_back(sub);
    }

    void deregister_sub(MockSubscription* sub) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = subs_.find(sub->filter());
        if (it == subs_.end()) return;
        auto& vec = it->second;
        vec.erase(std::remove(vec.begin(), vec.end(), sub), vec.end());
    }

    // fusa:req REQ-MQTT-033
    void route(const Message& msg) {
        const uint64_t sz = static_cast<uint64_t>(msg.payload.size());
        write_count_.fetch_add(1, std::memory_order_relaxed);
        bytes_written_.fetch_add(sz, std::memory_order_relaxed);

        // fusa:req REQ-MQTT-032 — store / clear retained messages
        if (msg.retained) {
            std::lock_guard<std::mutex> lk(mu_);
            if (msg.payload.empty()) {
                retained_.erase(msg.topic);
            } else {
                retained_[msg.topic] = msg;
            }
        }

        std::vector<MockSubscription*> matched;
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto& kv : subs_) {
                if (match_topic(kv.first, msg.topic)) {
                    for (auto* s : kv.second) matched.push_back(s);
                }
            }
        }

        for (auto* sub : matched) {
            if (sub->deliver(msg)) {
                deliver_count_.fetch_add(1, std::memory_order_relaxed);
                bytes_delivered_.fetch_add(sz, std::memory_order_relaxed);
            } else {
                drop_count_.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    // Collect retained messages matching filter.
    std::vector<Message> retained_for(const std::string& filter) {
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<Message> result;
        for (auto& kv : retained_) {
            if (match_topic(filter, kv.first)) result.push_back(kv.second);
        }
        return result;
    }

    bool is_closed() const { return closed_.load(std::memory_order_acquire); }

private:
    std::mutex mu_;
    std::unordered_map<std::string, Message>                        retained_;
    std::unordered_map<std::string, std::vector<MockSubscription*>> subs_;
    std::atomic<bool>     closed_{false};

    std::atomic<uint64_t> write_count_{0};
    std::atomic<uint64_t> deliver_count_{0};
    std::atomic<uint64_t> drop_count_{0};
    std::atomic<uint64_t> bytes_written_{0};
    std::atomic<uint64_t> bytes_delivered_{0};
    std::atomic<uint64_t> error_count_{0};
};

// ── MockClient ────────────────────────────────────────────────────────────────

class MockClient : public IClient {
public:
    explicit MockClient(BrokerImpl* broker) : broker_(broker) {}

    // fusa:req REQ-MQTT-026 REQ-MQTT-029 REQ-MQTT-031 REQ-MQTT-053 REQ-MQTT-054 REQ-MQTT-055 REQ-MQTT-056
    std::error_code publish(std::string_view topic,
                            QoS qos,
                            span<const uint8_t> payload) override {
        if (topic.empty()) return ErrTopicEmpty();
        // REQ-MQTT-053: topic length limit (MQTT §4.7.3)
        if (topic.size() > 65535u) return ErrTopicEmpty();
        // REQ-MQTT-054: wildcards not permitted in publish topic (MQTT §4.7.1)
        // REQ-MQTT-055: null bytes not permitted (MQTT §1.5.3)
        for (char c : topic) {
            if (c == '\0' || c == '+' || c == '#') return ErrTopicEmpty();
        }
        // REQ-MQTT-056: payload size guard (MQTT §2.2.3 max remaining length)
        static constexpr std::size_t kMQTTMaxPayload = 268435455u;
        if (payload.size() > kMQTTMaxPayload) return ErrPayloadTooLarge();

        std::lock_guard<std::mutex> lk(mu_);
        if (closed_) return ErrClosed();

        Message msg;
        msg.topic   = std::string(topic);
        msg.payload = std::vector<uint8_t>(payload.data(), payload.data() + payload.size());
        msg.qos     = qos;

        broker_->route(msg);
        return {};
    }

    // fusa:req REQ-MQTT-027 REQ-MQTT-030 REQ-MQTT-031 REQ-MQTT-053 REQ-MQTT-055
    std::pair<std::shared_ptr<ISubscription>, std::error_code>
    subscribe(std::string_view topic,
              QoS /*qos*/,
              std::vector<relay::SubscriberOption> opts = {}) override {
        if (topic.empty()) return {nullptr, ErrTopicEmpty()};
        // REQ-MQTT-053: topic length limit
        if (topic.size() > 65535u) return {nullptr, ErrTopicEmpty()};
        // REQ-MQTT-055: null bytes not permitted (wildcards ARE valid in subscribe filters)
        for (char c : topic) {
            if (c == '\0') return {nullptr, ErrTopicEmpty()};
        }

        std::lock_guard<std::mutex> lk(mu_);
        if (closed_) return {nullptr, ErrClosed()};

        auto cfg   = relay::apply_options(opts);
        int  depth = cfg.effective_depth(64);

        auto sub = std::make_shared<MockSubscription>(
            std::string(topic),
            static_cast<std::size_t>(depth),
            cfg.back_pressure,
            broker_);
        broker_->register_sub(sub.get());

        // fusa:req REQ-MQTT-032 — deliver retained messages
        auto retained = broker_->retained_for(std::string(topic));
        for (auto& m : retained) sub->deliver(m);

        return {sub, {}};
    }

    // fusa:req REQ-MQTT-025
    std::error_code close() override {
        std::lock_guard<std::mutex> lk(mu_);
        closed_ = true;
        return {};
    }

private:
    BrokerImpl* broker_;
    std::mutex  mu_;
    bool        closed_{false};
};

// ── MockSubscription::unsubscribe ─────────────────────────────────────────────

std::error_code MockSubscription::unsubscribe() {
    if (broker_) broker_->deregister_sub(this);
    return {};
}

// ── BrokerImpl::dial ──────────────────────────────────────────────────────────

std::shared_ptr<IClient> BrokerImpl::dial() {
    return std::make_shared<MockClient>(this);
}

// ── Public factory ────────────────────────────────────────────────────────────

std::shared_ptr<Broker> new_broker() {
    return std::make_shared<BrokerImpl>();
}

} // namespace mock
} // namespace mqtt
