---
layout: post
title: AUTOSAR CanTSyn - Time Synchronization over CAN
category: AUTOSAR
comments: true
---

# CanTSyn - CAN Time Synchronization (AUTOSAR CP R23-11)

> **In one sentence:** a CanTSyn Time Master publishes a two-frame SYNC/FUP time
> tuple on CAN, and a Time Slave uses the local reception/confirmation timestamps
> to set its StbM global time.

| Item | Value |
| --- | --- |
| Module | `infras/communication/CanTSyn` (API: `infras/include/CanTSyn.h`) |
| Layer | Above CanIf, between CanIf and StbM |
| Configuration | `app/app/config/CanTSyn/{master,slave}/CanTSyn.json` |
| Generator | `tools/generator/CanTSync.py` -> `GEN/CanTSyn_Cfg.c` / `GEN/CanTSyn_Cfg.h` |
| Class in JSON | `CanTSyn` (the module spelling; the generator file keeps the historical `CanTSync.py` name) |
| Standard | AUTOSAR CP R23-11 [SWS_TimeSyncOverCAN](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TimeSyncOverCAN.pdf) |
| Unit test | `test/unit_test/communication/CanTSyn/gtest_CanTSyn.cpp`, target `gtest_CanTSyn` |
| Demo | `CanApp` uses the **slave** JSON by default on the virtual CAN bus |

**Contents**

1. [What the module is for](#1-what-the-module-is-for)
2. [Where it sits in the stack](#2-where-it-sits-in-the-stack)
3. [Configuration](#3-configuration)
4. [How it works at runtime](#4-how-it-works-at-runtime)
5. [Public API](#5-public-api)
6. [Generate, build and test](#6-generate-build-and-test)
7. [Key notes and gotchas](#7-key-notes-and-gotchas)
8. [Troubleshooting](#8-troubleshooting)
9. [Known limitations](#9-known-limitations)

---

## 1. What the module is for

CanTSyn distributes a global time base over CAN. The master does not send a
single "current time" value; it sends a pair of frames so the slave can correct
for the time between the master's timestamp and the actual bus activity:

* **SYNC** carries `t0r`: the synchronized time and virtual local time sampled
  from StbM when the frame is requested (`StbM_GetCurrentTime()`).
* **FUP** (Follow-Up) carries `t4r`: the nanosecond offset between `t0r` and the
  actual transmission time `t1r`, which the master samples in
  `CanTSyn_TxConfirmation()`.
* The slave samples `t2r` in `CanTSyn_RxIndication()` when SYNC arrives and `t3r`
  in the FUP path. It computes the global time as
  `t0r + (t3r - t2r) + t4r` and calls `StbM_BusSetGlobalTime()`.

The implementation follows the R23-11 requirements for frame layout, CRC8-H2F,
sequence-counter validation, debounce, immediate synchronization and TX
confirmation supervision. Requirements are annotated inline as
`/* @SWS_CanTSyn_xxxxx */`.

What it does **not** do:

* It does not implement a time base itself - StbM owns that.
* It does not route PDUs - CanIf owns CAN PDU routing.
* It does not implement Csm/TMAC freshness protection; the TMAC configuration
  fields are accepted but not consumed yet.

## 2. Where it sits in the stack

```mermaid
flowchart LR
    subgraph TM["Time Master ECU"]
        STBM1[StbM time base] --> CTM[CanTSyn master]
        CTM --> CANIF1[CanIf]
    end

    CANIF1 --> BUS[CAN bus: SYNC then FUP]
    BUS --> CANIF2[CanIf]

    subgraph TS["Time Slave ECU"]
        CANIF2 --> CTS[CanTSyn slave]
        CTS --> STBM2[StbM time base]
    end
```

Each global time domain is one role (master or slave) with its own context.
`CanIf` passes its network id as the `rxPduId` / `txPduId` argument of the
CanTSyn callbacks, so **the domain order in `Domains[]` must match the CanIf
network order**. The reference application has one network and one slave domain,
therefore both ids are `0`.

The master PDU id used in `CanIf_Transmit()` is configurable per domain:

* `"TxPdu": "CANTSYN_TX"` generates `CANIF_CANTSYN_TX`.
* `"TxPduId": "MY_SYMBOL"` emits `MY_SYMBOL` verbatim.

The generated C file includes `CanIf_Cfg.h` under `USE_CANIF`, which the build
defines automatically because `CanIf` is registered as a library.

## 3. Configuration

### 3.1 Minimal examples

Time master (`app/app/config/CanTSyn/master/CanTSyn.json`):

```json
{
  "Class": "CanTSyn",
  "MainFunctionPeriod": 10,
  "NumOfControllerIds": 1,
  "Domains": [
    {
      "Name": "GlobalTimeMaster0",
      "Role": "Master",
      "ControllerId": 0,
      "GlobalTimeDomainId": 0,
      "SynchronizedTimeBaseRef": 0,
      "GlobalTimeTxPeriod": 5000,
      "TxPdu": "CANTSYN_TX",
      "GlobalTimeTxCrcSecured": true,
      "ImmediateTimeSync": true
    }
  ]
}
```

Time slave (`app/app/config/CanTSyn/slave/CanTSyn.json`):

```json
{
  "Class": "CanTSyn",
  "Domains": [
    {
      "Name": "GlobalTimeSlave0",
      "Role": "Slave",
      "GlobalTimeDomainId": 0,
      "SynchronizedTimeBaseRef": 0,
      "RxCrcValidated": "Ignored"
    }
  ]
}
```

Every domain needs a `Role` (`Master` / `Slave`) and should have a unique `Name`.
If `Name` is omitted the generator uses `Master0`, `Slave1`, ... based on the
array index. `Class` must be `CanTSyn`; that is the key used by the build system
to attach the generated source to the `CanTSyn` library.

### 3.2 Top-level fields

| Field | Default | Description |
| --- | --- | --- |
| `Class` | (required) | Must be `CanTSyn` |
| `Domains` / `GlobalTimeDomains` | (required) | Non-empty array of global time domains |
| `MainFunctionPeriod` | `10` | Period of `CanTSyn_MainFunction()` in ms. All time values in JSON are ms and are converted to main cycles by `CANTSYN_CONVERT_MS_TO_MAIN_CYCLES()` |
| `NumOfControllerIds` | max master `ControllerId` + 1 | Size of the generated controller→domain map; range checked by `CanTSyn_SetTransmissionMode()` |

### 3.3 Common domain fields

| Field | Default | Description |
| --- | --- | --- |
| `Name` | `Master<index>` / `Slave<index>` | C identifier stem for context/config/data-id symbols; must be unique |
| `Role` | (required) | `Master` or `Slave` (aliases `CANTSYN_MASTER` / `CANTSYN_SLAVE` are accepted) |
| `EnableTimeValidation` | `false` | Config field for time validation (currently not consumed) |
| `GlobalTimeDomainId` | `0` | Domain id carried in bits 7..4 of byte 2; range 0..31; must match between master and slave |
| `GlobalTimeNetworkSegmentId` | `0` | Network segment id in the domain structure |
| `ControllerId` | domain array index | Optional CanIf controller index. Only master domains are entered into the generated `CanTSyn_ControllerIdToDomainIdMap`; slave values are ignored and duplicate master ids are a generator error |
| `GlobalTimeSecureTmacLength` | `0` | TMAC length config field (currently not consumed) |
| `UseExtendedMsgFormat` | `false` | `false`: 8-byte SYNC/FUP; `true`: 16-byte extended format |
| `SynchronizedTimeBaseRef` | `0` | StbM time base index passed to all StbM APIs |

### 3.4 Master fields

| Field | Default | Unit | Description |
| --- | --- | --- | --- |
| `CyclicMsgResumeTime` | `2000` | ms | Pause cyclic SYNC after an immediate SYNC confirmation; `0` disables the pause |
| `GlobalTimeDebounceTime` | `100` | ms | Debounce after each successful confirmation; delays the next SYNC/FUP |
| `GlobalTimeTxPeriod` | `5000` | ms | Cyclic SYNC period; `0` disables cyclic transmission |
| `TxPdu` | `CANTSYN_TX` | - | CanIf Tx PDU name; generates `CANIF_<UPPERCASE_NAME>` |
| `TxPduId` | derived from `TxPdu` | - | Override the emitted Tx PDU expression verbatim |
| `TxConfirmationTimeout` | `2000` | ms | SYNC/FUP confirmation timeout; a late confirmation cannot start a FUP |
| `SyncTransmissionsPerCycle` | `0` | frames | `0` = unlimited; otherwise the maximum SYNC transmissions in one main function |
| `GlobalTimeTxCrcSecured` | `true` | - | Emit SYNC/FUP with CRC and use Data ID lists |
| `ImmediateTimeSync` | `true` | - | Trigger a SYNC when `StbM_GetTimeBaseUpdateCounter()` changes |
| `TxTmacCalculated` | `true` | - | Config field (currently not consumed) |
| `SyncDataIdList` | `0..15` | 16 bytes | Data IDs indexed by sequence counter for SYNC CRC |
| `FupDataIdList` | `16..31` | 16 bytes | Data IDs indexed by sequence counter for FUP CRC |

### 3.5 Slave fields

| Field | Default | Unit | Description |
| --- | --- | --- | --- |
| `GlobalTimeFollowUpTimeout` | `100` | ms | Maximum time between an accepted SYNC and its FUP |
| `GlobalTimeMinMsgGap` | `10` | ms | Config field for the minimum gap between SYNC messages (currently not consumed) |
| `GlobalTimeSequenceCounterJumpWidth` | `3` | counts | Allowed SC jump outside timeout; `0` disables SC checking |
| `GlobalTimeSequenceCounterHysteresis` | `0` | counts | Consecutive valid jumps required during timeout |
| `GlobalTimeRxDebounceTime` | `0` | ms | RX debounce window restarted by every SYNC/FUP; another SYNC/FUP inside the window is discarded |
| `RxCrcValidated` | `Ignored` | - | `Ignored`, `NotValidated`, `Optional`, `Validated`; `Mandatory` is accepted as an alias of `Validated` |
| `RxTmacValidated` | `false` | - | Config field (currently not consumed) |
| `SyncDataIdList` | `0..15` | 16 bytes | Must match the master's SYNC list when CRC is validated |
| `FupDataIdList` | `16..31` | 16 bytes | Must match the master's FUP list when CRC is validated |

CRC validation modes:

| Mode | no-CRC SYNC/FUP | with-CRC SYNC/FUP |
| --- | --- | --- |
| `Ignored` | accepted, CRC byte treated as User Byte | accepted, CRC not checked |
| `NotValidated` | accepted | rejected |
| `Optional` | accepted | accepted, CRC checked |
| `Validated` | rejected | accepted, CRC checked |

`RxCrcValidated` values are emitted as `CANTSYN_CRC_*` macros from
`CanTSyn_Priv.h`. Data ID lists shorter than 16 entries are padded with `0`;
longer lists are a generator error.

### 3.6 Generated files

`CanTSync.py` writes both files into the JSON file's `GEN/` directory:

```text
app/app/config/CanTSyn/slave/CanTSyn.json
  -> app/app/config/CanTSyn/slave/GEN/CanTSyn_Cfg.h
  -> app/app/config/CanTSyn/slave/GEN/CanTSyn_Cfg.c
```

The source defines `CanTSyn_Config`, which is what `CanTSyn_Init(&CanTSyn_Config)`
receives. `GEN/` is gitignored; regenerate or let SCons regenerate it when the
JSON changes.

## 4. How it works at runtime

```mermaid
sequenceDiagram
    participant S as StbM (master)
    participant M as CanTSyn master
    participant C as CAN bus
    participant T as CanTSyn slave
    participant U as StbM (slave)

    S->>M: t0 time tuple + user bytes
    M->>C: SYNC(D,SC,UserByte0,t0.seconds)
    C->>T: SYNC; t2r sampled here
    M->>M: TxConfirmation: t1r sampled
    M->>C: FUP(D,SC,OVS/SGW,t4r)
    C->>T: FUP; t3r sampled here
    T->>T: CRC + SC + D + FUP state checks
    T->>U: BusSetGlobalTime(timestamp, userData, t3r)
```

### 4.1 Master state machine

`IDLE -> SYNC -> SYNCED -> FUP -> FUPED -> IDLE`. A new trigger is accepted only
from `IDLE`; while a SYNC/FUP sequence is running, triggers are ignored
(`_00118`, `_00028`). `SYNCED`/`FUPED` move to `TIMEOUT` when the confirmation
timeout expires; `TIMEOUT` only waits for the late confirmation and then resets
to `IDLE` (`_00033`). Normal configurations keep the time-sync gap much larger
than one SYNC/FUP sequence.

`CanTSyn_SetTransmissionMode(controller, CANTSYN_TX_OFF)` moves the master on
that controller to `SUSPEND` (`_00043`). While suspended, no StbM query, timer
decrement or transmission happens; `CANTSYN_TX_ON` returns it to `IDLE` with
the timers preserved (`_00044`). The controller is resolved directly through
the generated `ControllerIdToDomainIdMap`, so no domain search is needed.

* **Cyclic trigger**: `GlobalTimeTxPeriod` and the expiry of
  `CyclicMsgResumeCounter` after an immediate SYNC (`_00120`, `_00121`).
* **Immediate trigger**: `StbM_GetTimeBaseUpdateCounter()` changes and the
  global time base is valid (`SWS_CanTSyn_00117`, `_00118`). An accepted
  trigger moves to `SYNC_IMMEDIATE` and, after transmission, to
  `SYNCED_IMMEDIATE`; debounce and the per-cycle limit only postpone the actual
  transmission (`_00125`). `CyclicMsgResumeCounter` is loaded with
  `CyclicMsgResumeTime` only when that immediate SYNC is confirmed with `E_OK`
  (`_00120`), so a failed immediate SYNC does not suspend cyclic transmission.
  A time base update seen while a SYNC/FUP sequence is active is not consumed
  until that sequence completes (`_00233`).
* **Debounce**: decremented every main function; after a successful TX
  confirmation it is reloaded. While it is non-zero, SYNC/FUP transmission is
  postponed.
* **Per-cycle limit**: `SyncTransmissionsPerCycle` is checked against a counter
  that is reset at the beginning of every `CanTSyn_MainFunction()`;
  `0` means unlimited (`_00228` - `_00230`).
* **Confirmation**: `E_OK` advances `SYNCED -> FUP` and samples `t1r`; `E_NOT_OK`
  returns to `IDLE` (`_00027`). If `TxConfirmationTimeout` expires, the state
  moves to `TIMEOUT`, no FUP is sent, and no new SYNC is accepted until
  `CanTSyn_TxConfirmation()` arrives with either `E_OK` or `E_NOT_OK`. That late
  confirmation resets the state machine to `IDLE`; the next SYNC starts only
  when a trigger becomes due again (`_00033`).

The SYNC payload writes User Byte 0 in byte 3 and User Byte 1 in byte 1 when no
CRC is used. FUP writes OVS in bits 1..0 and SGW in bit 2 of byte 3; byte 1 is
User Byte 2 when no CRC is used.

CRC is CRC8-H2F over payload bytes 2..n-1 with initial value `0xFF` and
`Crc_CalculateCRC8H2F(..., crc, FALSE)` for the data-id byte
(`_00054`, `_00055`).

### 4.2 Slave state machine

`IDLE -> SYNC -> IDLE`, driven by the FUP timeout.

* SYNC is accepted only if the frame type, CRC policy, domain id and sequence
  counter are valid. `t2r` is sampled before validation so it is not skewed by
  CRC calculation (`_00144`).
* A SYNC received while the FUP timeout is running is discarded and the sequence
  is reset (`_00182`). Any SYNC/FUP received inside `GlobalTimeRxDebounceTime`
  after the previous time message is also discarded (`_00183`).
* The first SC after startup is always accepted (`_00221`). `JumpWidth == 0`
  disables SC checking (`_00222`). Outside timeout, `0 < delta <= JumpWidth`
  is accepted (`_00223`).
* During timeout, a stuck SC is rejected, the first non-stuck SC is accepted,
  and later jumps need `Hysteresis` consecutive valid jumps
  (`_00224` - `_00227`). Hysteresis bookkeeping advances even for a jump that is
  not accepted yet.
* FUP must arrive in `SYNC` state, carry the same SC and domain id, and fit into
  `StbM_TimeStampType`. OVS and SGW update the resulting time/status.
* `StbM_BusSetGlobalTime()` receives the three user bytes from SYNC/FUP and a
  zero path delay (`_00115`).

## 5. Public API

| Function | Caller | Purpose |
| --- | --- | --- |
| `CanTSyn_Init(const CanTSyn_ConfigType *)` | EcuM | Reset domain contexts; pass `&CanTSyn_Config` from generated C |
| `CanTSyn_GetVersionInfo(Std_VersionInfoType *)` | anyone | Module version (4.1.1) |
| `CanTSyn_SetTransmissionMode(uint8_t, CanTSyn_TransmissionModeType)` | ComM / app | Enable/disable master TX per controller |
| `CanTSyn_RxIndication(PduIdType, const PduInfoType *)` | CanIf | SYNC/FUP reception; id is the CanIf network id |
| `CanTSyn_TxConfirmation(PduIdType, Std_ReturnType)` | CanIf | Confirmation/failure of a master SYNC or FUP |
| `CanTSyn_MainFunction(void)` | scheduler, every `MainFunctionPeriod` | Master TX state machine and slave FUP timeout |

DET errors: `CANTSYN_E_INVALID_PDUID`, `CANTSYN_E_UNINIT`,
`CANTSYN_E_NULL_POINTER`, `CANTSYN_E_INIT_FAILED`, `CANTSYN_E_PARAM`,
`CANTSYN_E_INV_CTRL_IDX`. `CANTSYN_E_FRESHNESSFAILURE` is the runtime error code
reserved by the spec.

## 6. Generate, build and test

SCons generates the JSON configs automatically as part of the application build:

```sh
# slave build (default in CanApp)
scons --app=CanApp

# master build: point app/app/SConscript at config/CanTSyn/master/CanTSyn.json
# and rebuild
scons --app=CanApp

# spec-driven gtest (public API only, 29 tests)
scons --app=gtest_CanTSyn
```

The gtest source is `test/unit_test/communication/CanTSyn/gtest_CanTSyn.cpp`.
Every `TEST_F` has a `// Spec:` comment naming the R23-11 requirement it
verifies. Tests drive only public APIs, callbacks and StbM/CanIf stubs; they do
not touch CanTSyn context structures. The suite automatically repeats twice with
`ASLOG` levels 0 and 4 so both log branches are exercised. Set
`CANTSYN_TEST_CALL_LOG=1` to print a compact call log for debugging.

## 7. Key notes and gotchas

1. **Domain order is the callback id.** CanIf passes its network index to
   `CanTSyn_RxIndication()` / `CanTSyn_TxConfirmation()`. Keep `Domains[]` in the
   same order as the CanIf networks that have `Up: "CanTSyn"`.
2. **Master and slave are normally two builds.** The demo selects the slave JSON;
   switch the `CanTSyn` entry in `app/app/SConscript` to the master JSON for a
   master-only image.
3. **CRC does not need Csm here.** CRC8-H2F is calculated directly through the
   `Crc` library using the configured Data ID lists.
4. **8 vs 16 bytes must agree.** `UseExtendedMsgFormat` changes both transmitted
   length and accepted receive length; a mismatch is silently dropped.
5. **A FUP without a preceding accepted SYNC is ignored.** Check domain ids and
   CRC settings on both sides before suspecting the bus.
6. **Values in JSON are milliseconds.** The generator converts them with
   `CANTSYN_CONVERT_MS_TO_MAIN_CYCLES()`; a value smaller than
   `MainFunctionPeriod` becomes one main cycle.

## 8. Troubleshooting

| Symptom | Likely cause |
| --- | --- |
| No SYNC frames at all | `StbM_GetCurrentTime()` does not report `STBM_STATUS_GLOBAL_TIME_BASE`, or `SetTransmissionMode()` set `TX_OFF` |
| SYNC sent but no FUP | Tx confirmation was `E_NOT_OK` or arrived after `TxConfirmationTimeout`; check `t1r >= t0r` |
| Slave rejects every frame | `GlobalTimeDomainId`, `RxCrcValidated` or Data ID lists differ between master and slave |
| SC jumps rejected | `JumpWidth`/`Hysteresis` too small, or a stuck SC was seen during timeout |
| `CANTSYN_E_INVALID_PDUID` from DET | CanIf network id exceeds `Domains[]`, or a master PDU id was used for RX / slave PDU id for TX |
| Generator error "unsupported Role" | Use `Master` or `Slave`, not `CANTSYN_MASTER` in a lowercase JSON string |

## 9. Known limitations

1. **TMAC is not implemented.** `TxTmacCalculated`, `RxTmacValidated` and
   `GlobalTimeSecureTmacLength` are generated for API/ECU compatibility only.
2. **`EnableTimeValidation` and `GlobalTimeMinMsgGap` are stored but not consumed**
   by the current state machine.
3. **`CanTSyn_Init()` uses the linked `CanTSyn_Config`** after validating that
   the pointer is non-NULL; passing a different config object is not supported.
4. **No LinTSyn / Ethernet TSyn** - CAN only.
5. **One in-flight master transfer per domain.** A delayed confirmation blocks
   the next SYNC until confirmation. On timeout the module waits in `TIMEOUT`
   for the late confirmation, sends no FUP, then resets to `IDLE`; the next SYNC
   starts only when a trigger becomes due again.
6. **Host simulation default StbM** (`USE_STBM_DFT` in `std_timer.c`) reports
   `STBM_STATUS_GLOBAL_TIME_BASE` and returns a virtual local time so the master
   demo can transmit a complete SYNC/FUP pair.

**Related documents:** [CanIf](CanIf.md) - [ComM](ComM.md) - [virtual CAN environment](virtual-can-env.md)
