# Software Architecture Description — cpp-MQTT

**Document:** SWAD-MQTT-001  
**Version:** 0.1.0 | **Date:** 2026-06-19  
**Standard:** ISO 26262-6:2018 §7 | IEC 61508-3:2010 §7.2 | DO-178C §5.2

---

## 1. Architecture Overview

cpp-MQTT uses a **layered adapter architecture** with strict interface separation:

```
┌─────────────────────────────────────────────────────────────────┐
│  Layer 3 — RELAY Adapter (mqtt::adapt())                        │
│  Wraps IClient as relay::INode for protocol-agnostic routing    │
├─────────────────────────────────────────────────────────────────┤
│  Layer 2 — MQTT Interface (IClient / ISubscription)             │
│  Publish/subscribe contract; error sentinel definitions         │
├─────────────────────────────────────────────────────────────────┤
│  Layer 1 — Transport Implementations                            │
│  ┌──────────────────────┐  ┌──────────────────────────────────┐ │
│  │  mock::BrokerImpl    │  │  v3::V3Client                    │ │
│  │  (in-process, test)  │  │  (TCP, MQTT v3.1.1, production)  │ │
│  └──────────────────────┘  └──────────────────────────────────┘ │
├─────────────────────────────────────────────────────────────────┤
│  Layer 0 — Channel Primitive (mqtt::Chan<T>)                    │
│  Bounded thread-safe FIFO; back-pressure; close signalling      │
└─────────────────────────────────────────────────────────────────┘
```

---

## 2. Component Descriptions

### 2.1 Chan<T> (Layer 0)

- **File:** `include/mqtt/channel.hpp`
- **Role:** Bounded, thread-safe first-in-first-out queue using `std::mutex` + `std::condition_variable`
- **Capacity:** Fixed at construction; no dynamic growth
- **Back-pressure:** DropNewest / DropOldest / Block configured per subscription
- **Close semantics:** `close()` sets `closed_` flag and wakes all waiters; subsequent `send` returns false; `recv` drains then returns `nullopt`
- **Thread model:** One producer, one consumer (AoU-8)

### 2.2 IClient / ISubscription (Layer 2)

- **Files:** `include/mqtt/mqtt.hpp`, `src/mqtt.cpp`
- **Role:** Pure abstract interface defining the MQTT client contract
- **Error model:** All methods return `std::error_code`; no exceptions in public API
- **Lifecycle:** publish() → subscribe() → ISubscription::close() → IClient::close()

### 2.3 mock::BrokerImpl (Layer 1 — Test)

- **Files:** `src/mock/broker.hpp`, `src/mock/broker.cpp`
- **Role:** In-process broker for zero-dependency testing; implements IHealthProvider, IMetricsProvider, IDrainer
- **Routing:** `route()` iterates all registered subscriptions via `match_topic()`; delivers under per-subscription `send_mu_`
- **Retained messages:** `retained_` map stores last message per topic with `retained=true`; delivered to new subscribers
- **Thread model:** Concurrent publish from multiple threads; concurrent subscribe/unsubscribe; all protected by `mu_` + per-sub `send_mu_`

### 2.4 v3::V3Client (Layer 1 — Production)

- **Files:** `src/v3/client.hpp`, `src/v3/client.cpp`, `src/v3/packet.hpp`, `src/v3/packet.cpp`
- **Role:** MQTT v3.1.1 TCP client; implements IClient
- **Threads:** Two background threads — `read_loop` (receive) + `ping_loop` (keepalive)
- **Protocol:** CONNECT → CONNACK → {PUBLISH, SUBSCRIBE, PUBACK, PINGREQ/PINGRESP} → DISCONNECT
- **Cross-platform:** POSIX `socket()/connect()` on Linux/macOS; WinSock2 on Windows

### 2.5 NodeAdapter / adapt() (Layer 3)

- **File:** `src/mqtt.cpp`
- **Role:** Adapts any IClient to relay::INode; enables protocol-agnostic relay routing
- **Subscribe bridge:** One detached background thread per `subscribe()` call; converts `mqtt::Message` to `relay::Message` using `to_relay_message()`
- **Null safety:** Null client_ checked in send() and subscribe() before dereference

---

## 3. Data Flow

### 3.1 Publish Path (Mock Broker)

```
Application
  │ IClient::publish(topic, qos, payload)
  ▼
MockClient::publish()
  │ [validate: empty topic, length, wildcards, null bytes, payload size]
  │ [acquire client_mu_]
  ▼
BrokerImpl::route(msg)
  │ [acquire broker_mu_ → snapshot matching subs → release broker_mu_]
  ▼
MockSubscription::deliver(msg)  [for each matched subscription]
  │ [acquire send_mu_]
  │ [check closed_]
  │ [apply back-pressure policy]
  ▼
Chan<Message>::try_send() / send() / send_drop_oldest()
```

### 3.2 Subscribe + Receive Path (Mock Broker)

```
Application
  │ IClient::subscribe(filter, qos, opts)
  ▼
MockClient::subscribe()
  │ [acquire client_mu_]
  │ [create MockSubscription]
  ▼
BrokerImpl::register_sub()
  │ [acquire broker_mu_] [add raw ptr to subs_ map]
  ▼
MockClient::subscribe() returns shared_ptr<ISubscription>

Application
  │ sub->channel()->recv()
  ▼
Chan<Message>::recv()
  │ [wait on CV if empty and not closed]
  ▼
returns optional<Message>
```

---

## 4. Concurrency Model

| Lock | Protected Data | Acquisition Contexts |
|:-----|:---------------|:---------------------|
| `MockClient::mu_` | `closed_` flag | publish(), subscribe(), close() |
| `BrokerImpl::mu_` | `subs_` map, `retained_` map | route() (briefly), register_sub(), deregister_sub(), retained_for() |
| `MockSubscription::send_mu_` | `closed_` flag, channel send | deliver(), close() |
| `Chan<T>::mu_` | queue deque, closed flag | send(), try_send(), recv(), close() |

**Total lock ordering (must not be violated):**
```
client_mu_ → broker_mu_ → send_mu_ → chan_mu_
```

---

## 5. Memory Model

All heap allocations occur at object construction. No dynamic allocation in hot paths:
- `Chan<T>` queue is `std::deque<T>` which can grow up to `capacity_` (fixed at construction)
- `Message.payload` is `std::vector<uint8_t>` copied once at publish() time
- Retained message map is bounded by topic namespace; entries replaced not accumulated

---

## 6. Error Propagation

All errors flow upward through `std::error_code` return values. No error is discarded
without either returning it to the caller or incrementing `error_count` / `drop_count`.

```
Validation error  ──► returned immediately (before lock)
Closed state      ──► ErrClosed() returned to caller
Drop (back-press) ──► drop_count incremented; false returned from deliver()
Channel closed    ──► nullopt returned from recv()
TCP error (v3)    ──► read_loop closes client; subsequent calls return ErrClosed
```
