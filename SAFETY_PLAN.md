# Safety Plan — cpp-MQTT

## Intended Safety Integrity Level

- **ISO 26262**: ASIL-B (automotive)
- **IEC 61508**: SIL-2 (general functional safety)

## Scope

cpp-MQTT provides a C++ implementation of the MQTT publish/subscribe protocol
for use in vehicle-signal transport pipelines within the SoundMatt RELAY
ecosystem. It is a protocol adapter library, not a safety-critical actuator
controller. The library must not introduce data corruption, deadlocks, or
resource leaks that could compromise higher-level ASIL-D/SIL-3 components
that consume MQTT data.

## Safety Activities

| Activity | Tool/Method | Status |
|---|---|---|
| Requirements traceability | `fusa:req` / `fusa:test` annotations + cpfusa trace | Implemented |
| FMEA | fmea.json (stub; cpfusa fmea populates) | Stub |
| TARA | tara.json (stub; cpfusa tara populates) | Stub |
| Unit test coverage ≥ 70% | LCOV in CI | Enforced |
| Static analysis | clang-tidy (CI) | Enforced |
| Dynamic analysis | ASan + UBSan (CI) | Enforced |
| DCO sign-off | dco.yml (CI) | Enforced |
| Dependency vetting | FetchContent pinned to Catch2 v3.6.0 | Implemented |

## Residual Risks

- QoS 2 (ExactlyOnce) is not implemented in v0.1. Applications requiring
  exactly-once semantics must use an alternative transport.
- TLS/mTLS is not implemented in v0.1. Deployments requiring encrypted
  transport must be gated on v0.3+.
- The mock broker is intended for testing only and must not be deployed in
  production safety systems.
