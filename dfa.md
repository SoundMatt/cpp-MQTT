# Dependent Failure Analysis — cpp-MQTT

**Document:** DFA-MQTT-001  
**Version:** 0.1.0 | **Date:** 2026-06-19  
**Standard:** ISO 26262-9:2018 §7 (Dependent Failure Analysis)

---

## 1. Purpose

This Dependent Failure Analysis (DFA) identifies common-cause failures (CCF) and
cascading failures between components of cpp-MQTT that could defeat the independence
assumed in the safety architecture.

---

## 2. Identified Dependencies

### 2.1 Shared Memory (Common-Cause Failure)

| ID | Shared Resource | Dependent Components | CCF Scenario |
|:---|:----------------|:---------------------|:-------------|
| CCF-1 | `BrokerImpl::mu_` mutex | All subscribers + all publishers via `route()` | If `mu_` becomes corrupted (e.g., UB), all publish and subscribe calls fail simultaneously |
| CCF-2 | `BrokerImpl::subs_` map | All registered subscriptions | A dangling-pointer entry in subs_ affects all subsequent route() calls |
| CCF-3 | `Chan<T>::mu_` | Producer thread + consumer thread | Mutex corruption causes both threads to access queue without synchronisation |
| CCF-4 | `std::allocator` heap | Chan<T> queue, Message copy, retained_ map | Heap exhaustion from any component affects all others |

### 2.2 Shared Execution Context (Cascading Failures)

| ID | Trigger Component | Affected Components | Cascade Scenario |
|:---|:-----------------|:--------------------|:-----------------|
| CF-1 | v3 client `read_loop` thread crash | All active subscriptions | Thread crash closes socket; all subscribers receive no further messages |
| CF-2 | NodeAdapter detached thread | `mqtt::Chan<relay::Message>` and `mqtt::Chan<Message>` | If background thread panics, both channels left in unknown state |
| CF-3 | BrokerImpl destroyed before clients | All MockClients and MockSubscriptions | Raw pointer `BrokerImpl*` in MockClient/MockSubscription becomes dangling |
| CF-4 | Block back-pressure in publisher | All other publishers sharing broker | One publisher blocking `deliver()` under `send_mu_` does not block others (independent per-subscription mutex) — no cascade |

---

## 3. Independence Mechanisms

| Mechanism | Prevents | How |
|:----------|:---------|:----|
| Per-client mutex (`client_mu_`) | CCF between clients | Each `MockClient` has its own mutex; one client's close() does not block another's publish() |
| Per-subscription send_mu_ | CF between subscriptions | deliver() locks only the target subscription's mutex; one full/closed sub does not affect others |
| shared_ptr ownership of Chan<T> | Premature destruction | Channel outlives subscription and adapter via shared_ptr reference counting |
| Detached thread + shared_ptr | CF-2 | Background thread holds shared_ptr to both channels; channels alive until thread exits |
| Metrics atomics | Independent observability | Atomic counters never fail to record even under mutex contention |

---

## 4. Residual Dependent Failure Risks

| ID | Risk | Likelihood | Mitigation | Status |
|:---|:-----|:-----------|:-----------|:-------|
| DFR-1 | Heap exhaustion (CCF-4) cascades to all components | Low | Back-pressure limits queue growth; payload size guard rejects excessive payloads | Mitigated |
| DFR-2 | BrokerImpl destroyed before clients (CF-3) | Low | AoU-3: integrator must ensure BrokerImpl lifetime > all client lifetimes | Accepted with AoU |
| DFR-3 | read_loop crash silently drops all subscriptions (CF-1) | Low | v3 client sets `closed_=true` on any read error; further publish returns ErrClosed | Mitigated |
| DFR-4 | Corrupted BrokerImpl::mu_ affects all routes (CCF-1) | Very Low | Mutex corruption implies platform-level memory corruption beyond library scope; system watchdog required | Platform concern |

---

## 5. Architecture Independence Judgement

The cpp-MQTT library achieves independence between:
- **Publisher and subscriber** via separate client objects and per-client mutexes
- **Multiple subscriptions** via per-subscription `send_mu_` and `Chan<T>` instances
- **Mock broker and v3 client** via separate implementation paths with no shared state

The **broker singleton** (`BrokerImpl`) is a common-cause dependency for all mock
clients. This is acceptable for test-environment use. For production ASIL-B use, the
v3 client (which has no shared broker object) is the appropriate implementation.
