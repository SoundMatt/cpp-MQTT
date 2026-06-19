# Safety Plan — cpp-MQTT

**Document:** SP-MQTT-001  
**Version:** 0.1.0 | **Date:** 2026-06-19  
**ASIL:** B (ISO 26262-6) | **SIL:** 2 (IEC 61508-3) | **DAL:** B (DO-178C)

---

## 1. Scope

cpp-MQTT v0.1.0 provides a C++ MQTT publish/subscribe client library for use in
vehicle-signal transport pipelines within the SoundMatt RELAY ecosystem. It is a
communication adapter library, not a safety-critical actuator controller. As an
**SEooC** (Software Element out of Context, ISO 26262-8), this plan defines the
safety activities applied during development and the artifacts produced.

---

## 2. Safety Integrity Level

| Standard | Level | Rationale |
|:---------|:------|:----------|
| ISO 26262-6:2018 | ASIL-B | Derived from HARA: worst-case HE-1 (S3/E4/C2) |
| IEC 61508-3:2010 | SIL-2 | Equivalent integrity level |
| DO-178C | DAL-B | Avionics applicability; structural coverage DAL-B |
| ISO/SAE 21434 | CAL-3 | Cyber threat assessment; see TARA |

---

## 3. Safety Activities

### 3.1 Concept Phase (ISO 26262-3)

| Activity | Artifact | Status |
|:---------|:---------|:-------|
| HARA | `hara.json`, `hara.md` | Complete |
| Safety goals | SG-1..SG-6 in `hara.json` | Complete |
| Functional safety requirements | REQ-MQTT-045..052 in `requirements.json` | Complete |

### 3.2 System Design (ISO 26262-4)

| Activity | Artifact | Status |
|:---------|:---------|:-------|
| System boundary definition | `boundary.md` | Complete |
| Software architecture | `sw-architecture.md` | Complete |
| DFA (dependent failure analysis) | `dfa.md` | Complete |

### 3.3 Software Development (ISO 26262-6)

| Activity | Artifact | Status |
|:---------|:---------|:-------|
| Software requirements (60 items) | `requirements/requirements.json` | Complete |
| fusa:req traceability annotations | `src/**/*.cpp` | Complete |
| Low-level design in code | `include/mqtt/*.hpp`, `src/**/*.cpp` | Complete |
| Software unit testing (124 tests) | `tests/*.cpp`, CI | Complete |
| Statement coverage gate ≥ 85% | LCOV CI job | Enforced |
| Static analysis (clang-tidy) | CI clang-tidy job | Enforced |
| Dynamic analysis (ASan + UBSan) | CI sanitizers job | Enforced |

### 3.4 Cyber Security (ISO/SAE 21434)

| Activity | Artifact | Status |
|:---------|:---------|:-------|
| TARA | `tara.json` | Complete |
| Cyber requirements (REQ-MQTT-053..057) | `requirements/requirements.json` | Complete |
| Cyber tests | `tests/test_cyber.cpp` (17 tests) | Complete |
| Input validation implementation | `src/mock/broker.cpp` | Complete |

### 3.5 Safety Case and Documentation

| Activity | Artifact | Status |
|:---------|:---------|:-------|
| FMEA | `fmea.json` | Complete |
| Safety Case (GSN) | `safety-case.md`, `safety-case.json` | Complete |
| Safety Manual (ISO 26262-8 §6.4) | `SAFETY_MANUAL.md` | Complete |
| DO-178C mapping | `DO178C.md` | Complete |

### 3.6 Supporting Processes (ISO 26262-8)

| Activity | Artifact | Status |
|:---------|:---------|:-------|
| Configuration management (DCO) | `.github/workflows/dco.yml` | Enforced |
| Release management | `.github/workflows/release.yml`, git tags | Enforced |
| RELAY conformance | CI relay-conform job | Verified |
| cpp-FuSa ASIL-B lifecycle | CI x-fusa job | Verified |

---

## 4. Requirements Traceability

All requirements follow the convention:

- **Implementation:** `// fusa:req REQ-MQTT-NNN` in source files
- **Tests:** `// fusa:test REQ-MQTT-NNN` in test files
- **Machine-readable:** `requirements/requirements.json`
- **CI verification:** `cpfusa trace --dir .`

Coverage target: every REQ-MQTT-NNN has ≥1 implementation annotation and ≥1 test annotation.

---

## 5. Residual Risks and Open Issues

| Risk | Severity | Mitigation | Target Version |
|:-----|:---------|:-----------|:---------------|
| RR-1: QoS 2 not implemented | Medium | Use QoS 1 + app-level dedup | v0.2 |
| RR-2: No TLS in v3 client | High | Network-level TLS (VPN/proxy) | v0.3 |
| RR-3: Mock broker unauthenticated | High | Test environments only (AoU-5) | N/A |
| RR-4: Block mode may block indefinitely | Medium | Watchdog required; documented in SM §6.2 | v0.5 (timeout option) |
| RR-5: Sub raw pointer lifetime | Medium | AoU-4: close() before destroy | Future: weak_ptr registry |
| RR-6: No payload semantic validation | Medium | AoU-2: application validates | N/A |

---

## 6. Verification Independence

| Activity | Independent Party | Evidence |
|:---------|:------------------|:---------|
| Unit test execution | GitHub Actions runner (clean VM) | CI job logs |
| Static analysis | Separate clang-tidy CI job | CI job logs |
| Dynamic analysis | Separate sanitizers CI job | CI job logs |
| cpp-FuSa qualification | cpp-FuSa tooling (independent) | ASIL-B evidence artifacts |
