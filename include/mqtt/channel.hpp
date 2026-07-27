// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

#pragma once

#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <cstddef>

namespace relay {

// Channel<T> is a bounded, thread-safe FIFO channel — the local stand-in for
// relay::Channel<T> (RELAY spec §18.2), kept here per §13.7.3 until the
// relay.hpp binding is published. It is the single canonical channel type
// used across cpp-MQTT; mqtt::Chan<T> (below) is a source-compatible alias.
//
// Mirrors Go's buffered channel semantics:
//   push()             blocking send — waits for capacity or close.
//   recv()              blocks until an item is available or the channel is
//                        closed+empty.
//   try_recv()           non-blocking — returns nullopt if empty.
//   try_send() /
//   send_drop_oldest()   non-blocking back-pressure variants (implementation
//                        extras, used to realise DropNewest/DropOldest at
//                        call sites — not part of the §18.2 mandated shape).
//   close()              wakes all blocked callers.
template<typename T>
class Channel {
public:
    enum class SendResult { Ok, Full, Closed };

    explicit Channel(std::size_t capacity = 64) : capacity_(capacity) {}

    // Non-copyable, non-movable — always heap-allocated via shared_ptr.
    Channel(const Channel&)            = delete;
    Channel& operator=(const Channel&) = delete;

    // push() — RELAY spec §18.2 mandated blocking send. Waits until capacity
    // is available or the channel is closed. Returns false if closed before
    // space became available.
    bool push(T value) {
        std::unique_lock<std::mutex> lk(mu_);
        cv_not_full_.wait(lk, [this]{ return closed_ || buf_.size() < capacity_; });
        if (closed_) return false;
        buf_.push_back(std::move(value));
        cv_not_empty_.notify_one();
        return true;
    }

    // send() is a source-compatible alias for push() (pre-existing name).
    bool send(T value) { return push(std::move(value)); }

    // fusa:req REQ-MQTT-042 REQ-MQTT-043 REQ-MQTT-044
    SendResult try_send(T value) {
        std::lock_guard<std::mutex> lk(mu_);
        if (closed_)                  return SendResult::Closed;
        if (buf_.size() >= capacity_) return SendResult::Full;
        buf_.push_back(std::move(value));
        cv_not_empty_.notify_one();
        return SendResult::Ok;
    }

    // Send with DropOldest policy — evicts head when at capacity.
    // Returns false if closed.
    bool send_drop_oldest(T value) {
        std::lock_guard<std::mutex> lk(mu_);
        if (closed_) return false;
        if (buf_.size() >= capacity_) buf_.pop_front();
        buf_.push_back(std::move(value));
        cv_not_empty_.notify_one();
        return true;
    }

    // Blocking recv — returns nullopt only when closed and empty.
    std::optional<T> recv() {
        std::unique_lock<std::mutex> lk(mu_);
        cv_not_empty_.wait(lk, [this]{ return !buf_.empty() || closed_; });
        if (buf_.empty()) return std::nullopt;
        T val = std::move(buf_.front());
        buf_.pop_front();
        cv_not_full_.notify_one();
        return val;
    }

    // Non-blocking recv — returns nullopt if empty (regardless of closed state).
    std::optional<T> try_recv() {
        std::lock_guard<std::mutex> lk(mu_);
        if (buf_.empty()) return std::nullopt;
        T val = std::move(buf_.front());
        buf_.pop_front();
        cv_not_full_.notify_one();
        return val;
    }

    // Mark the channel closed. All blocked recvs unblock and drain existing items.
    void close() noexcept {
        std::lock_guard<std::mutex> lk(mu_);
        closed_ = true;
        cv_not_empty_.notify_all();
        cv_not_full_.notify_all();
    }

    bool is_closed() const noexcept {
        std::lock_guard<std::mutex> lk(mu_);
        return closed_;
    }

    std::size_t size() const {
        std::lock_guard<std::mutex> lk(mu_);
        return buf_.size();
    }

    std::size_t capacity() const noexcept { return capacity_; }

private:
    mutable std::mutex      mu_;
    std::condition_variable cv_not_empty_;
    std::condition_variable cv_not_full_;
    std::deque<T>           buf_;
    std::size_t             capacity_;
    bool                    closed_{false};
};

} // namespace relay

namespace mqtt {

// Chan<T> is a source-compatible alias for relay::Channel<T> — cpp-MQTT's
// protocol-native subscription delivery channel type. New code should
// prefer relay::Channel<T> directly; this alias exists so existing
// mqtt::Chan<T> call sites keep compiling unchanged now that the single
// canonical channel stand-in lives in namespace relay (RELAY spec §13.7.3 /
// §18.2).
template<typename T>
using Chan = relay::Channel<T>;

} // namespace mqtt
