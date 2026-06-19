# Changelog

All notable changes to cpp-MQTT are documented here.

## [Unreleased]

## [0.3.1] — 2026-06-19

### Changed

- Bump `relay::kSpecVersion` from `"1.10"` to `"1.11"` — RELAY v1.11 removed the C++ CLI
  conformance waiver; cpp-MQTT already provides the `cpp-mqtt` binary (v0.3.0) so no new
  implementation is required (REQ-MQTT-001)
- Update all spec version references in headers, docs, requirements, and tests to v1.11

## [0.3.0] — 2026-06-19

### Added

- `src/cli/` — RELAY §11-conformant `cpp-mqtt` CLI binary: mandatory commands (`version`,
  `capabilities`, `status`) and optional commands (`connect`, `convert`, `send`, `subscribe`)
  (REQ-MQTT-061 through REQ-MQTT-067)
- `src/cli/json_relay.hpp` — header-only JSON serialisation for `relay::Message` and
  `mqtt::Message` via nlohmann/json ADL; base64 encode/decode; RFC 3339 timestamp with
  Go-compatible zero-time sentinel (`0001-01-01T00:00:00Z`) for `relay interop` normalisation
- `src/cli/convert.cpp` — `convert --protocol MQTT` black-box oracle (REQ-MQTT-065)
- `src/cli/stream.cpp` — `connect`, `send`, `subscribe` commands with SIGINT watcher thread
  (REQ-MQTT-064 REQ-MQTT-066 REQ-MQTT-067)
- `tests/test_cli.cpp` — 15 Catch2 tests covering base64, timestamp, JSON round-trips, and all
  `convert` exit codes (fusa:test REQ-MQTT-061 through REQ-MQTT-065)
- nlohmann/json v3.11.3 fetched via CMake FetchContent (header-only, CLI-only dependency)
- Requirements REQ-MQTT-061 through REQ-MQTT-067 added to `requirements/requirements.json`

## [0.2.0] — 2026-06-19

### Added

- Full safety documentation pack: `SAFETY_MANUAL.md`, `HARA.md`, `FMEA.md`, `TARA.md`,
  `SAFETY_PLAN.md`, `SAFETY_CASE.md` aligned to ISO 26262 ASIL-B / IEC 61508 SIL-2 / DO-178C DAL-B
- `SECURITY.md` — vulnerability disclosure policy
- `CHANGELOG.md` — this file
- CI: ASan/UBSan sanitiser build, clang-tidy lint, `relay conform --strict` gate, SBOM and
  build provenance (SLSA) via `cpfusa` action
- `requirements/requirements.json` extended to REQ-MQTT-001 through REQ-MQTT-060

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
