# cpp-MQTT Roadmap

## Vision

cpp-MQTT is a modern C++ MQTT client library built for safety-critical vehicle-signal and IoT applications.

Focused on:
- Clean, swappable transport interface (mock → v3 → v5)
- RELAY spec v1.10 conformance — plug-in replacement for go-mqtt and rust-MQTT
- Safety-oriented development (cpp-FuSa, ASIL-B / SIL-2)
- Zero mandatory external dependencies (Catch2 is test-only)
- C++17 minimum, C++20 optional enhancements

## Release Plan

| Version | Theme |
|---|---|
| **v0.1** | Foundation: IClient, ISubscription, mock broker, v3.1.1 TCP client, CI, requirements ✅ |
| **v0.5** | Interop testing infrastructure — live Mosquitto broker round-trip + third-party `mosquitto_pub`/`mosquitto_sub` CLI verification (`mqtt-interop` CI job) ✅ |
| v0.6 | MQTT v5.0 client (`src/v5/`) — user properties, response topic, correlation data |
| v0.7 | TLS / mTLS transport (OpenSSL + platform TLS backends) |
| v0.8 | WebSocket transport (`src/v3/websocket.cpp`) |
| v0.9 | QoS 2 (ExactlyOnce) in v3 and v5 clients — v3 **receive-side** handshake (PUBREC → PUBREL → PUBCOMP, MQTT v3.1.1 §4.3.3) done in 0.8.0 ✅; v3 publish-side retry/resend state machine and the v5 client both still open |
| v0.10 | Retained message support in mock broker (retained flag in IClient::publish) |
| v0.11 | Will message support (LWT) in v3 client |
| v0.12 | COVESA VISSR bridge — map VSS dot-paths to MQTT slash-paths |
| v0.13 | Embedded minimal broker (`src/broker/`) for integration tests |
| v0.14 | OpenTelemetry adapter bridging `IMetricsProvider` counters to OTel |
| v1.0 | Stable API, full ASIL-B safety certification artifacts |

## Interop testing — a real gap beyond the in-process mock broker

`src/mock/` gives every other test in this repo a zero-dependency broker,
and `tests/test_v3.cpp` already had a real-broker round-trip test (gated on
the `MQTT_BROKER` env var). Neither of those proves cpp-MQTT's MQTT v3.1.1
wire encoding is actually correct, standards-conformant MQTT that a
genuinely independent implementation can talk to — a self-consistent mock,
or cpp-MQTT talking only to itself, both risk cpp-MQTT and its own test
suite sharing the same misreading of the spec. Mirrors the same gap
rust-DDS's ROADMAP.md identified for RTPS (rust-DDS#31, rust-DDS#33) and
closes it the same way: a real, independent peer.

For MQTT this independent peer is much simpler to stand up than DDS's
CycloneDDS or a CAN bus peer — no discovery multicast, no native OS
privileges, no second language runtime. A real Eclipse Mosquitto broker (a
Docker container started in CI) plus Mosquitto's own bundled
`mosquitto_pub`/`mosquitto_sub` CLI tools (`apt install mosquitto-clients`)
are enough:

- **Real-broker round-trip (deliverable 1/2)** — cpp-MQTT's own
  `v3::dial()` Publisher and Subscriber, both talking to a real Mosquitto
  broker over real TCP, publish a message and verify field-exact receipt.
  Already existed as `tests/test_v3.cpp`'s `MQTT_BROKER`-gated integration
  test; the `mqtt-interop` CI job (`.github/workflows/ci.yml`) is what
  actually wires a real broker up to it in CI for the first time.
- **Third-party-peer interop (deliverable 2/2)** — `tests/test_mosquitto_interop.cpp`,
  gated behind the `CPPMQTT_INTEROP_TESTS` CMake option (default `OFF`, a
  separate `cppmqtt_mosquitto_interop_tests` binary so the default
  `cmake --build && ctest` sweep stays exactly as fast and
  dependency-free as before). Two directions, both against the real
  broker:
  - cpp-MQTT publishes via its own API; `mosquitto_sub` independently
    subscribes and verifies the payload arrives byte-for-byte.
  - `mosquitto_pub` independently publishes; cpp-MQTT subscribes via its
    own API and verifies correct receipt and decoding.

CI wiring: the `mqtt-interop` job (`.github/workflows/ci.yml`) `docker
pull`s + `docker run`s a real `eclipse-mosquitto` broker as a plain job
step, not a GitHub Actions `services:` container — a `services:` container
is pulled by the runner *before* any job step runs, so a failed pull there
hard-fails the whole job with no chance to catch and skip it, which is
exactly the scenario this job needs to survive gracefully (observed in
practice: PR #14's first CI run hit a transient `docker pull` timeout
against `registry-1.docker.io`). No custom config/volume mount is needed —
the current published image's default `mosquitto.conf` already sets
`listener 1883` + `allow_anonymous true` (verified directly). The job
retries the pull up to 3 times, then polls the broker port for up to 20s
once it's running, and — mirroring rust-DDS's own `cyclone-interop` CI
job's probe-then-skip-cleanly posture — emits an `::notice::` and exits 0
(not red) rather than hard-failing if the broker never becomes reachable —
a real, environment-dependent broker container is not something ordinary
CI runs should be blocked on.
