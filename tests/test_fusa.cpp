// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// fusa:test REQ-MQTT-021 REQ-MQTT-025 REQ-MQTT-026 REQ-MQTT-027
// fusa:test REQ-MQTT-028 REQ-MQTT-029 REQ-MQTT-030 REQ-MQTT-039
// fusa:test REQ-MQTT-040 REQ-MQTT-041 REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044
// fusa:test REQ-MQTT-045 REQ-MQTT-046 REQ-MQTT-047 REQ-MQTT-050 REQ-MQTT-052

#include <mqtt/mqtt.hpp>
#include <mock/broker.hpp>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace mqtt;
using namespace mqtt::mock;

static std::vector<uint8_t> bytes(const std::string& s) {
    return std::vector<uint8_t>(s.begin(), s.end());
}

// ── Idempotent close ── REQ-MQTT-025 ─────────────────────────────────────────

TEST_CASE("close twice is safe (no error)", "[fusa][REQ-MQTT-025]") {
    auto broker = new_broker();
    auto client = broker->dial();

    CHECK(!client->close());
    CHECK(!client->close()); // second close must be safe
}

// ── Concurrent publish ── REQ-MQTT-029 ───────────────────────────────────────

TEST_CASE("concurrent publish from 4 threads - no race", "[fusa][REQ-MQTT-029]") {
    auto broker  = new_broker();
    auto pub     = broker->dial();
    auto sub_c   = broker->dial();

    auto [sub, err] = sub_c->subscribe("#", QoS::AtMostOnce,
                                        {relay::with_channel_depth(2000)});
    REQUIRE(!err);

    constexpr int k_threads  = 4;
    constexpr int k_per_thread = 250;
    std::atomic<int> ok{0};

    std::vector<std::thread> threads;
    threads.reserve(k_threads);
    for (int i = 0; i < k_threads; ++i) {
        threads.emplace_back([&, i]() {
            for (int j = 0; j < k_per_thread; ++j) {
                std::string t = "thread/" + std::to_string(i) + "/" + std::to_string(j);
                auto pl = bytes("data");
                auto e  = pub->publish(t, QoS::AtMostOnce, span<const uint8_t>(pl));
                if (!e) ok.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    for (auto& th : threads) th.join();

    CHECK(ok.load() == k_threads * k_per_thread);
}

// ── Multiple independent subscriptions ── REQ-MQTT-030 ───────────────────────

TEST_CASE("multiple independent subscriptions from same client", "[fusa][REQ-MQTT-030]") {
    auto broker = new_broker();
    auto pub    = broker->dial();
    auto sub_c  = broker->dial();

    auto [s1, e1] = sub_c->subscribe("a/#", QoS::AtMostOnce);
    auto [s2, e2] = sub_c->subscribe("b/#", QoS::AtMostOnce);
    REQUIRE(!e1); REQUIRE(!e2);

    auto pl = bytes("x");
    CHECK(!pub->publish("a/1", QoS::AtMostOnce, span<const uint8_t>(pl)));
    CHECK(!pub->publish("b/1", QoS::AtMostOnce, span<const uint8_t>(pl)));

    auto m1 = s1->channel()->try_recv();
    auto m2 = s2->channel()->try_recv();
    REQUIRE(m1.has_value());
    REQUIRE(m2.has_value());
    CHECK(m1->topic == "a/1");
    CHECK(m2->topic == "b/1");

    // a/# should NOT receive b/1
    CHECK_FALSE(s1->channel()->try_recv().has_value());
    // b/# should NOT receive a/1
    CHECK_FALSE(s2->channel()->try_recv().has_value());
}

// ── RELAY adapter — null client safety ── REQ-MQTT-021 ────────────────────────

TEST_CASE("adapt(nullptr) returns ErrNotConnected on send", "[fusa][REQ-MQTT-021]") {
    auto node = adapt(nullptr);
    REQUIRE(node != nullptr);

    relay::Message msg;
    msg.protocol = relay::Protocol::MQTT;
    msg.id       = "test/topic";
    msg.payload  = bytes("hello");

    auto err = node->send(relay::Context::background(), msg);
    CHECK(err == relay::ErrNotConnected());
}

TEST_CASE("adapt(nullptr) returns ErrNotConnected on subscribe", "[fusa][REQ-MQTT-021]") {
    auto node = adapt(nullptr);
    REQUIRE(node != nullptr);

    auto [ch, err] = node->subscribe();
    CHECK(ch == nullptr);
    CHECK(err == relay::ErrNotConnected());
}

// ── RELAY adapter — protocol ── REQ-MQTT-039 ─────────────────────────────────

TEST_CASE("adapt() node protocol() returns MQTT", "[fusa][REQ-MQTT-039]") {
    auto broker = new_broker();
    auto client = broker->dial();
    auto node   = adapt(client);
    REQUIRE(node != nullptr);
    CHECK(node->protocol() == relay::Protocol::MQTT);
}

// ── RELAY adapter — send ── REQ-MQTT-040 ─────────────────────────────────────

TEST_CASE("adapt() INode::send publishes to the MQTT client", "[fusa][REQ-MQTT-040]") {
    auto broker  = new_broker();
    auto sub_c   = broker->dial();
    auto pub_c   = broker->dial();

    auto [sub, serr] = sub_c->subscribe("#", QoS::AtMostOnce);
    REQUIRE(!serr);

    auto node = adapt(pub_c);

    relay::Message rm;
    rm.protocol = relay::Protocol::MQTT;
    rm.id       = "node/test";
    rm.payload  = bytes("relay-send");
    rm.meta["mqtt.qos"] = "0";

    auto err = node->send(relay::Context::background(), rm);
    CHECK(!err);

    // Give the route call a moment to arrive (it's synchronous in the mock)
    auto msg = sub->channel()->try_recv();
    REQUIRE(msg.has_value());
    CHECK(msg->topic   == "node/test");
    CHECK(msg->payload == bytes("relay-send"));
}

// ── RELAY adapter — subscribe ── REQ-MQTT-041 ────────────────────────────────

TEST_CASE("adapt() INode::subscribe returns a relay message channel", "[fusa][REQ-MQTT-041]") {
    auto broker = new_broker();
    auto pub_c  = broker->dial();
    auto sub_c  = broker->dial();

    auto node         = adapt(sub_c);
    auto [ch, err]    = node->subscribe();
    REQUIRE(!err);
    REQUIRE(ch != nullptr);

    // Publish something on the broker — adapter subscribed to '#'
    auto pl = bytes("from-relay");
    CHECK(!pub_c->publish("any/topic", QoS::AtMostOnce, span<const uint8_t>(pl)));

    // Give the background forwarding thread a moment
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    auto msg = ch->try_recv();
    REQUIRE(msg.has_value());
    CHECK(msg->id      == "any/topic");
    CHECK(msg->payload == pl);
    CHECK(msg->meta.count("mqtt.qos") == 1);
}

// ── RELAY adapter — close ─────────────────────────────────────────────────────

TEST_CASE("adapt() INode::close() propagates to underlying client", "[fusa][REQ-MQTT-025]") {
    auto broker = new_broker();
    auto client = broker->dial();
    auto node   = adapt(client);

    CHECK(!node->close());
    // Subsequent publish on the underlying client should return ErrClosed
    auto pl  = bytes("x");
    auto err = client->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl));
    CHECK(err == ErrClosed());
}

// ── Back-pressure: DropNewest functional ── REQ-MQTT-042 ─────────────────────

TEST_CASE("DropNewest: arriving message is discarded when channel is full", "[fusa][REQ-MQTT-042][REQ-MQTT-047]") {
    auto broker = new_broker();
    auto pub    = broker->dial();
    auto sub_c  = broker->dial();

    // Channel depth 2 with DropNewest policy
    auto [sub, err] = sub_c->subscribe("#", QoS::AtMostOnce,
        {relay::with_channel_depth(2),
         relay::with_back_pressure(relay::BackPressurePolicy::DropNewest)});
    REQUIRE(!err);

    auto b = [](const std::string& s){ return std::vector<uint8_t>(s.begin(), s.end()); };
    auto pl1 = b("first");
    auto pl2 = b("second");
    auto pl3 = b("third-DROPPED");

    REQUIRE(!pub->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl1)));
    REQUIRE(!pub->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl2)));
    REQUIRE(!pub->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl3))); // dropped

    auto m1 = sub->channel()->try_recv();
    auto m2 = sub->channel()->try_recv();
    REQUIRE(m1.has_value());
    REQUIRE(m2.has_value());
    CHECK(m1->payload == pl1);
    CHECK(m2->payload == pl2);
    CHECK_FALSE(sub->channel()->try_recv().has_value()); // pl3 was dropped

    // Metrics must reflect the drop — REQ-MQTT-042 requires drop_count to be incremented
    CHECK(broker->metrics().drop_count >= 1u);
}

// ── Back-pressure: DropOldest functional ── REQ-MQTT-043 ─────────────────────

TEST_CASE("DropOldest: oldest message is evicted when channel is full", "[fusa][REQ-MQTT-043][REQ-MQTT-047]") {
    auto broker = new_broker();
    auto pub    = broker->dial();
    auto sub_c  = broker->dial();

    auto [sub, err] = sub_c->subscribe("#", QoS::AtMostOnce,
        {relay::with_channel_depth(2),
         relay::with_back_pressure(relay::BackPressurePolicy::DropOldest)});
    REQUIRE(!err);

    auto b = [](const std::string& s){ return std::vector<uint8_t>(s.begin(), s.end()); };
    auto pl1 = b("first-EVICTED");
    auto pl2 = b("second");
    auto pl3 = b("third");

    REQUIRE(!pub->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl1)));
    REQUIRE(!pub->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl2)));
    // 'first' is evicted to make room for 'third'
    REQUIRE(!pub->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl3)));

    auto m1 = sub->channel()->try_recv();
    auto m2 = sub->channel()->try_recv();
    REQUIRE(m1.has_value());
    REQUIRE(m2.has_value());
    CHECK(m1->payload == pl2);
    CHECK(m2->payload == pl3);
    CHECK_FALSE(sub->channel()->try_recv().has_value());
}

// ── Back-pressure: Block functional ── REQ-MQTT-044 ─────────────────────────

TEST_CASE("Block: publisher thread blocks until channel has space", "[fusa][REQ-MQTT-044]") {
    auto broker = new_broker();
    auto pub1   = broker->dial(); // fills channel
    auto pub2   = broker->dial(); // will block
    auto sub_c  = broker->dial();

    auto [sub, err] = sub_c->subscribe("#", QoS::AtMostOnce,
        {relay::with_channel_depth(1),
         relay::with_back_pressure(relay::BackPressurePolicy::Block)});
    REQUIRE(!err);

    auto pl = bytes("x");
    REQUIRE(!pub1->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl))); // fills channel

    std::atomic<bool> did_publish{false};
    std::thread blocker([&]() {
        auto e = pub2->publish("t", QoS::AtMostOnce, span<const uint8_t>(pl));
        if (!e) did_publish.store(true, std::memory_order_release);
    });

    // Give the thread enough time to reach the blocking point.
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK_FALSE(did_publish.load(std::memory_order_acquire));

    // Consume one message — unblocks the waiting publisher.
    auto m = sub->channel()->recv();
    REQUIRE(m.has_value());

    blocker.join();
    CHECK(did_publish.load(std::memory_order_acquire));
}

// ── REQ-MQTT-045 / REQ-MQTT-046: Freedom from deadlock under concurrent ops ──

TEST_CASE("concurrent subscribe + publish does not deadlock", "[fusa][REQ-MQTT-045][REQ-MQTT-046]") {
    auto broker = new_broker();

    // Keep all subscriptions alive in a shared vector until after all threads finish
    // so that the broker's raw-pointer snapshot in route() is never dangling.
    std::mutex           subs_mu;
    std::vector<std::shared_ptr<ISubscription>> all_subs;

    std::vector<std::thread> threads;
    threads.reserve(4);

    // 2 publisher threads
    for (int i = 0; i < 2; ++i) {
        threads.emplace_back([&]() {
            auto c  = broker->dial();
            auto pl = bytes("data");
            for (int j = 0; j < 200; ++j) {
                (void)c->publish("test/topic", QoS::AtMostOnce, span<const uint8_t>(pl));
            }
        });
    }

    // 2 subscriber threads — accumulate subscriptions; no concurrent destroy
    for (int i = 0; i < 2; ++i) {
        threads.emplace_back([&]() {
            auto c = broker->dial();
            for (int j = 0; j < 50; ++j) {
                auto [sub, serr] = c->subscribe("#", QoS::AtMostOnce);
                if (!serr) {
                    std::lock_guard<std::mutex> lk(subs_mu);
                    all_subs.push_back(std::move(sub));
                }
            }
        });
    }

    for (auto& t : threads) t.join();
    // Close subs after all threads complete — no concurrent delivery possible now.
    for (auto& s : all_subs) (void)s->close();

    SUCCEED(); // reaching here without hang or crash proves no deadlock
}

// ── REQ-MQTT-050: Thread-safe channel ────────────────────────────────────────

TEST_CASE("Chan<T>: concurrent send/recv from separate threads - no data race", "[fusa][REQ-MQTT-050]") {
    auto ch = std::make_shared<Chan<int>>(128);

    std::atomic<int> produced{0}, consumed{0};

    std::thread sender([&]() {
        for (int i = 0; i < 500; ++i) {
            ch->send(i);
            produced.fetch_add(1, std::memory_order_relaxed);
        }
        ch->close();
    });

    std::thread receiver([&]() {
        while (true) {
            auto v = ch->recv();
            if (!v) break;
            consumed.fetch_add(1, std::memory_order_relaxed);
        }
    });

    sender.join();
    receiver.join();

    CHECK(produced.load() == 500);
    CHECK(consumed.load() == produced.load());
}

// ── REQ-MQTT-052: Concurrent close safety ────────────────────────────────────

TEST_CASE("concurrent close() from 8 threads does not deadlock or crash", "[fusa][REQ-MQTT-052]") {
    auto broker = new_broker();
    auto client = broker->dial();

    std::vector<std::thread> threads;
    threads.reserve(8);
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&client]() {
            (void)client->close();
        });
    }
    for (auto& t : threads) t.join();
    SUCCEED();
}
