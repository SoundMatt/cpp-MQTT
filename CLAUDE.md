# cpp-MQTT — Claude session guide

Repo: `github.com/SoundMatt/cpp-MQTT`
Local path: `/Users/matt/Documents/Coding/SoundMatt/cpp-MQTT`

## Project overview

C++ MQTT client library, RELAY spec v1.10 conformant. Feature-equivalent to go-mqtt.

| Path | What it is |
|---|---|
| `include/mqtt/channel.hpp` | `mqtt::Chan<T>` — bounded thread-safe FIFO channel |
| `include/mqtt/relay.hpp` | RELAY types: Protocol, Message, Errc, INode, IHealthProvider, etc. |
| `include/mqtt/mqtt.hpp` | MQTT types: QoS, Message, IClient, ISubscription, span, match_topic, adapt |
| `src/relay.cpp` | relay error category + to_string + parse_protocol |
| `src/mqtt.cpp` | match_topic, to/from relay::Message, adapt() (NodeAdapter) |
| `src/mock/broker.hpp` | Broker abstract interface (IHealthProvider, IMetricsProvider, IDrainer) |
| `src/mock/broker.cpp` | BrokerImpl, MockClient, MockSubscription |
| `src/v3/packet.hpp/.cpp` | MQTT v3.1.1 packet encode/decode |
| `src/v3/client.hpp/.cpp` | V3Client TCP implementation |
| `tests/` | Catch2 tests — test_relay, test_mqtt, test_mock, test_fusa, test_v3 |
| `requirements/requirements.json` | Machine-readable requirements REQ-MQTT-001…044 |

## Per-PR checklist

1. `git checkout main && git pull origin main`
2. `git checkout -b feat/<scope>-<short>` or `fix/<scope>-<short>`
3. Implement + add/update tests.
4. `cmake -B build -DCMAKE_CXX_STANDARD=17 -G "Unix Makefiles" && cmake --build build --parallel`
5. `ctest --test-dir build --output-on-failure`
6. Commit with DCO sign-off (see style below).
7. `git push origin <branch>`, open PR targeting `main`.
8. Wait for all CI checks green, then squash merge.
9. Tag patch/minor releases after merge.

## Commit message style

```
type(scope): short summary

Body explaining *why*, not what. Reference relevant ROADMAP.md items
and requirement IDs (REQ-MQTT-NNN) where applicable.

Signed-off-by: Matt Jones <matt@jellybaby.com>
```

Use heredoc form for messages containing shell-special characters:
```
git commit -m "$(cat <<'COMMIT'
feat(mock): add retained message fan-out

...body...

Signed-off-by: Matt Jones <matt@jellybaby.com>
COMMIT
)"
```

## C++ conventions

- C++17 minimum; `#if __cpp_lib_span` guards for C++20 span
- Annotations: `// fusa:req REQ-MQTT-NNN` on implementation, `// fusa:test REQ-MQTT-NNN` on tests
- Errors: return `std::error_code`, never throw (except relay::parse_protocol for invalid input)
- `mqtt::span<const uint8_t>` is the lightweight non-owning view used for publish payloads
- `mqtt::Chan<T>` is non-copyable and non-movable; always use `std::shared_ptr<Chan<T>>`
- All public types and functions are in `namespace mqtt`; v3 specifics in `namespace mqtt::v3`
- Mock broker lives in `namespace mqtt::mock`; include via `<mock/broker.hpp>`
- Tests include `<mqtt/mqtt.hpp>` (angle bracket form) — include dirs set in CMake

## Key RELAY spec references

- §5 — error sentinel mapping (ErrClosed → relay::Errc::closed etc.)
- §6 — lifecycle requirements (idempotent close, send-after-close, concurrent safety)
- §8.4 — MQTT interface contract (IClient, ISubscription, match_topic)
- §9 — optional interfaces (IHealthProvider, IMetricsProvider, IDrainer)
- §18.2 — C++ binding specification

## Version history

| Tag | Highlights |
|---|---|
| v0.1.0 | Foundation: interfaces, mock broker, v3.1.1 client, CI, requirements REQ-MQTT-001…044 |
