# Changelog

All notable changes to cpp-MQTT are documented here.

## [Unreleased]

## [0.1.0] — 2026-06-19

### Added

- `include/mqtt/mqtt.hpp` — `IClient`, `ISubscription`, `Message`, `QoS`, `match_topic`, sentinel errors, RELAY adapter (`adapt()`), back-pressure options
- `include/mqtt/relay.hpp` — RELAY spec v1.10 types: `Protocol`, `Message`, `Errc`, `INode`, `IHealthProvider`, `IMetricsProvider`, `IDrainer`, `SubscriberConfig`
- `include/mqtt/channel.hpp` — `mqtt::Chan<T>` bounded thread-safe FIFO channel (DropNewest / DropOldest / Block back-pressure policies)
- `src/mock/` — in-process `Broker` with metrics, health, drain; `MockClient`; `MockSubscription`
- `src/v3/` — MQTT v3.1.1 TCP client: CONNECT/CONNACK handshake, PUBLISH/SUBSCRIBE/PUBACK, keepalive ping, background reader thread
- `tests/` — 102 Catch2 tests covering relay types, MQTT types, mock broker lifecycle, concurrency, RELAY adapter, v3 packet encoding, integration
- `requirements/requirements.json` — 44 machine-readable requirements (REQ-MQTT-001 through REQ-MQTT-044)
- CI pipeline: multi-platform build/test, coverage gate (70%), clang-tidy, ASan/UBSan, cpp-FuSa ASIL-B, RELAY conformance, DCO, release
- Safety stubs: FMEA, safety case, TARA, safety plan
