# System Boundary Diagram — cpp-MQTT

**Document:** BD-MQTT-001  
**Version:** 0.1.0 | **Date:** 2026-06-19  
**Standard:** ISO 26262-9 §7.4, IEC 61508-3 §7.4

---

## System Context

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                          EXTERNAL ENVIRONMENT                               │
│                                                                             │
│   ┌─────────────────┐        ┌─────────────────┐        ┌───────────────┐  │
│   │  MQTT Broker    │        │  Vehicle ECU /  │        │  Application  │  │
│   │  (Real or Mock) │        │  Platform OS    │        │  (Consumer)   │  │
│   │  ASIL-B or QM  │        │  Linux / AUTOSAR│        │  ASIL-B..D   │  │
│   └────────┬────────┘        └────────┬────────┘        └──────┬────────┘  │
│            │TCP/IP (v3 only)          │POSIX threads           │           │
└────────────┼──────────────────────────┼────────────────────────┼───────────┘
             │                          │                         │
═════════════╪══════════════════════════╪═════════════════════════╪══════════
             │          SYSTEM BOUNDARY (cpp-MQTT v0.1.0)         │
═════════════╪══════════════════════════╪═════════════════════════╪══════════
             │                          │                         │
   ┌─────────▼──────────────────────────▼─────────────────────────▼────────┐
   │                         cpp-MQTT Library                               │
   │                                                                        │
   │  ┌─────────────────────────────────────────────────────────────────┐  │
   │  │  Public API (include/mqtt/)                                     │  │
   │  │                                                                 │  │
   │  │  mqtt.hpp: IClient, ISubscription, Message, QoS, match_topic,  │  │
   │  │            adapt(), span<T>, BackPressurePolicy, Errc           │  │
   │  │  relay.hpp: INode, Protocol, relay::Message, relay::Errc,      │  │
   │  │             IHealthProvider, IMetricsProvider, IDrainer         │  │
   │  │  channel.hpp: Chan<T> (bounded thread-safe FIFO)               │  │
   │  └────────────────────────────┬────────────────────────────────────┘  │
   │                               │                                        │
   │  ┌────────────────────────────▼────────────────────────────────────┐  │
   │  │  Implementation Modules (src/)                                  │  │
   │  │                                                                 │  │
   │  │  ┌──────────────┐  ┌──────────────────┐  ┌──────────────────┐  │  │
   │  │  │  mqtt.cpp    │  │  relay.cpp        │  │  mock/broker.cpp │  │  │
   │  │  │  match_topic │  │  error category   │  │  BrokerImpl      │  │  │
   │  │  │  to/from_rm  │  │  parse_protocol   │  │  MockClient      │  │  │
   │  │  │  NodeAdapter │  │  to_string        │  │  MockSub         │  │  │
   │  │  └──────────────┘  └──────────────────┘  └──────────────────┘  │  │
   │  │                                                                 │  │
   │  │  ┌────────────────────────────────────────────────────────────┐ │  │
   │  │  │  v3/ (MQTT v3.1.1 TCP Client)                             │ │  │
   │  │  │  packet.cpp: CONNECT / PUBLISH / SUBSCRIBE / PUBACK       │ │  │
   │  │  │  client.cpp: V3Client, read_loop, ping_loop               │ │  │
   │  │  └────────────────────────────────────────────────────────────┘ │  │
   │  └─────────────────────────────────────────────────────────────────┘  │
   └────────────────────────────────────────────────────────────────────────┘
```

---

## Interface Definitions

### External Interfaces (System Boundary Crossing)

| Interface | Direction | Type | ASIL |
|:----------|:----------|:-----|:-----|
| `IClient::publish()` | Inbound | `std::string_view, QoS, span<uint8_t>` → `std::error_code` | ASIL-B |
| `IClient::subscribe()` | Inbound | `std::string_view, QoS, opts` → `(ISubscription*, error_code)` | ASIL-B |
| `IClient::close()` | Inbound | `void` → `std::error_code` | ASIL-B |
| `ISubscription::channel()` | Outbound | `shared_ptr<Chan<Message>>` | ASIL-B |
| `Chan<T>::recv()` | Outbound | `optional<T>` | ASIL-B |
| `relay::INode::send()` | Inbound | `relay::Message` → `std::error_code` | ASIL-B |
| `relay::INode::subscribe()` | Inbound | `opts` → `(Chan<relay::Message>*, error_code)` | ASIL-B |
| `TCP socket (v3)` | Bidirectional | POSIX `read()/write()` over AF_INET | QM |
| `IHealthProvider::health()` | Outbound | `relay::Health` | QM |
| `IMetricsProvider::metrics()` | Outbound | `relay::Metrics` | QM |

### Internal Interfaces (Within System Boundary)

| Interface | From | To |
|:----------|:-----|:---|
| `BrokerImpl::route()` | MockClient::publish() | MockSubscription::deliver() |
| `BrokerImpl::register_sub()` | MockClient::subscribe() | BrokerImpl.subs_ map |
| `BrokerImpl::deregister_sub()` | MockSubscription::unsubscribe() | BrokerImpl.subs_ map |
| `NodeAdapter → IClient` | NodeAdapter::send() | IClient::publish() |
| `NodeAdapter → IClient` | NodeAdapter::subscribe() | IClient::subscribe() |

---

## Dependency Diagram (Mermaid)

```mermaid
graph TD
    APP["Application<br/>(Consumer / Publisher)"]
    RELAY["relay::INode<br/>(adapt())"]
    CLIENT["IClient<br/>(MockClient / V3Client)"]
    SUB["ISubscription<br/>(MockSub / V3Sub)"]
    CHAN["Chan&lt;T&gt;<br/>(channel.hpp)"]
    BROKER["BrokerImpl<br/>(mock only)"]
    TCP["TCP Socket<br/>(v3 only)"]
    MQTTBROKER["MQTT Broker<br/>(external)"]

    APP -->|publish / subscribe| CLIENT
    APP -->|send / subscribe| RELAY
    RELAY -->|wraps| CLIENT
    CLIENT -->|subscribe returns| SUB
    SUB -->|channel()| CHAN
    APP -->|recv()| CHAN
    CLIENT -->|route()| BROKER
    BROKER -->|deliver()| CHAN
    CLIENT -->|TCP I/O| TCP
    TCP -->|MQTT packets| MQTTBROKER
```

---

## Boundary Assumptions

1. The OS scheduler and POSIX mutex implementation are assumed correct and outside the boundary.
2. The TCP network stack and socket API are assumed correct and outside the boundary.
3. `std::allocator` heap allocation is assumed correct (memory exhaustion is a platform concern).
4. Catch2 is a test-only dependency; it is not part of the library boundary.
5. The MQTT broker (real or mock) is outside the system boundary for v3 client deployments.
