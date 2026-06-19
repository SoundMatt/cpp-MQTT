# cpp-MQTT Roadmap

## Vision

cpp-MQTT is a modern C++ MQTT client library built for safety-critical vehicle-signal and IoT applications.

Focused on:
- Clean, swappable transport interface (mock → v3 → v5)
- RELAY spec v1.11 conformance — plug-in replacement for go-mqtt and rust-MQTT
- Safety-oriented development (cpp-FuSa, ASIL-B / SIL-2)
- Zero mandatory external dependencies (Catch2 is test-only)
- C++17 minimum, C++20 optional enhancements

## Release Plan

| Version | Theme |
|---|---|
| **v0.1** | Foundation: IClient, ISubscription, mock broker, v3.1.1 TCP client, CI, requirements ✅ |
| v0.2 | MQTT v5.0 client (`src/v5/`) — user properties, response topic, correlation data |
| v0.3 | TLS / mTLS transport (OpenSSL + platform TLS backends) |
| v0.4 | WebSocket transport (`src/v3/websocket.cpp`) |
| v0.5 | QoS 2 (ExactlyOnce) in v3 and v5 clients |
| v0.6 | Retained message support in mock broker (retained flag in IClient::publish) |
| v0.7 | Will message support (LWT) in v3 client |
| v0.8 | COVESA VISSR bridge — map VSS dot-paths to MQTT slash-paths |
| v0.9 | Embedded minimal broker (`src/broker/`) for integration tests |
| v0.10 | OpenTelemetry adapter bridging `IMetricsProvider` counters to OTel |
| v1.0 | Stable API, full ASIL-B safety certification artifacts |
