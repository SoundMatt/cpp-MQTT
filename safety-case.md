# Safety Case — cpp-MQTT v0.1.0

**Document:** SC-MQTT-001  
**Standard:** ISO 26262-2:2018 §6 | IEC 61508-1:2010 §8 | GSN (Goal Structuring Notation)  
**Version:** 0.1.0 | **Date:** 2026-06-19

---

## Top-Level Claim

> **G-1:** cpp-MQTT v0.1.0 is acceptably safe for use as an ASIL-B / SIL-2 MQTT
> communication adapter in vehicle-signal transport pipelines, subject to the
> Assumptions of Use defined in SAFETY_MANUAL §4.

---

## Argument Structure (GSN)

```
G-1: cpp-MQTT is acceptably safe (ASIL-B / SIL-2)
│
├── C-1: Context: used as SEooC per ISO 26262-8, integrated per SAFETY_MANUAL
│
├── G-1.1: Requirements are complete and correct
│   ├── Sn-1.1: 60 requirements (REQ-MQTT-001..060) in requirements.json
│   ├── Sn-1.2: Requirements cover functional, lifecycle, concurrency, safety, cyber, process
│   └── Sn-1.3: Every requirement traceable to ≥1 test (REQ-MQTT-058)
│
├── G-1.2: Design is correct and free from known defects
│   ├── Sn-2.1: Architecture documented in sw-architecture.md
│   ├── Sn-2.2: System boundary defined in boundary.md
│   ├── Sn-2.3: Mutex ordering prevents deadlock (lock order: client→broker→sub→chan)
│   └── Sn-2.4: All public APIs validated for invalid inputs (empty/long/wildcard/null topics, oversized payloads)
│
├── G-1.3: Implementation is verified by testing
│   ├── Sn-3.1: 124 tests, 100% pass (Catch2, multi-platform CI)
│   ├── Sn-3.2: Statement coverage ≥ 85% on testable modules (LCOV, CI gate)
│   ├── Sn-3.3: Decision coverage data available from LCOV branch report
│   └── Sn-3.4: Tests cover all 60 requirements (fusa:test annotations)
│
├── G-1.4: Dynamic analysis finds no errors
│   ├── Sn-4.1: AddressSanitizer: no memory errors (CI sanitizers job)
│   └── Sn-4.2: UndefinedBehaviorSanitizer: no UB detected (CI sanitizers job)
│
├── G-1.5: Static analysis finds no errors
│   └── Sn-5.1: clang-tidy (bugprone-*, clang-analyzer-*, modernize-*): 0 errors (CI)
│
├── G-1.6: Safety analyses are complete
│   ├── Sn-6.1: HARA complete — system ASIL-B confirmed (hara.json, hara.md)
│   ├── Sn-6.2: FMEA complete — 15 failure modes, all mitigated or accepted (fmea.json)
│   ├── Sn-6.3: TARA complete — 10 threats, all mitigated or accepted (tara.json)
│   ├── Sn-6.4: DFA complete — dependent failures identified and bounded (dfa.md)
│   └── Sn-6.5: Safety Manual published — AoU-1..8 defined (SAFETY_MANUAL.md)
│
├── G-1.7: Hazards are adequately controlled
│   ├── G-1.7.1: SG-1 (signal loss) — back-pressure + metrics.drop_count (REQ-MQTT-042..044, 048)
│   ├── G-1.7.2: SG-2 (payload integrity) — no UB in payload copy path (REQ-MQTT-045)
│   ├── G-1.7.3: SG-3 (deadlock) — lock ordering + concurrent tests (REQ-MQTT-046, 052)
│   ├── G-1.7.4: SG-4 (memory bounds) — fixed channel capacity (REQ-MQTT-047)
│   ├── G-1.7.5: SG-5 (oversized payload) — 268MB guard (REQ-MQTT-056)
│   └── G-1.7.6: SG-6 ($SYS isolation) — match_topic exclusion + wildcard-in-publish rejection (REQ-MQTT-018, 054)
│
├── G-1.8: Configuration management ensures integrity
│   ├── Sn-8.1: DCO sign-off on every commit (dco.yml CI job)
│   ├── Sn-8.2: Immutable release tag v0.1.0 on main branch
│   └── Sn-8.3: CI enforced on all PRs; squash merge only
│
└── G-1.9: Residual risks are acceptable
    ├── Sn-9.1: RR-1 (no QoS 2): documented in SAFETY_MANUAL §7; planned for v0.2
    ├── Sn-9.2: RR-2 (no TLS): documented in SAFETY_MANUAL §7; planned for v0.3
    ├── Sn-9.3: RR-3 (mock in test only): documented in SAFETY_MANUAL §4.3 + AoU-5
    └── Sn-9.4: RR-5 (sub lifetime): AoU-4 documented; mitigated by close() protocol
```

---

## Evidence Summary

| Evidence Item | Artifact | Status |
|:--------------|:---------|:-------|
| Requirements (60 items REQ-MQTT-001..060) | `requirements/requirements.json` | Complete |
| HARA (ISO 26262-3) | `hara.json`, `hara.md` | Complete |
| FMEA (15 items) | `fmea.json` | Complete |
| TARA (10 threats, 10 mitigations) | `tara.json` | Complete |
| DFA | `dfa.md` | Complete |
| Safety Manual | `SAFETY_MANUAL.md` | Complete |
| Software Architecture | `sw-architecture.md` | Complete |
| Boundary Diagram | `boundary.md` | Complete |
| DO-178C Mapping | `DO178C.md` | Complete |
| 124 tests, 100% pass | `tests/`, CI `build-and-test` | Verified |
| Coverage ≥ 85% | LCOV, CI `coverage` job | Verified |
| clang-tidy 0 errors | CI `clang-tidy` job | Verified |
| ASan + UBSan clean | CI `sanitizers` job | Verified |
| cpp-FuSa ASIL-B qualify | CI `x-fusa` job | Verified |
| RELAY conformance | CI `relay-conform` job | Verified |
| DCO sign-off | CI `dco` job | Enforced |
| Release tag v0.1.0 | git tag | Complete |

---

## Normative References

| Standard | Section | Use in this Safety Case |
|:---------|:--------|:------------------------|
| ISO 26262-2:2018 | §6 | Safety case structure and argument |
| ISO 26262-3:2018 | §5 | HARA method and ASIL determination |
| ISO 26262-6:2018 | §6–§9 | Software unit verification objectives |
| ISO 26262-8:2018 | §5–§6 | SEooC and configuration management |
| ISO 26262-9:2018 | §7 | Dependent failure analysis |
| IEC 61508-3:2010 | §7 | SIL-2 software requirements |
| DO-178C | §6 | DAL-B verification objectives |
| ISO/SAE 21434:2021 | §15 | TARA method |
