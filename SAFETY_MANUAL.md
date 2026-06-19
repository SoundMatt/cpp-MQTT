# cpp-MQTT Safety Manual

**Document:** SM-MQTT-001  
**Version:** 0.1.0  
**Date:** 2026-06-19  
**Classification:** ASIL-B (ISO 26262-6) | SIL-2 (IEC 61508-3) | DAL-B (DO-178C)  
**Status:** Released

---

## 1. Introduction

This Safety Manual describes the safe integration and use of the **cpp-MQTT** library
(version 0.1.0) in safety-relevant systems. It is intended for integrators who embed
this library into higher-integrity systems and must understand its safety properties,
constraints, and residual risks.

This document is normatively required by:

- ISO 26262-8:2018 §6.4 (SEooC — Software Element out of Context)
- IEC 61508-7:2010 §D.3 (pre-developed software)
- DO-178C §11.15 (software library)

---

## 2. Scope and Intended Use

### 2.1 Functional Description

cpp-MQTT is a C++17 MQTT publish/subscribe client library that:

1. Implements the **RELAY spec v1.10 §8.4** MQTT interface contract
   (`IClient`, `ISubscription`, `match_topic`, `adapt()`)
2. Provides an **in-process mock broker** (`mqtt::mock`) for unit testing
3. Implements an **MQTT v3.1.1 TCP client** (`mqtt::v3::V3Client`)
4. Bridges MQTT messages to the protocol-agnostic **relay::INode** interface

### 2.2 Intended Use

cpp-MQTT is intended for use as a **communication adapter** in vehicle-signal
transport pipelines, IoT data planes, and safety-related embedded software where:

- Message loss is tolerable and handled at the application level
- Data integrity is validated by the receiving application
- The library operates as **ASIL-B / SIL-2** software

### 2.3 Prohibited Uses

The library **shall not** be used:

- As a primary safety mechanism for control of safety-critical actuators without
  an independent safety monitor
- In systems requiring **ASIL-C or ASIL-D** without additional architectural
  independence measures
- With the mock broker (`mqtt::mock`) in production environments
- For QoS 2 (ExactlyOnce) delivery guarantees without v5 client support (v0.2+)
- For encrypted transport without TLS support (v0.3+)

---

## 3. Safety Classification

| Standard     | Level  | Rationale                                               |
|:-------------|:-------|:--------------------------------------------------------|
| ISO 26262-6  | ASIL-B | Vehicle signal transport; S2, E4, C2 per HARA           |
| IEC 61508-3  | SIL-2  | General functional safety; equivalent integrity level   |
| DO-178C      | DAL-B  | Avionics applicability; structural coverage required    |
| ISO/SAE 21434 | CAL-3 | Cyber threat assessment per TARA                        |

---

## 4. Assumptions of Use (AoU)

The following assumptions must be satisfied by the integrating system. Failure to
satisfy any AoU voids the ASIL-B integrity claim.

| ID    | Assumption                                                                              | Rationale                                              |
|:------|:----------------------------------------------------------------------------------------|:-------------------------------------------------------|
| AoU-1 | The integrating system shall validate all MQTT topic strings before passing to publish() | Library rejects empty/oversized/wildcard/null topics; business-logic validation is caller's responsibility |
| AoU-2 | Payload data shall be validated for semantic integrity by the receiving application      | cpp-MQTT does not interpret payload bytes               |
| AoU-3 | The IClient and Broker lifetime shall encompass all ISubscription lifetimes              | Subscription raw pointer references broker internals    |
| AoU-4 | The IClient::close() shall be called before the IClient object is destroyed              | Prevents dangling subscriptions in broker registry      |
| AoU-5 | The mock broker (mqtt::mock) shall only be used in test environments                    | Mock broker has no persistence, TLS, or authentication  |
| AoU-6 | v3 TCP client connections shall be protected by network-layer security at ASIL-B level   | v3 client does not implement TLS (planned for v0.3)    |
| AoU-7 | The calling application shall monitor metrics.drop_count and alert on sustained drops    | Message drops are normal under back-pressure but excessive drops indicate capacity problems |
| AoU-8 | Only one thread shall call chan->recv() on a given Chan<T> at a time                    | Multiple consumers are not supported                    |

---

## 5. Safety Mechanisms

The following safety mechanisms are implemented within cpp-MQTT:

### 5.1 Input Validation (REQ-MQTT-031, 053–056)

| Mechanism | Condition Detected | Error Returned |
|:----------|:-------------------|:---------------|
| Empty topic check | `topic.empty()` | `ErrTopicEmpty()` |
| Topic length check | `topic.size() > 65535` (MQTT §4.7.3) | `ErrTopicEmpty()` |
| Wildcard-in-publish check | `topic` contains `+` or `#` | `ErrTopicEmpty()` |
| Null-byte check | `topic` contains `\0` (MQTT §1.5.3) | `ErrTopicEmpty()` |
| Payload size check | `payload.size() > 268,435,455` (MQTT §2.2.3) | `ErrPayloadTooLarge()` |

### 5.2 Lifecycle Guards (REQ-MQTT-025–028)

| Mechanism | Condition Detected | Behavior |
|:----------|:-------------------|:---------|
| Publish-after-close guard | `closed_ == true` in publish() | Returns `ErrClosed()` immediately |
| Subscribe-after-close guard | `closed_ == true` in subscribe() | Returns `ErrClosed()`, null subscription |
| Idempotent close | Multiple close() calls | All return `{}` (no error, no crash) |
| Channel close-on-sub-close | ISubscription::close() | Channel marked closed; recv() returns nullopt |

### 5.3 Back-Pressure (REQ-MQTT-042–044)

Three policies prevent unbounded memory growth when consumers are slow:

| Policy | Behaviour When Channel Full |
|:-------|:----------------------------|
| `DropNewest` (default) | Incoming message is discarded; `drop_count` incremented |
| `DropOldest` | Oldest buffered message evicted; `drop_count` incremented |
| `Block` | Publisher thread blocks until space is available |

Applications **must not** use `Block` in safety-time-critical paths without a
watchdog or timeout wrapper.

### 5.4 Thread Safety (REQ-MQTT-029, 030, 050, 052)

All public API calls are protected by internal mutexes. Lock ordering is:

```
client_mu_ → broker_mu_ → subscription_send_mu_
```

This total order prevents deadlock (verified by concurrent stress tests).

### 5.5 Metrics and Observability (REQ-MQTT-023)

`IMetricsProvider::metrics()` exposes:

| Counter | Safety Use |
|:--------|:-----------|
| `write_count` | Verify publisher throughput |
| `deliver_count` | Verify subscriber delivery rate |
| `drop_count` | Detect back-pressure saturation |
| `bytes_written` | Monitor bandwidth |
| `error_count` | Detect internal errors |

The integrating system **should** monitor `drop_count` in safety-critical pipelines.

### 5.6 Meta Key Injection Prevention (REQ-MQTT-057)

`to_relay_message()` always overwrites the `mqtt.qos` and `mqtt.retained` meta keys
regardless of any prior values, preventing callers from injecting false protocol
metadata into the relay::Message.

---

## 6. Safety Constraints

### 6.1 Resource Constraints

| Resource | Limit | Notes |
|:---------|:------|:------|
| Channel capacity | Set at construction; fixed | No dynamic growth after construction |
| Topic string length | ≤ 65,535 bytes | Enforced by library |
| Payload size | ≤ 268,435,455 bytes | Enforced by library |
| Thread count | No limit imposed | Integrator responsible for thread budget |

### 6.2 Timing Constraints

- `try_send()` and `try_recv()` are non-blocking (O(1))
- `send()` with `Block` policy may block indefinitely (see §5.3)
- `close()` is non-blocking and returns immediately
- Background threads in v3 client terminate on connection close (may take up to one keepalive interval)

### 6.3 Determinism

cpp-MQTT uses `std::mutex` which is non-deterministic under contention. For ASIL-D
or hard-real-time applications, a deterministic locking primitive (e.g., POSIX
`pthread_mutex` with `SCHED_FIFO`) is required at the platform level.

---

## 7. Residual Risks

| Risk ID | Description | Severity | Mitigation |
|:--------|:------------|:---------|:-----------|
| RR-1 | QoS 2 not implemented; at-most-once or at-least-once delivery only | Medium | Use QoS 1 with application-level deduplication; upgrade to v0.2+ for QoS 2 |
| RR-2 | v3 TCP transport has no TLS; data in transit is plaintext | High | Use network-level TLS (VPN, TLS proxy) until v0.3+ |
| RR-3 | Mock broker has no authentication; any caller can publish | High | Use mock broker in test environments only (AoU-5) |
| RR-4 | `Block` back-pressure may block publisher thread indefinitely | Medium | Apply watchdog or timeout wrapper on publish() in time-critical code |
| RR-5 | Subscription raw pointer held by broker after subscription object destruction | Medium | Always call ISubscription::close() before destroying (AoU-4) |
| RR-6 | Payload semantic integrity not validated | Medium | Receiving application must validate payload format and range (AoU-2) |
| RR-7 | No rate limiting on incoming publish() calls | Low | Integrating system should implement application-level rate limiting |

---

## 8. Development Process Summary

| Activity | Method | Standard Reference | Status |
|:---------|:-------|:-------------------|:-------|
| Requirements specification | requirements.json (REQ-MQTT-001..060) | ISO 26262-6 §6, IEC 61508-3 §7.2 | Complete |
| Architecture design | sw-architecture.md, boundary.md | ISO 26262-6 §7, DO-178C §11.9 | Complete |
| Detailed design | Source code with `fusa:req` annotations | ISO 26262-6 §8 | Complete |
| Unit testing (102 tests) | Catch2, ctest | ISO 26262-6 §9, DO-178C §6 | Complete |
| Coverage gate ≥ 85% stmt | LCOV in CI | ISO 26262-6 Table 9, DO-178C §6.4 | Enforced |
| Static analysis | clang-tidy | ISO 26262-6 §8.4.4 | Enforced |
| Dynamic analysis | ASan + UBSan | IEC 61508-3 §7.9.6 | Enforced |
| FMEA | fmea.json | ISO 26262-8 §7, IEC 61508-3 §7.8 | Complete |
| HARA | hara.json, hara.md | ISO 26262-3 §5 | Complete |
| TARA | tara.json | ISO/SAE 21434 §15 | Complete |
| Dependent failure analysis | dfa.md | ISO 26262-9 §7 | Complete |
| Safety case | safety-case.md, safety-case.json | ISO 26262-2 §6 | Complete |
| Configuration management | DCO-signed git; dco.yml CI | DO-178C §7, ISO 26262-8 §6 | Enforced |

---

## 9. Normative References

| Standard | Title |
|:---------|:------|
| ISO 26262-3:2018 | Road vehicles — Functional safety — Part 3: Concept phase |
| ISO 26262-6:2018 | Road vehicles — Functional safety — Part 6: Product development at the software level |
| ISO 26262-8:2018 | Road vehicles — Functional safety — Part 8: Supporting processes |
| ISO 26262-9:2018 | Road vehicles — Functional safety — Part 9: ASIL-oriented and safety-oriented analyses |
| IEC 61508-3:2010 | Functional safety of E/E/PE safety-related systems — Part 3: Software requirements |
| IEC 62443-4-1:2018 | Security for industrial automation — Secure product development lifecycle |
| DO-178C | Software Considerations in Airborne Systems and Equipment Certification |
| MQTT v3.1.1 | OASIS MQTT Version 3.1.1 (OASIS Standard, October 2014) |
| ISO/SAE 21434:2021 | Road vehicles — Cybersecurity engineering |
| RELAY spec v1.10 | SoundMatt RELAY inter-protocol message specification |

---

## 10. Document Control

| Version | Date | Author | Summary |
|:--------|:-----|:-------|:--------|
| 0.1.0 | 2026-06-19 | Matt Jones | Initial release — ASIL-B / SIL-2 / DAL-B |
