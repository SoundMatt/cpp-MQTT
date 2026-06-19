# Hazard Analysis and Risk Assessment — cpp-MQTT

**Document:** HARA-MQTT-001  
**Standard:** ISO 26262-3:2018  
**Version:** 0.1.0 | **Date:** 2026-06-19

---

## ASIL Determination Reference (ISO 26262-3 Table 4)

| | C1 | C2 | C3 |
|:--|:---|:---|:---|
| **S1 E1** | QM | QM | QM |
| **S1 E2** | QM | QM | QM |
| **S1 E3** | QM | QM | A |
| **S1 E4** | QM | A | B |
| **S2 E1** | QM | QM | A |
| **S2 E2** | QM | A | B |
| **S2 E3** | A | B | C |
| **S2 E4** | B | C | D |
| **S3 E1** | QM | A | B |
| **S3 E2** | A | B | C |
| **S3 E3** | B | C | D |
| **S3 E4** | C | D | D |

---

## Operational Situations

| ID | Description |
|:---|:------------|
| OS-1 | Highway driving (>100 km/h); safety-critical signals over MQTT |
| OS-2 | Urban stop-and-go; ADAS consuming MQTT telemetry |
| OS-3 | Stationary vehicle; diagnostic / configuration MQTT traffic |
| OS-4 | OTA software update; firmware chunks via MQTT payload |

---

## Hazards

| ID | Description | Affected Component |
|:---|:------------|:-------------------|
| H-1 | Loss of MQTT message delivery | publish / route / v3 transmit |
| H-2 | Corrupt message payload delivered to consumer | payload copy / v3 decode |
| H-3 | Deadlock in MQTT client — pipeline stall | mutex operations |
| H-4 | Unbounded memory growth from channel overflow | Chan<T> Block policy |
| H-5 | Oversized payload crashes or freezes client | publish() validation |
| H-6 | Topic injection via wildcard bypass | match_topic / publish validation |

---

## Hazardous Events and ASIL

| ID | Hazard | Situation | S | E | C | **ASIL** | Safety Goal |
|:---|:-------|:----------|:--|:--|:--|:---------|:------------|
| HE-1 | H-1: signal loss | OS-1: highway | S3 | E4 | C2 | **ASIL-B** | SG-1 |
| HE-2 | H-1: signal loss | OS-2: urban | S2 | E4 | C2 | **ASIL-A** | SG-1 |
| HE-3 | H-2: corrupt payload | OS-1: highway | S3 | E3 | C2 | **ASIL-B** | SG-2 |
| HE-4 | H-3: deadlock | OS-1: highway | S2 | E3 | C2 | **ASIL-A** | SG-3 |
| HE-5 | H-4: memory exhaustion | OS-1: highway | S2 | E2 | C2 | **QM** | SG-4 |
| HE-6 | H-5: oversized payload | OS-4: OTA | S1 | E1 | C2 | **QM** | SG-5 |
| HE-7 | H-6: topic injection | OS-2: urban | S2 | E1 | C1 | **QM** | SG-6 |

**System ASIL: ASIL-B** (worst-case across all hazardous events)

---

## Safety Goals

| ID | ASIL | Description | Safe State |
|:---|:-----|:------------|:-----------|
| SG-1 | ASIL-B | Never silently discard messages without recording in metrics.drop_count | Back-pressure activates; consumer monitors drop_count |
| SG-2 | ASIL-B | Payload delivered to subscribe() shall be byte-identical to payload passed to publish() | Consumer applies application-level integrity check |
| SG-3 | ASIL-A | No deadlock that prevents API calls from returning | Vehicle watchdog resets ECU on stall |
| SG-4 | QM | Channel memory bounded at construction | DropNewest/DropOldest prevents heap exhaustion |
| SG-5 | QM | Reject payloads > 268,435,455 bytes before allocation | ErrPayloadTooLarge returned immediately |
| SG-6 | QM | Wildcards shall not match $-prefixed topics at the first level | match_topic exclusion; exact filter required |

---

## Allocation of Safety Requirements

| Safety Goal | Requirements | Implementation |
|:------------|:-------------|:---------------|
| SG-1 | REQ-MQTT-042, 043, 044, 048 | back-pressure policies; drop_count metric |
| SG-2 | REQ-MQTT-045, REQ-MQTT-012 | no UB in payload copy; to_relay_message |
| SG-3 | REQ-MQTT-046, 052 | lock ordering; concurrent close safety |
| SG-4 | REQ-MQTT-047 | Chan<T> fixed capacity at construction |
| SG-5 | REQ-MQTT-056 | 268MB guard in publish() |
| SG-6 | REQ-MQTT-018, 054 | match_topic $-exclusion; wildcard-in-publish rejection |
