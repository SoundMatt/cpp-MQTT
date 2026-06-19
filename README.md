# cpp-MQTT

[![CI](https://github.com/SoundMatt/cpp-MQTT/actions/workflows/ci.yml/badge.svg)](https://github.com/SoundMatt/cpp-MQTT/actions/workflows/ci.yml)

A C++ MQTT client library — [RELAY](https://github.com/SoundMatt/RELAY) spec v1.10 conformant.

Implements the MQTT interface contract defined in RELAY §8.4. Feature-equivalent to [go-mqtt](https://github.com/SoundMatt/go-mqtt) and [rust-MQTT](https://github.com/SoundMatt/rust-MQTT).

## Packages

| Directory | What it is |
|---|---|
| `include/mqtt/mqtt.hpp` | `IClient`, `ISubscription`, `Message`, `QoS`, `match_topic`, errors, RELAY adapter |
| `src/mock/` | In-process broker for zero-dependency testing |
| `src/v3/` | MQTT v3.1.1 TCP client |

## Quick start

```cpp
#include <mqtt/mqtt.hpp>
#include <mock/broker.hpp>

auto broker = mqtt::mock::new_broker();
auto client = broker->dial();

// Subscribe
auto [sub, err] = client->subscribe("sensors/#", mqtt::QoS::AtMostOnce);

// Publish
std::vector<uint8_t> payload = {'h','i'};
client->publish("sensors/temperature", mqtt::QoS::AtMostOnce,
                mqtt::span<const uint8_t>(payload));

// Receive
auto msg = sub->channel()->recv();
// msg->topic == "sensors/temperature"
// msg->payload == {'h','i'}

client->close();
```

## Connect to a real MQTT broker (v3.1.1)

```cpp
#include <v3/client.hpp>

auto client = mqtt::v3::dial("localhost:1883", "my-client");
if (!client) { /* connection failed */ }
// use client same as mock client
```

## CMake integration

```cmake
include(FetchContent)
FetchContent_Declare(
    cppmqtt
    GIT_REPOSITORY https://github.com/SoundMatt/cpp-MQTT.git
    GIT_TAG        v0.1.0
)
FetchContent_MakeAvailable(cppmqtt)
target_link_libraries(my_target PRIVATE cppmqtt_lib)
```

## Build from source

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Requires C++17. Tested with GCC 12, Clang 14, AppleClang, and MSVC (VS 2022).

## RELAY conformance

cpp-MQTT implements the RELAY spec v1.10 MQTT interface contract (§8.4):

- `IClient` — `publish()`, `subscribe()`, `close()`
- `ISubscription` — `channel()`, `unsubscribe()`, `close()`
- `match_topic()` — MQTT §4.7 wildcard semantics
- `adapt()` — wraps `IClient` as `relay::INode`
- Sentinel errors mapping to `relay::Errc` via `std::error_condition`
- `IHealthProvider`, `IMetricsProvider`, `IDrainer` (mock broker)

## Requirements traceability

All functional requirements are in [`requirements/requirements.json`](requirements/requirements.json).
Every implementation file carries `// fusa:req REQ-MQTT-NNN` annotations.
Every test carries `// fusa:test REQ-MQTT-NNN` annotations.

## Safety

Safety plan, FMEA, safety case, and TARA stubs are in the repo root.
Full ASIL-B qualification is run via the cpp-FuSa CI job on every push.

## License

Mozilla Public License 2.0 — see [LICENSE](LICENSE).
