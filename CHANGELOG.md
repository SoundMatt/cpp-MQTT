# Changelog

All notable changes to cpp-MQTT are documented here.

## [Unreleased]

## [0.7.0] — 2026-07-30

### Fixed

- CI's reference `relay` CLI install (`.github/workflows/ci.yml`'s `relay-conform` job) now targets `go install github.com/SoundMatt/RELAY/v2/cmd/relay@v2.0.4` instead of the bare `github.com/SoundMatt/RELAY/cmd/relay@latest`. RELAY's v2.0 MAJOR bump added a `/v2` module-path suffix (Go semantic import versioning; RELAY#70); the old bare path silently kept resolving `@latest` to the last pre-`/v2` tag, `v1.14.0`, meaning CI had been gating conformance against a spec version three releases stale (missing v1.12, v1.13, v1.14's fixes and all of v2.0) and would have resolved to it forever, since no v2.x tag exists under the old path. Pinned to an explicit version rather than `@latest`, matching this repo's existing "pin, don't float" convention (see the `cpp-FuSa@v0.15.0` CI/release pin, v0.5.0).
- `relay::SubscriberOptions` (`include/mqtt/relay.hpp`) now has the `event_id`/`topic_name` fields RELAY spec v1.13 added to the §18.2 C++ binding (present in Go's `relay.SubscriberConfig` since v1.0, only formalised for C++ in v1.13). MQTT correctly ignores both per §18.2's routing-key rules (SOMEIP/DDS-only), but the struct itself must carry the fields to conform. Found by diffing RELAY's `spec/relay-spec.md` §18.2 across v1.12→v1.13 while auditing this jump for general (non-RCP) conformance requirements, not by `relay conform`/`relay interop` (§17: both are black-box CLI tools and can't see C++ header shape).
- `relay::IDrainer::close_with_drain` (`include/mqtt/relay.hpp`, `src/mock/broker.hpp`, `src/mock/broker.cpp`) now takes a `relay::Context` instead of a bare `std::chrono::milliseconds` timeout, matching the `Drainer::close_with_drain(Context ctx)` shape RELAY spec v1.13 formalised for the §18.2 C++ binding (mirroring how `INode::send`/`ICaller::call` already take `Context`, per §9.2's `CloseWithDrain(ctx context.Context) error`). `mock::Broker`'s drain loop now checks `ctx.done()` instead of a locally-computed deadline; behavior (bounded wait, `ErrTimeout` + drop-counting on expiry) is unchanged. **Breaking for callers of `Broker::close_with_drain`**: replace a bare duration with `relay::Context::with_timeout(duration)`.

Verified against a locally-built RELAY v2.0.4 `relay` CLI: `relay conform --strict ./build/cpp-mqtt` and `relay interop --strict --protocol MQTT ./build/cpp-mqtt` both PASS. Read RELAY spec CHANGELOG v1.12/v1.13/v1.14/v2.0 in full; v2.0's only breaking change (RCP canonical-type replacement) doesn't touch MQTT, v1.12 (`"c"` as a CLI `language` value) and v1.14 (§13.7.2 RCP/DDS module-name registry) don't apply to this implementation, v1.13's CLI-level bug fixes (golden error-vector embed, `relay interop`/`relay conform` argument handling) don't change any expected cpp-MQTT behavior — the two binding-shape gaps above are the only conformance-relevant fallout, both fixed here.

## [0.6.0] — 2026-07-30

### Fixed

- `encode_varlen` (`src/v3/packet.cpp`) no longer emits an unbounded/malformed Remaining Length field for oversized input: the encode loop is now hard-bounded to the MQTT 3.1.1 §2.2.3 maximum of 4 bytes (268,435,455), with an explicit clamp so an over-limit value can never leave the loop with its continuation bit still set on the 4th byte — the class of wire-desync bug where a permissive decoder would try to read a nonexistent 5th length byte from whatever came next in the stream
- `V3Client::publish` (`src/v3/client.cpp`) now rejects a PUBLISH whose *total* Remaining Length (2-byte topic-length prefix + topic + optional 2-byte packet id for QoS 1/2 + payload) would exceed 268,435,455, returning `ErrPayloadTooLarge`; previously only the in-process mock guarded payload size at all, and only against the payload alone, so a real client could still be pushed over the wire maximum by a large topic even with a payload under the limit
- `encode_str`/`encode_bytes` (`src/v3/packet.cpp`) now clamp to the MQTT UTF-8 string/binary-data maximum of 65,535 bytes instead of writing a `size() >> 8` / `size() & 0xFF` length prefix that silently wrapped for inputs >= 65,536 bytes, producing a length prefix that disagreed with the actual bytes written (a silent frame-corruption defect on the real TCP client path, which had no upstream topic-length guard)
- `match_topic` (`src/mqtt.cpp`) now correctly handles a `+` single-level wildcard combined with a trailing `#` multi-level wildcard (MQTT §4.7.1), e.g. `sport/+/#` matching `sport/tennis/player1`; the previous `prefix/#` fast path did a literal string-prefix comparison that never wildcard-expanded a `+` inside the prefix, so any subscription combining the two wildcards silently matched nothing

## [0.5.0] — 2026-07-27

### Added

- Live interop testing infrastructure — cpp-MQTT tested against a real, independent Eclipse Mosquitto broker rather than only its own in-process mock broker (`ROADMAP.md`'s "Interop testing" section):
  - `tests/test_mosquitto_interop.cpp` (new `CPPMQTT_INTEROP_TESTS` CMake option, default `OFF`, separate `cppmqtt_mosquitto_interop_tests` binary): third-party verification using Mosquitto's own `mosquitto_pub`/`mosquitto_sub` CLI tools in both directions — cpp-MQTT publishes and `mosquitto_sub` independently verifies field-exact receipt; `mosquitto_pub` publishes and cpp-MQTT independently verifies field-exact receipt/decoding
  - `mqtt-interop` CI job (`.github/workflows/ci.yml`): a real `eclipse-mosquitto` broker as a GitHub Actions `services:` container, `mosquitto-clients` (apt) for the CLI tools, and a probe-then-skip-cleanly posture (`::notice::` + exit 0, not a hard failure) when the broker service is unreachable

### Fixed

- CI and release workflows now pin the `cpp-FuSa` checkout to `v0.15.0` instead of floating on the default branch

## [0.4.0] — 2026-07-27

### Fixed

- `relay-conform` CI job now actually gates the build: dropped the invalid `--protocol` flag, passes the built `./build/cpp-mqtt` binary, and no longer swallows a failing exit code with `|| true` (§20.1)
- `mock::Broker::close_with_drain()` now implements RELAY §9.2 drain semantics: blocks (bounded by `timeout`) until every live subscriber's delivery channel is drained, returns `ErrTimeout` (and counts remaining messages as dropped) if the deadline elapses first
- `relay::INode`/`relay::ICaller` now match the exact RELAY spec §18.2 C++ binding: `send()` takes a `relay::Context`, `close()` is `noexcept`, `subscribe()` takes a `relay::SubscriberOptions` struct; the local `Channel<T>` stand-in now lives in `namespace relay` (`mqtt::Chan<T>` is a source-compatible alias) per §13.7.3
- CLI JSON timestamp serialisation (`format_timestamp`/`parse_timestamp` in `src/cli/json_relay.hpp`) now preserves RFC 3339 **nanosecond** precision instead of truncating to whole seconds (§4.1)
- README's CMake `FetchContent` example now pins `v0.3.0` instead of the three-releases-stale `v0.1.0`

### Changed

- Free-function conversions renamed `to_relay_message`/`from_relay_message` → `to_message`/`from_message` per RELAY spec §18.2; the old names remain as deprecated aliases

## [0.3.0] — 2026-06-19

### Added

- `src/cli/` — `cpp-mqtt` RELAY-conformant CLI binary (spec §11), built via `-DCPPMQTT_BUILD_CLI=ON` (default on): `version`, `capabilities`, `status`, `connect`, `convert`, `send`, `subscribe` — all 7 commands
- `src/cli/json_relay.hpp` — JSON (de)serialisation for `relay::Message`/`mqtt::Message` (base64 payload, RFC 3339 timestamp)

## [0.2.0] — 2026-06-19

### Added

- Full FuSa/cyber safety pack: FMEA, safety case, TARA, HARA, DO-178C mapping, ISO 26262 / IEC 61508 gap reports, boundary diagrams — ASIL-B / SIL-2 / DAL-B qualification evidence generated by cpp-FuSa in CI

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
