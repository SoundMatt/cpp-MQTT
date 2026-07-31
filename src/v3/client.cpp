// Copyright (c) 2026 Matt Jones. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at http://mozilla.org/MPL/2.0/.

// client.cpp — MQTT v3.1.1 TCP client.

// fusa:req REQ-MQTT-025 REQ-MQTT-026 REQ-MQTT-027 REQ-MQTT-028
// fusa:req REQ-MQTT-029 REQ-MQTT-030 REQ-MQTT-031
// fusa:req REQ-MQTT-034 REQ-MQTT-035 REQ-MQTT-036 REQ-MQTT-037 REQ-MQTT-038

#include "client.hpp"
#include "packet.hpp"
#include <mqtt/mqtt.hpp>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  pragma comment(lib, "ws2_32.lib")
   using socket_t = SOCKET;
   static const socket_t kInvalidSocket = INVALID_SOCKET;
#  define sock_close(s) closesocket(s)
#  define sock_shutdown(s) shutdown((s), SD_BOTH)
#  define sock_error()  WSAGetLastError()
#else
#  include <netdb.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <unistd.h>
   using socket_t = int;
   static const socket_t kInvalidSocket = -1;
#  define sock_close(s) ::close(s)
#  define sock_shutdown(s) ::shutdown((s), SHUT_RDWR)
#  define sock_error()  errno
#endif

namespace mqtt {
namespace v3 {

// ── Platform socket helpers ───────────────────────────────────────────────────

static bool sock_write_all(socket_t fd, const uint8_t* buf, std::size_t len) {
    while (len > 0) {
#ifdef _WIN32
        int sent = ::send(fd, reinterpret_cast<const char*>(buf),
                          static_cast<int>(len), 0);
        if (sent <= 0) return false;
#else
        ssize_t sent = ::write(fd, buf, len);
        if (sent <= 0) return false;
#endif
        buf += static_cast<std::size_t>(sent);
        len -= static_cast<std::size_t>(sent);
    }
    return true;
}

static bool sock_read_all(socket_t fd, uint8_t* buf, std::size_t len) {
    while (len > 0) {
#ifdef _WIN32
        int got = ::recv(fd, reinterpret_cast<char*>(buf),
                         static_cast<int>(len), 0);
        if (got <= 0) return false;
#else
        ssize_t got = ::read(fd, buf, len);
        if (got <= 0) return false;
#endif
        buf += static_cast<std::size_t>(got);
        len -= static_cast<std::size_t>(got);
    }
    return true;
}

// ── V3Subscription ────────────────────────────────────────────────────────────

class V3Client;

class V3Subscription : public ISubscription {
public:
    V3Subscription(std::string filter, std::size_t depth, V3Client* client)
        : filter_(std::move(filter))
        , chan_(std::make_shared<Chan<Message>>(depth))
        , client_(client) {}

    // V3Client::subs_ tracks live subscriptions via a raw observer pointer
    // (fan-out needs to reach every subscription without sharing ownership
    // of it — the caller holding the shared_ptr<ISubscription> is the sole
    // owner). Without this destructor, a caller that simply lets that
    // shared_ptr go out of scope (never calling unsubscribe()/close())
    // leaves subs_ holding a dangling pointer: the next inbound PUBLISH fan-
    // out, or client shutdown's per-subscription close_once() sweep, then
    // dereferences freed memory. Deregistering unconditionally on
    // destruction — the same call unsubscribe() already makes — closes that
    // gap regardless of how the caller ends the subscription's lifetime.
    ~V3Subscription() override;

    const std::string& filter() const { return filter_; }

    std::shared_ptr<Chan<Message>> channel() override { return chan_; }

    std::error_code unsubscribe() override;

    std::error_code close() override {
        unsubscribe();
        close_once();
        return {};
    }

    void close_once() {
        std::lock_guard<std::mutex> lk(mu_);
        if (!closed_) {
            closed_ = true;
            chan_->close();
        }
    }

    // Non-blocking deliver (DropNewest policy for v3 client).
    void deliver(const Message& msg) {
        chan_->try_send(msg);
    }

private:
    std::string                    filter_;
    std::shared_ptr<Chan<Message>> chan_;
    V3Client*                      client_;
    std::mutex                     mu_;
    bool                           closed_{false};
};

// ── V3Client ──────────────────────────────────────────────────────────────────

class V3Client : public IClient {
public:
    V3Client(socket_t fd, std::string client_id, uint16_t keepalive_secs)
        : fd_(fd)
        , client_id_(std::move(client_id))
        , keepalive_secs_(keepalive_secs) {}

    ~V3Client() override {
        do_close();
        if (reader_.joinable()) reader_.join();
        if (pinger_.joinable()) pinger_.join();
    }

    void start() {
        reader_ = std::thread([this]{ read_loop(); });
        if (keepalive_secs_ > 0) {
            pinger_ = std::thread([this]{ ping_loop(); });
        }
    }

    // fusa:req REQ-MQTT-026 REQ-MQTT-029 REQ-MQTT-031
    std::error_code publish(std::string_view topic,
                            QoS qos,
                            span<const uint8_t> payload) override {
        if (topic.empty()) return ErrTopicEmpty();
        // Topic name is length-prefixed with 2 bytes on the wire (§1.5.3) and
        // Remaining Length is capped at 268,435,455 (§2.2.3). Reject over-sized
        // fields here so the encoder never silently wraps/misframes the packet.
        if (topic.size() > 65535u) return ErrTopicEmpty();
        // Guard against the *total* PUBLISH Remaining Length exceeding the
        // wire maximum, not just the payload: build_publish's body is
        // 2 (topic length prefix) + topic + [2 (packet id) if QoS>0] +
        // payload, and that full sum is what encode_varlen must represent
        // in <=4 bytes. Checking payload.size() alone would let a large
        // topic push the total over the limit even though this check
        // passed, silently producing a malformed/misframed packet.
        constexpr std::size_t kMaxRemainingLength = 268435455u;
        std::size_t remaining_length = 2u + topic.size() + payload.size();
        if (qos == QoS::AtLeastOnce || qos == QoS::ExactlyOnce) {
            remaining_length += 2u;
        }
        if (remaining_length > kMaxRemainingLength) return ErrPayloadTooLarge();
        if (closed_.load(std::memory_order_acquire)) return ErrClosed();

        uint16_t pkt_id = 0;
        if (qos == QoS::AtLeastOnce || qos == QoS::ExactlyOnce) {
            pkt_id = next_id();
        }

        std::vector<uint8_t> pl(payload.data(), payload.data() + payload.size());
        auto pkt = build_publish(std::string(topic), pl,
                                 static_cast<uint8_t>(static_cast<int>(qos)),
                                 false, pkt_id);
        return sock_send(pkt) ? std::error_code{} : ErrNotConnected();
    }

    // fusa:req REQ-MQTT-027 REQ-MQTT-030 REQ-MQTT-031
    std::pair<std::shared_ptr<ISubscription>, std::error_code>
    subscribe(std::string_view topic,
              QoS qos,
              std::vector<relay::SubscriberOption> opts = {}) override {
        if (topic.empty()) return {nullptr, ErrTopicEmpty()};
        if (closed_.load(std::memory_order_acquire)) return {nullptr, ErrClosed()};

        auto cfg   = relay::apply_options(opts);
        int  depth = cfg.effective_depth(64);

        auto sub = std::make_shared<V3Subscription>(
            std::string(topic), static_cast<std::size_t>(depth), this);

        {
            std::lock_guard<std::mutex> lk(subs_mu_);
            subs_[sub->filter()].push_back(sub.get());
        }

        auto pkt = build_subscribe(std::string(topic),
                                   static_cast<uint8_t>(static_cast<int>(qos)),
                                   next_id());
        if (!sock_send(pkt)) {
            remove_sub(sub.get());
            return {nullptr, ErrNotConnected()};
        }

        return {sub, {}};
    }

    // fusa:req REQ-MQTT-025
    std::error_code close() override {
        do_close();
        return {};
    }

    void remove_sub(V3Subscription* sub) {
        std::lock_guard<std::mutex> lk(subs_mu_);
        auto it = subs_.find(sub->filter());
        if (it == subs_.end()) return;
        auto& vec = it->second;
        vec.erase(std::remove(vec.begin(), vec.end(), sub), vec.end());
    }

    bool sock_send(const std::vector<uint8_t>& pkt) {
        std::lock_guard<std::mutex> lk(send_mu_);
        if (fd_ == kInvalidSocket) return false;
        return sock_write_all(fd_, pkt.data(), pkt.size());
    }

private:
    socket_t    fd_;
    std::string client_id_;
    uint16_t    keepalive_secs_;

    std::mutex                  send_mu_;
    std::mutex                  subs_mu_;
    std::unordered_map<std::string, std::vector<V3Subscription*>> subs_;
    std::atomic<bool>           closed_{false};
    std::atomic<uint32_t>       pkt_id_{0};
    std::thread                 reader_;
    std::thread                 pinger_;

    // fusa:req REQ-MQTT-037 REQ-MQTT-038 — QoS 2 receive-side handshake state.
    // MQTT v3.1.1 §4.3.3: a received QoS 2 PUBLISH is held here (keyed by its
    // packet id) until the matching PUBREL arrives, at which point it is fan-
    // ed out to subscribers exactly once and a PUBCOMP is sent. Holding the
    // message (rather than delivering it at PUBREC time) means a broker-side
    // retransmit of the original PUBLISH before PUBREL is a no-op re-send of
    // PUBREC, not a duplicate delivery.
    std::mutex                              qos2_mu_;
    std::unordered_map<uint16_t, Message>   pending_qos2_;

    uint16_t next_id() {
        uint32_t id = pkt_id_.fetch_add(1, std::memory_order_relaxed) + 1;
        if ((id & 0xFFFF) == 0) id = pkt_id_.fetch_add(1, std::memory_order_relaxed) + 1;
        return static_cast<uint16_t>(id & 0xFFFF);
    }

    void do_close() {
        bool was_closed = closed_.exchange(true, std::memory_order_acq_rel);
        if (!was_closed) {
            {
                std::lock_guard<std::mutex> lk(send_mu_);
                if (fd_ != kInvalidSocket) {
                    sock_write_all(fd_, kDisconnect.data(), kDisconnect.size());
                    // shutdown() before close(): closing fd_ alone does not
                    // reliably unblock reader_'s concurrent blocking read()
                    // on the same fd (POSIX leaves that behavior undefined
                    // across threads; observed hanging indefinitely on
                    // Linux specifically, while apparently not on macOS/
                    // Windows -- exactly the kind of platform difference
                    // this bug class produces). shutdown(SHUT_RDWR/SD_BOTH)
                    // is the portable way to force any in-progress or
                    // future read/recv on this fd in another thread to
                    // return, which reader_.join() below (called from
                    // ~V3Client, after do_close()) depends on to ever
                    // complete.
                    sock_shutdown(fd_);
                    sock_close(fd_);
                    fd_ = kInvalidSocket;
                }
            }
            std::lock_guard<std::mutex> lk(subs_mu_);
            for (auto& kv : subs_) {
                for (auto* sub : kv.second) sub->close_once();
            }
        }
    }

    // fusa:req REQ-MQTT-037 REQ-MQTT-038
    void read_loop() {
        while (!closed_.load(std::memory_order_acquire)) {
            uint8_t hdr_byte = 0;
            if (!sock_read_all(fd_, &hdr_byte, 1)) break;

            // Read variable length
            uint8_t vl_buf[4];
            int     rem_len = 0;
            int     mult    = 1;
            bool    ok      = true;
            for (int i = 0; i < 4; ++i) {
                if (!sock_read_all(fd_, &vl_buf[i], 1)) { ok = false; break; }
                rem_len += (vl_buf[i] & 0x7F) * mult;
                if ((vl_buf[i] & 0x80) == 0) break;
                mult *= 128;
                if (i == 3) { ok = false; break; } // malformed
            }
            if (!ok) break;

            std::vector<uint8_t> body(static_cast<std::size_t>(rem_len));
            if (rem_len > 0 && !sock_read_all(fd_, body.data(), body.size())) break;

            uint8_t pkt_type = hdr_byte & 0xF0;
            if (pkt_type == (kPktPUBLISH & 0xF0)) {
                if (!handle_publish(hdr_byte, body)) break;
            } else if (pkt_type == (kPktPUBACK & 0xF0)) {
                // QoS 1 ACK received
            } else if (pkt_type == (kPktPUBREL & 0xF0)) {
                // fusa:req REQ-MQTT-037 REQ-MQTT-038 — QoS 2 receive-side
                // handshake step 2 (§4.3.3): deliver the held message and
                // reply PUBCOMP.
                handle_pubrel(body);
            } else if (pkt_type == (kPktSUBACK & 0xF0)) {
                // SUBACK received
            } else if (pkt_type == (kPktPINGRESP & 0xF0)) {
                // keepalive pong
            }
        }

        // Close all subscriptions when connection drops.
        std::lock_guard<std::mutex> lk(subs_mu_);
        for (auto& kv : subs_) {
            for (auto* sub : kv.second) sub->close_once();
        }
    }

    // fusa:req REQ-MQTT-037 REQ-MQTT-038
    // Returns false when the packet was malformed in a way that requires the
    // Network Connection to be closed per MQTT-3.3.1-4 (caller must stop the
    // read loop in that case); returns true otherwise, including for other
    // malformed-but-droppable cases where only this one PUBLISH is skipped.
    bool handle_publish(uint8_t hdr, const std::vector<uint8_t>& body) {
        // MQTT v3.1.1 §3.3.1.2 QoS: "A PUBLISH Packet MUST NOT have both QoS
        // bits set to 1. If a Server or Client receives a PUBLISH Packet
        // which has both QoS bits set to 1 it MUST close the Network
        // Connection [MQTT-3.3.1-4]." Reject before casting into the QoS
        // enum so an out-of-range value is never silently treated as QoS 0.
        uint8_t qos_bits = (hdr >> 1) & 0x03;
        if (qos_bits == 0x03) {
            do_close();
            return false;
        }
        QoS  qos    = static_cast<QoS>(qos_bits);
        bool retain = (hdr & 0x01) != 0;

        if (body.size() < 2) return true;
        std::size_t offset    = 0;
        uint16_t    topic_len = (static_cast<uint16_t>(body[0]) << 8) |
                                 static_cast<uint16_t>(body[1]);
        offset += 2;
        if (body.size() < offset + topic_len) return true;
        std::string topic(reinterpret_cast<const char*>(body.data() + offset),
                          topic_len);
        offset += topic_len;

        uint16_t packet_id = 0;
        if (qos == QoS::AtLeastOnce || qos == QoS::ExactlyOnce) {
            if (body.size() < offset + 2) return true;
            packet_id = (static_cast<uint16_t>(body[offset]) << 8) |
                         static_cast<uint16_t>(body[offset + 1]);
            offset += 2;
        }

        if (offset > body.size()) return true;
        std::vector<uint8_t> payload(body.begin() + static_cast<ptrdiff_t>(offset),
                                      body.end());

        Message msg;
        msg.topic     = topic;
        msg.payload   = std::move(payload);
        msg.qos       = qos;
        msg.retained  = retain;
        msg.packet_id = packet_id;

        if (qos == QoS::AtLeastOnce) {
            // fusa:req REQ-MQTT-038
            fan_out(topic, msg);
            sock_send(build_puback(packet_id));
        } else if (qos == QoS::ExactlyOnce) {
            // MQTT v3.1.1 §4.3.3 QoS 2: hold the message until the matching
            // PUBREL arrives (see handle_pubrel) rather than delivering it
            // here — a broker retransmit of this same PUBLISH before PUBREL
            // (DUP=1, same packet id) must not cause a duplicate delivery.
            // Re-inserting under the same packet_id key is idempotent, so a
            // retransmit is handled correctly even if it is not itself
            // identical to the first copy.
            {
                std::lock_guard<std::mutex> lk(qos2_mu_);
                pending_qos2_[packet_id] = msg;
            }
            // fusa:req REQ-MQTT-037 REQ-MQTT-038
            sock_send(build_pubrec(packet_id));
        } else {
            fan_out(topic, msg);
        }
        return true;
    }

    // fusa:req REQ-MQTT-037 REQ-MQTT-038
    // Completes the QoS 2 receive handshake: MQTT v3.1.1 §4.3.3 step 2 —
    // on receiving PUBREL for a packet id this client PUBREC'd, deliver the
    // held message exactly once and reply PUBCOMP. A PUBREL for an unknown
    // (already-completed or never-seen) packet id still gets a PUBCOMP —
    // §4.3.3 requires the receiver to respond even to a retransmitted
    // PUBREL so the sender's own handshake can complete.
    void handle_pubrel(const std::vector<uint8_t>& body) {
        if (body.size() < 2) return;
        uint16_t packet_id = (static_cast<uint16_t>(body[0]) << 8) |
                              static_cast<uint16_t>(body[1]);

        std::optional<Message> msg;
        {
            std::lock_guard<std::mutex> lk(qos2_mu_);
            auto it = pending_qos2_.find(packet_id);
            if (it != pending_qos2_.end()) {
                msg = std::move(it->second);
                pending_qos2_.erase(it);
            }
        }
        if (msg) fan_out(msg->topic, *msg);

        sock_send(build_pubcomp(packet_id));
    }

    // fusa:req REQ-MQTT-037 — fan out to matching subscriptions.
    void fan_out(const std::string& topic, const Message& msg) {
        std::lock_guard<std::mutex> lk(subs_mu_);
        for (auto& kv : subs_) {
            if (match_topic(kv.first, topic)) {
                for (auto* sub : kv.second) sub->deliver(msg);
            }
        }
    }

    void ping_loop() {
        using namespace std::chrono;
        auto interval = seconds(keepalive_secs_);
        while (!closed_.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(interval);
            if (closed_.load(std::memory_order_acquire)) break;
            sock_send(kPingReq);
        }
    }
};

// ── V3Subscription::~V3Subscription / unsubscribe ─────────────────────────────

// Deregisters from V3Client::subs_ unconditionally (idempotent — a prior
// explicit unsubscribe()/close() call has already done this, so this is a
// no-op erase-of-nothing in that case). See the declaration's comment for
// the dangling-pointer bug this closes.
V3Subscription::~V3Subscription() {
    if (client_) {
        client_->remove_sub(this);
    }
}

std::error_code V3Subscription::unsubscribe() {
    if (client_) {
        auto pkt = build_unsubscribe(filter_, 0);
        client_->sock_send(pkt);
        client_->remove_sub(this);
    }
    return {};
}

// ── Public factory: Dial ──────────────────────────────────────────────────────

std::shared_ptr<IClient> dial(const std::string& addr,
                              const std::string& client_id,
                              uint16_t keepalive_secs) {
#ifdef _WIN32
    static bool wsa_inited = []() {
        WSADATA d;
        return WSAStartup(MAKEWORD(2,2), &d) == 0;
    }();
    (void)wsa_inited;
#endif

    // Parse host:port
    std::string host = addr;
    std::string port = "1883";
    auto colon = addr.rfind(':');
    if (colon != std::string::npos) {
        host = addr.substr(0, colon);
        port = addr.substr(colon + 1);
    }

    struct addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0) {
        return nullptr;
    }

    socket_t fd = kInvalidSocket;
    for (auto* p = res; p != nullptr; p = p->ai_next) {
        fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd == kInvalidSocket) continue;
        if (::connect(fd, p->ai_addr, static_cast<int>(p->ai_addrlen)) == 0) break;
        sock_close(fd);
        fd = kInvalidSocket;
    }
    freeaddrinfo(res);

    if (fd == kInvalidSocket) return nullptr;

    // Send CONNECT
    auto connect_pkt = build_connect(client_id, keepalive_secs);
    if (!sock_write_all(fd, connect_pkt.data(), connect_pkt.size())) {
        sock_close(fd);
        return nullptr;
    }

    // Read CONNACK (4 bytes: 0x20 0x02 flags return_code)
    uint8_t connack[4] = {};
    if (!sock_read_all(fd, connack, 4) || connack[0] != kPktCONNACK || connack[3] != 0) {
        sock_close(fd);
        return nullptr;
    }

    auto client = std::make_shared<V3Client>(fd, client_id, keepalive_secs);
    client->start();
    return client;
}

} // namespace v3
} // namespace mqtt
