/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2023 Parai Wang <parai@foxmail.com>
 *
 * ref: https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TimeSyncOverCAN.pdf
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "CanTSyn_Priv.h"
#include "CanTSyn.h"
#include "CanIf.h"
#include "Crc.h"
#include <string.h>
#include "Std_Debug.h"

#include "Det.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_CANTSYN 0
#define AS_LOG_CANTSYNI 0
#define AS_LOG_CANTSYNE 0

#define CANTSYN_CONFIG (&CanTSyn_Config)

#define CANTSYN_NANOSECONDS_PER_SECOND 1000000000u
/* @SWS_CanTSyn_00047, @SWS_CanTSyn_00154, @SWS_CanTSyn_00086:
 * OVS is two bits wide (0 .. 3 seconds) and SyncTimeNSec must stay within the
 * defined range of StbM_TimeStampType.nanoseconds (0 .. 999999999). */
#define CANTSYN_NANOSECONDS_MAX (CANTSYN_NANOSECONDS_PER_SECOND - 1u)
#define CANTSYN_NANOSECONDS_MAX_WITH_OVS                                                           \
  ((uint64_t)3u * CANTSYN_NANOSECONDS_PER_SECOND + CANTSYN_NANOSECONDS_MAX)
#define CANTSYNC_SC_UNKNOWN 0xFFu /* no valid SYNC received since Init, @SWS_CanTSyn_00221 */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern const CanTSyn_ConfigType CanTSyn_Config;
/* ================================ [ DATAS     ] ============================================== */
static uint8_t s_SyncTxCounter;
/* ================================ [ LOCALS    ] ============================================== */
/*               TM                            TS
 *               |                             |
 *       t0r --> | \   SYNC(s(t0r))            |
 *               |  \---------------------\    |
 *       t1r --> |                        \--> | <-- t2r: this must be in interrupt
 *               |                             |
 *               |                             |
 *       FUP --> | \  FUP(t4r=t1r-s(t0r))      |
 *               |  \---------------------\    |
 *               |                        \--> |
 *               |                             | <-- t3r: this can be in interrupt or pooling
 *               |                             |
 * T0SYNC seconds are put in the SYNC message; T0VLT/T1VLT measure the egress delay.
 * Capture actual time of transmission time t1r through transmit confirmation in the interrupt.
 * Capture actual time of reception time t2r through receive indication in the interrupt.
 *   computed rel.time = (t3r - t2r) + s(t0r) + t4r
 */
static uint8_t CanTSyn_CalcCrc(const uint8_t *payload, PduLengthType length, uint8_t dataId) {
  uint8_t crc;

  /* @SWS_CanTSyn_00054, @SWS_CanTSyn_00055 */
  crc = Crc_CalculateCRC8H2F(&payload[2], (uint32_t)(length - 2u), 0xFFu, TRUE);
  crc = Crc_CalculateCRC8H2F(&dataId, 1u, crc, FALSE);

  return crc;
}

static Std_ReturnType CanTSyn_CheckSyncType(uint8_t type, CanTSyn_RxCrcValidatedType validated) {
  Std_ReturnType ret = E_NOT_OK;

  switch (validated) {
  case CANTSYN_CRC_NOT_VALIDATED:
    if (CANTSYN_SYNC_NO_CRC == type) {
      ret = E_OK;
    }
    break;
  case CANTSYN_CRC_VALIDATED:
    if (CANTSYN_SYNC_WITH_CRC == type) {
      ret = E_OK;
    }
    break;
  case CANTSYN_CRC_OPTIONAL:
  case CANTSYN_CRC_IGNORED:
    if ((CANTSYN_SYNC_NO_CRC == type) || (CANTSYN_SYNC_WITH_CRC == type)) {
      ret = E_OK;
    }
    break;
  default:
    break;
  }

  return ret;
}

static Std_ReturnType CanTSyn_CheckFupType(uint8_t type, CanTSyn_RxCrcValidatedType validated) {
  Std_ReturnType ret = E_NOT_OK;

  switch (validated) {
  case CANTSYN_CRC_NOT_VALIDATED:
    if (CANTSYN_FUP_NO_CRC == type) {
      ret = E_OK;
    }
    break;
  case CANTSYN_CRC_VALIDATED:
    if (CANTSYN_FUP_WITH_CRC == type) {
      ret = E_OK;
    }
    break;
  case CANTSYN_CRC_OPTIONAL:
  case CANTSYN_CRC_IGNORED:
    if ((CANTSYN_FUP_NO_CRC == type) || (CANTSYN_FUP_WITH_CRC == type)) {
      ret = E_OK;
    }
    break;
  default:
    break;
  }

  return ret;
}

static boolean CanTSyn_IsSyncRequest(CanTSync_MasterStateType state) {
  boolean matched = FALSE;

  if ((CANTSYN_MASTER_SYNC == state) || (CANTSYN_MASTER_SYNC_IMMEDIATE == state)) {
    matched = TRUE;
  }

  return matched;
}

static boolean CanTSyn_IsSyncConfirmation(CanTSync_MasterStateType state) {
  boolean matched = FALSE;

  if ((CANTSYN_MASTER_SYNCED == state) || (CANTSYN_MASTER_SYNCED_IMMEDIATE == state)) {
    matched = TRUE;
  }

  return matched;
}

static void CanTSyn_RequestSync(const CanTSyn_GlobalTimeDomainType *domain, boolean globalTimeBase,
                                boolean immediate) {
  CanTSyn_MasterContextType *context = domain->U.M.Context;
  const CanTSyn_GlobalTimeMasterType *Master = domain->U.M.Master;
  CanTSync_MasterStateType requested = CANTSYN_MASTER_SYNC;
  boolean limitOk = FALSE;
  boolean pending = FALSE;

  /* @SWS_CanTSyn_00028, @SWS_CanTSyn_00118: a request is only accepted with
   * global time base available and while the per-cycle limit allows it. */
  if (0u == Master->SyncTransmissionsPerCycle) {
    limitOk = TRUE;
  } else if (s_SyncTxCounter < Master->SyncTransmissionsPerCycle) {
    limitOk = TRUE;
  } else {
    /* no SYNC request may be started in this main cycle */
  }

  /* @SWS_CanTSyn_00232: while a SYNC request is deferred, the newest request
   * replaces it; a completed SYNC/FUP sequence is never interrupted. */
  if ((TRUE == globalTimeBase) && (TRUE == limitOk)) {
    if ((CANTSYN_MASTER_IDLE == context->State) || (CANTSYN_MASTER_SYNC == context->State) ||
        (CANTSYN_MASTER_SYNC_IMMEDIATE == context->State)) {
      pending = TRUE;
    }
  }

  if (TRUE == pending) {
    if (TRUE == immediate) {
      requested = CANTSYN_MASTER_SYNC_IMMEDIATE;
    } else {
      requested = CANTSYN_MASTER_SYNC;
    }
    context->State = requested;
  }
}

static boolean CanTSyn_IsSequenceCounterValid(const CanTSyn_GlobalTimeDomainType *domain,
                                              uint8_t sc, StbM_TimeBaseStatusType status,
                                              boolean *firstInTimeout, uint8_t *hysteresisCount) {
  const CanTSyn_SlaveContextType *context = domain->U.S.Context;
  const CanTSyn_GlobalTimeSlaveType *Slave = domain->U.S.Slave;
  uint8_t diff;
  uint8_t jumpWidth;
  uint8_t count;
  boolean timeout = FALSE;
  boolean valid = FALSE;

  diff = (uint8_t)((sc - context->SC) & 0x0Fu);
  jumpWidth = Slave->GlobalTimeSequenceCounterJumpWidth;
  count = *hysteresisCount;
  if (0u != (status & STBM_STATUS_TIMEOUT)) {
    timeout = TRUE;
  }

  /* @SWS_CanTSyn_00221: the first SYNC after startup is always accepted */
  if (CANTSYNC_SC_UNKNOWN == context->SC) {
    valid = TRUE;
  } else if (0u == jumpWidth) {
    /* @SWS_CanTSyn_00222: check disabled */
    valid = TRUE;
  } else if (FALSE == timeout) {
    /* @SWS_CanTSyn_00223 */
    if ((diff > 0u) && (diff <= jumpWidth)) {
      valid = TRUE;
    }
  } else if (0u == diff) {
    /* @SWS_CanTSyn_00224: stuck SC is invalid during timeout */
    count = 0u;
  } else if (FALSE == *firstInTimeout) {
    /* @SWS_CanTSyn_00225: first non-stuck SC during timeout is accepted */
    valid = TRUE;
    *firstInTimeout = TRUE;
    count = 0u;
  } else {
    /* @SWS_CanTSyn_00226, @SWS_CanTSyn_00227 */
    if (diff <= jumpWidth) {
      count++;
      if (count > Slave->GlobalTimeSequenceCounterHysteresis) {
        valid = TRUE;
      }
    } else {
      count = 0u;
    }
  }

  *hysteresisCount = count;

  return valid;
}

static boolean CanTSyn_HandleRxDebounce(const CanTSyn_GlobalTimeDomainType *domain) {
  CanTSyn_SlaveContextType *context = domain->U.S.Context;
  const CanTSyn_GlobalTimeSlaveType *Slave = domain->U.S.Slave;
  boolean active = FALSE;

  /* @SWS_CanTSyn_00183: the window is measured from the previous SYNC/FUP. */
  if (context->RxDebounceCounter > 0u) {
    active = TRUE;
  }
  context->RxDebounceCounter = Slave->GlobalTimeRxDebounceTime;

  return active;
}

static void CanTSyn_ResetSlaveSequence(CanTSyn_SlaveContextType *context) {
  context->State = CANTSYN_SLAVE_IDLE; /* @SWS_CanTSyn_00182, @SWS_CanTSyn_00183 */
  context->Timer = 0u;
  context->HysteresisCounter = 0u;
  context->FirstInTimeout = FALSE;
}

static void CanTSyn_HandleMsgSync(const CanTSyn_GlobalTimeDomainType *domain,
                                  const uint8_t *payload, PduLengthType length,
                                  const StbM_VirtualLocalTimeType *t2r) {
  CanTSyn_SlaveContextType *context = domain->U.S.Context;
  const CanTSyn_GlobalTimeSlaveType *Slave = domain->U.S.Slave;
  StbM_TimeTupleType tuple = {{0u, 0u}, {0u, 0u, 0u, 0u}, 0u};
  StbM_TimeBaseStatusType status = 0u;
  uint8_t D;
  uint8_t SC;
  uint8_t dataId;
  uint8_t crc;
  uint8_t hysteresisCount;
  Std_ReturnType ret = E_OK;
  boolean scValid;
  boolean firstInTimeout;
  boolean rxDebounceActive;

  rxDebounceActive = CanTSyn_HandleRxDebounce(domain);
  if (TRUE == rxDebounceActive) {
    /* @SWS_CanTSyn_00183: discard and reset before any message validation. */
    CanTSyn_ResetSlaveSequence(context);
    ret = E_NOT_OK;
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00182: SYNC is discarded only while the FUP timeout is running. */
    if ((CANTSYN_SLAVE_SYNC == context->State) && (0u < context->Timer)) {
      CanTSyn_ResetSlaveSequence(context);
      ret = E_NOT_OK;
    }
  }

  D = (payload[2] >> 4) & 0x0Fu;
  SC = payload[2] & 0x0Fu;
  dataId = Slave->SyncDataIdList[SC];
  if (E_OK == ret) {
    ret = CanTSyn_CheckSyncType(payload[0], Slave->RxCrcValidated);
  }

  /* @SWS_CanTSyn_00144: t2r is sampled before CRC/SC validation in RxIndication */
  if (E_OK == ret) {
    ret = StbM_GetCurrentTime(domain->SynchronizedTimeBaseRef, &tuple, NULL);
    if (E_OK == ret) {
      status = tuple.timeBaseStatus;
    }
  }

  if (E_OK == ret) {
    if (CANTSYN_SYNC_WITH_CRC == payload[0]) {
      if ((CANTSYN_CRC_VALIDATED == Slave->RxCrcValidated) ||
          (CANTSYN_CRC_OPTIONAL == Slave->RxCrcValidated)) {
        crc = CanTSyn_CalcCrc(payload, length, dataId);
        if (crc != payload[1]) {
          ASLOG(CANTSYNE, ("Slave get SYNC with invalid CRC %x != %x\n", crc, payload[1]));
          ret = E_NOT_OK;
        }
      } else if (CANTSYN_CRC_NOT_VALIDATED == Slave->RxCrcValidated) {
        ret = E_NOT_OK;
      } else {
        /* @SWS_CanTSyn_00059: CRC_IGNORED does not check the CRC */
      }
    } else {
      if (CANTSYN_CRC_VALIDATED == Slave->RxCrcValidated) {
        ret = E_NOT_OK;
      }
    }
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00086: D must match the configured Time Domain */
    if (D != domain->GlobalTimeDomainId) {
      ret = E_NOT_OK;
    }
  }

  firstInTimeout = context->FirstInTimeout;
  hysteresisCount = context->HysteresisCounter;
  scValid = CanTSyn_IsSequenceCounterValid(domain, SC, status, &firstInTimeout, &hysteresisCount);
  if (E_OK == ret) {
    /* @SWS_CanTSyn_00224 - 00227: hysteresis bookkeeping advances even when the
     * current jump is not yet accepted. */
    context->FirstInTimeout = firstInTimeout;
    context->HysteresisCounter = hysteresisCount;
    if (FALSE == scValid) {
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    context->T2r = *t2r;
    context->St0r = ((uint32_t)payload[4] << 24) + ((uint32_t)payload[5] << 16) +
                    ((uint32_t)payload[6] << 8) + payload[7];
    context->SC = SC;
    context->FirstInTimeout = firstInTimeout;
    context->HysteresisCounter = hysteresisCount;
    if (0u == (status & STBM_STATUS_TIMEOUT)) {
      context->FirstInTimeout = FALSE;
      context->HysteresisCounter = 0u;
    }
    if (CANTSYN_SYNC_NO_CRC == payload[0]) {
      context->UserByte1 = payload[1];
      context->UserByte0 = payload[3];
    } else {
      context->UserByte1 = 0u;
      context->UserByte0 = 0u;
    }
    /* @SWS_CanTSyn_00063 */
    context->Timer = Slave->GlobalTimeFollowUpTimeout;
    context->State = CANTSYN_SLAVE_SYNC;
    ASLOG(CANTSYNI,
          ("t2r is 0x%08x%08x\n", context->T2r.nanosecondsHi, context->T2r.nanosecondsLo));
  }
}

static Std_ReturnType CanTSyn_CalcGlobalTimestamp(StbM_TimeStampType *timestamp, uint32_t st0r,
                                                  uint32_t t4r, uint8_t ovs,
                                                  const StbM_VirtualLocalTimeType *t2r,
                                                  const StbM_VirtualLocalTimeType *t3r) {
  Std_ReturnType ret = E_OK;
  uint32_t diff = 0u;
  uint32_t seconds = 0u;

  if (t3r->nanosecondsLo >= t2r->nanosecondsLo) {
    diff = t3r->nanosecondsLo - t2r->nanosecondsLo;
    if (t3r->nanosecondsHi != t2r->nanosecondsHi) {
      /* High word differs by at least 2^32 ns, which is invalid for CanTSyn. */
      ASLOG(CANTSYNE, ("t3r - t2r too large\n"));
      ret = E_NOT_OK;
    }
  } else {
    if ((t3r->nanosecondsHi - t2r->nanosecondsHi) != 1u) {
      ret = E_NOT_OK;
    } else {
      diff = (UINT32_MAX - t2r->nanosecondsLo) + 1u + t3r->nanosecondsLo;
    }
  }

  if (E_OK == ret) {
    timestamp->seconds = diff / CANTSYN_NANOSECONDS_PER_SECOND;
    diff = diff - timestamp->seconds * CANTSYN_NANOSECONDS_PER_SECOND;

    seconds = t4r / CANTSYN_NANOSECONDS_PER_SECOND;
    timestamp->nanoseconds = t4r - seconds * CANTSYN_NANOSECONDS_PER_SECOND + diff;
    if (timestamp->nanoseconds >= CANTSYN_NANOSECONDS_PER_SECOND) {
      timestamp->nanoseconds -= CANTSYN_NANOSECONDS_PER_SECOND;
      timestamp->seconds += 1u;
    }

    timestamp->seconds += ovs + seconds;
    timestamp->secondsHi = 0u;

    if (st0r > (UINT32_MAX - timestamp->seconds)) {
      timestamp->secondsHi = 1u;
      timestamp->seconds = timestamp->seconds - (UINT32_MAX - st0r + 1u);
    } else {
      timestamp->seconds += st0r;
    }
  }

  return ret;
}

static void CanTSyn_HandleMsgFup(const CanTSyn_GlobalTimeDomainType *domain, const uint8_t *payload,
                                 PduLengthType length) {
  CanTSyn_SlaveContextType *context = domain->U.S.Context;
  const CanTSyn_GlobalTimeSlaveType *Slave = domain->U.S.Slave;
  StbM_VirtualLocalTimeType t3r = {0u, 0u};
  StbM_UserDataType userData = {0u, 0u, 0u, 0u};
  StbM_MeasurementType measureData = {0u};
  StbM_TimeStampType timestamp = {0u, 0u, 0u, 0u};
  uint8_t D;
  uint8_t SC;
  uint8_t dataId;
  uint8_t crc;
  uint8_t ovs;
  uint8_t sgw;
  uint32_t t4r;
  Std_ReturnType ret = E_OK;
  boolean rxDebounceActive;

  rxDebounceActive = CanTSyn_HandleRxDebounce(domain);
  if (TRUE == rxDebounceActive) {
    /* @SWS_CanTSyn_00183: discard and reset before any message validation. */
    CanTSyn_ResetSlaveSequence(context);
    ret = E_NOT_OK;
  }

  D = (payload[2] >> 4) & 0x0Fu;
  SC = payload[2] & 0x0Fu;
  dataId = Slave->FupDataIdList[SC];
  t4r = ((uint32_t)payload[4] << 24) + ((uint32_t)payload[5] << 16) + ((uint32_t)payload[6] << 8) +
        payload[7];
  if (E_OK == ret) {
    ret = CanTSyn_CheckFupType(payload[0], Slave->RxCrcValidated);
  }

  if (E_OK == ret) {
    if (CANTSYN_FUP_WITH_CRC == payload[0]) {
      if ((CANTSYN_CRC_VALIDATED == Slave->RxCrcValidated) ||
          (CANTSYN_CRC_OPTIONAL == Slave->RxCrcValidated)) {
        crc = CanTSyn_CalcCrc(payload, length, dataId);
        if (crc != payload[1]) {
          ASLOG(CANTSYNE, ("Slave get FUP with invalid CRC %x != %x\n", crc, payload[1]));
          ret = E_NOT_OK;
        }
      } else if (CANTSYN_CRC_NOT_VALIDATED == Slave->RxCrcValidated) {
        ret = E_NOT_OK;
      } else {
        /* @SWS_CanTSyn_00062: CRC_IGNORED does not check the CRC */
      }
    }
  }

  if (E_OK == ret) {
    if (CANTSYN_SLAVE_SYNC != context->State) {
      ASLOG(CANTSYNE, ("Slave get FUP when in state %d\n", context->State));
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00076 */
    if (SC != context->SC) {
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00086 */
    if (D != domain->GlobalTimeDomainId) {
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00086: SyncTimeNSec must fit StbM_TimeStampType.nanoseconds */
    if (t4r >= CANTSYN_NANOSECONDS_PER_SECOND) {
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    ret = StbM_GetCurrentVirtualLocalTime(domain->SynchronizedTimeBaseRef, &t3r);
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00016: bit 2 is SGW, bits 1..0 are OVS */
    sgw = (uint8_t)((payload[3] >> 2u) & 0x01u); /* SyncToGTM = 0, SyncToSubDomain = 1 */
    ovs = (uint8_t)(payload[3] & 0x03u);
    if (0u != sgw) {
      timestamp.timeBaseStatus |= STBM_STATUS_SYNC_TO_GATEWAY; /* @SWS_CanTSyn_00133 */
    }
    ret = CanTSyn_CalcGlobalTimestamp(&timestamp, context->St0r, t4r, ovs, &context->T2r, &t3r);
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00087, @SWS_CanTSyn_00011 - 00014 */
    userData.userDataLength = 3u;
    userData.userByte0 = context->UserByte0;
    userData.userByte1 = context->UserByte1;
    if (CANTSYN_FUP_NO_CRC == payload[0]) {
      userData.userByte2 = payload[1];
    }
    /* @SWS_CanTSyn_00115: pathDelay shall be 0 */
    (void)StbM_BusSetGlobalTime(domain->SynchronizedTimeBaseRef, &timestamp, &userData,
                                &measureData, &t3r);
    context->Timer = 0u;
    context->State = CANTSYN_SLAVE_IDLE;
  }
}

static void CanTSyn_TransmitSYNC(const CanTSyn_GlobalTimeDomainType *domain) {
  Std_ReturnType ret = E_OK;
  uint8_t data[16];
  PduInfoType PduInfo = {NULL, NULL, 0u};
  StbM_TimeTupleType tuple = {{0u, 0u}, {0u, 0u, 0u, 0u}, 0u};
  StbM_UserDataType userData = {0u, 0u, 0u, 0u};
  uint32_t st0r;
  uint8_t sc;
  uint8_t dataId;
  CanTSyn_MasterContextType *context = domain->U.M.Context;
  const CanTSyn_GlobalTimeMasterType *Master = domain->U.M.Master;

  sc = context->SC;
  dataId = Master->SyncDataIdList[sc];
  if (TRUE == Master->GlobalTimeTxCrcSecured) {
    data[0] = CANTSYN_SYNC_WITH_CRC;
  } else {
    data[0] = CANTSYN_SYNC_NO_CRC;
  }

  /* @SWS_CanTSyn_00149: read the [T0SYNC; T0VLT] tuple from StbM */
  ret = StbM_GetCurrentTime(domain->SynchronizedTimeBaseRef, &tuple, &userData);
  if (E_OK == ret) {
    st0r = tuple.globalTime.seconds;
    data[2] = (uint8_t)((domain->GlobalTimeDomainId << 4) + sc);
    /* @SWS_CanTSyn_00015, @SWS_CanTSyn_00017: byte 3 is User Byte 0 in both formats */
    data[3] = userData.userByte0;
    data[4] = (uint8_t)((st0r >> 24) & 0xFFu);
    data[5] = (uint8_t)((st0r >> 16) & 0xFFu);
    data[6] = (uint8_t)((st0r >> 8) & 0xFFu);
    data[7] = (uint8_t)(st0r & 0xFFu);
    if (TRUE == domain->UseExtendedMsgFormat) {
      memset(&data[8], 0, 8);
      PduInfo.SduLength = 16u;
    } else {
      PduInfo.SduLength = 8u;
    }
    if (TRUE == Master->GlobalTimeTxCrcSecured) {
      data[1] = CanTSyn_CalcCrc(data, PduInfo.SduLength, dataId);
    } else {
      /* @SWS_CanTSyn_00015: byte 1 is User Byte 1 */
      data[1] = userData.userByte1;
    }
  }

  if (E_OK == ret) {
    PduInfo.SduDataPtr = data;
    ret = CanIf_Transmit(Master->TxPduId, &PduInfo);
    s_SyncTxCounter++; /* @SWS_CanTSyn_00230 */
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00151, @SWS_CanTSyn_00030: keep only the global nanoseconds
     * and the gateway status needed by the following FUP. */
    context->T0GlobalTimeNs = tuple.globalTime.nanoseconds;
    if (0u != (tuple.timeBaseStatus & STBM_STATUS_SYNC_TO_GATEWAY)) {
      context->T0SyncToGateway = TRUE;
    } else {
      context->T0SyncToGateway = FALSE;
    }
    context->T0r = tuple.virtualLocalTime;
    /* @SWS_CanTSyn_00048: SC increments on every SYNC transmission request and wraps at 15 */
    context->SC++;
    if (context->SC > 15u) {
      context->SC = 0u;
    }
    if (CANTSYN_MASTER_SYNC_IMMEDIATE == context->State) {
      context->State = CANTSYN_MASTER_SYNCED_IMMEDIATE;
    } else {
      context->State = CANTSYN_MASTER_SYNCED;
    }
    context->TxTimeout = Master->TxConfirmationTimeout;
  }
}

static void CanTSyn_TransmitFUP(const CanTSyn_GlobalTimeDomainType *domain) {
  Std_ReturnType ret = E_OK;
  uint8_t data[16];
  PduInfoType PduInfo = {NULL, NULL, 0u};
  StbM_UserDataType userData = {0u, 0u, 0u, 0u};
  uint64_t t4r;
  uint64_t t0rNs;
  uint64_t t1rNs;
  uint8_t ovs = 0u;
  uint8_t sc;
  uint8_t dataId;
  uint8_t sgw;
  CanTSyn_MasterContextType *context = domain->U.M.Context;
  const CanTSyn_GlobalTimeMasterType *Master = domain->U.M.Master;

  /* @SWS_CanTSyn_00049: SC is the next SYNC counter, so the FUP uses the previous one. */
  sc = context->SC;
  if (0u == sc) {
    sc = 15u;
  } else {
    sc--;
  }
  dataId = Master->FupDataIdList[sc];
  if (TRUE == Master->GlobalTimeTxCrcSecured) {
    data[0] = CANTSYN_FUP_WITH_CRC;
  } else {
    data[0] = CANTSYN_FUP_NO_CRC;
  }

  /* @SWS_CanTSyn_00049: FUP uses the SC of the corresponding SYNC */
  data[2] = (uint8_t)((domain->GlobalTimeDomainId << 4) + sc);

  t0rNs = ((uint64_t)context->T0r.nanosecondsHi << 32) + context->T0r.nanosecondsLo;
  t1rNs = ((uint64_t)context->T1r.nanosecondsHi << 32) + context->T1r.nanosecondsLo;
  if (t1rNs < t0rNs) {
    ASLOG(CANTSYNE, ("master FUP: t1r before t0r\n"));
    ret = E_NOT_OK;
    context->State = CANTSYN_MASTER_IDLE;
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00151: T4 = T0SYNC_ns + (T1VLT - T0VLT) */
    t4r = t1rNs - t0rNs + context->T0GlobalTimeNs;
    if (t4r >= (uint64_t)CANTSYN_NANOSECONDS_PER_SECOND) {
      /* @SWS_CanTSyn_00047: OVS cannot represent more than three seconds and
       * @SWS_CanTSyn_00154: SyncTimeNSec must be the nanoseconds portion only. */
      if (t4r <= CANTSYN_NANOSECONDS_MAX_WITH_OVS) {
        ovs = (uint8_t)(t4r / CANTSYN_NANOSECONDS_PER_SECOND);
        t4r = t4r - ((uint64_t)ovs * CANTSYN_NANOSECONDS_PER_SECOND);
      } else {
        ASLOG(CANTSYNE, ("master FUP overflow\n"));
        ret = E_NOT_OK;
        context->State = CANTSYN_MASTER_IDLE;
      }
    }
  }

  if (E_OK == ret) {
    /* @SWS_CanTSyn_00030: SGW follows SYNC_TO_GATEWAY of the corresponding time base */
    if (TRUE == context->T0SyncToGateway) {
      sgw = 1u;
    } else {
      sgw = 0u;
    }
    if (0u != sgw) {
      data[3] = (uint8_t)(0x04u + ovs);
    } else {
      data[3] = ovs;
    }
    data[4] = (uint8_t)((t4r >> 24) & 0xFFu);
    data[5] = (uint8_t)((t4r >> 16) & 0xFFu);
    data[6] = (uint8_t)((t4r >> 8) & 0xFFu);
    data[7] = (uint8_t)(t4r & 0xFFu);
    if (TRUE == domain->UseExtendedMsgFormat) {
      memset(&data[8], 0, 8);
      PduInfo.SduLength = 16u;
    } else {
      PduInfo.SduLength = 8u;
    }
    if (TRUE == Master->GlobalTimeTxCrcSecured) {
      data[1] = CanTSyn_CalcCrc(data, PduInfo.SduLength, dataId);
    } else {
      /* @SWS_CanTSyn_00016: byte 1 is User Byte 2 */
      data[1] = userData.userByte2;
    }

    PduInfo.SduDataPtr = data;
    ret = CanIf_Transmit(Master->TxPduId, &PduInfo);
  }

  if (E_OK == ret) {
    context->State = CANTSYN_MASTER_FUPED;
    context->TxTimeout = Master->TxConfirmationTimeout;
  }
}

static void CanTSyn_MainMaster(const CanTSyn_GlobalTimeDomainType *domain) {
  Std_ReturnType ret;
  StbM_TimeTupleType tuple = {{0u, 0u}, {0u, 0u, 0u, 0u}, 0u};
  StbM_TimeBaseStatusType status = 0u;
  uint8_t cnt = 0u;
  uint8_t limit;
  boolean globalTimeBase = FALSE;
  boolean sequenceActive = FALSE;
  CanTSyn_MasterContextType *context = domain->U.M.Context;
  const CanTSyn_GlobalTimeMasterType *Master = domain->U.M.Master;

  /* @SWS_CanTSyn_00043: while TX is OFF the state is CANTSYN_MASTER_SUSPEND.
   * All master timers stay frozen and no StbM query/transmission is made. */
  if (CANTSYN_MASTER_SUSPEND != context->State) {
    if ((TRUE == CanTSyn_IsSyncConfirmation(context->State)) ||
        (CANTSYN_MASTER_FUPED == context->State)) {
      if (context->TxTimeout > 0u) {
        context->TxTimeout--;
        if (0u == context->TxTimeout) {
          /* @SWS_CanTSyn_00033: wait for the late confirmation; no FUP and no new SYNC */
          context->State = CANTSYN_MASTER_TIMEOUT;
          ASLOG(CANTSYNE, ("Master TX confirmation timeout, waiting for confirmation\n"));
        }
      }
    }

    limit = Master->SyncTransmissionsPerCycle;
    ret = StbM_GetCurrentTime(domain->SynchronizedTimeBaseRef, &tuple, NULL);
    if (E_OK == ret) {
      status = tuple.timeBaseStatus;
      if (0u != (status & STBM_STATUS_GLOBAL_TIME_BASE)) {
        globalTimeBase = TRUE;
      }
    }

    if (context->DebounceCounter > 0u) {
      context->DebounceCounter--; /* @SWS_CanTSyn_00231 */
    }

    if (context->CyclicMsgResumeCounter > 0u) {
      context->CyclicMsgResumeCounter--; /* @SWS_CanTSyn_00220 */
      if (0u == context->CyclicMsgResumeCounter) {
        CanTSyn_RequestSync(domain, globalTimeBase, FALSE); /* @SWS_CanTSyn_00121 */
      }
    }

    if (context->Timer > 0u) {
      context->Timer--;
      if (0u == context->Timer) {
        if (0u == context->DebounceCounter) {
          if (Master->GlobalTimeTxPeriod > 0u) {
            context->Timer = Master->GlobalTimeTxPeriod;
          }
        } else {
          context->Timer = 1u; /* @SWS_CanTSyn_00125: keep the request alive */
        }
        if (0u == context->CyclicMsgResumeCounter) {
          CanTSyn_RequestSync(domain, globalTimeBase, FALSE); /* @SWS_CanTSyn_00028 */
        }
      }
    }

    /* @SWS_CanTSyn_00233: do not consume a time base update while the current
     * SYNC/FUP sequence is still active; the request is re-detected after it ends. */
    if ((CANTSYN_MASTER_SYNCED == context->State) ||
        (CANTSYN_MASTER_SYNCED_IMMEDIATE == context->State) ||
        (CANTSYN_MASTER_FUP == context->State) || (CANTSYN_MASTER_FUPED == context->State) ||
        (CANTSYN_MASTER_TIMEOUT == context->State)) {
      sequenceActive = TRUE;
    }

    if (TRUE == Master->ImmediateTimeSync) {
      cnt = StbM_GetTimeBaseUpdateCounter(domain->SynchronizedTimeBaseRef); /* @SWS_CanTSyn_00117 */
      if ((FALSE == sequenceActive) && (cnt != context->TimeBaseUpdateCounter)) {
        context->TimeBaseUpdateCounter = cnt;
        CanTSyn_RequestSync(domain, globalTimeBase, TRUE); /* @SWS_CanTSyn_00118 */
      }
    }

    /* @SWS_CanTSyn_00125: debounce defers a pending SYNC/FUP transmission.
     * TX_ON/global time base are already checked by CanTSyn_RequestSync before
     * CANTSYN_MASTER_SYNC is entered, so the state alone decides the
     * transmission due here. */
    if (0u == context->DebounceCounter) {
      if ((TRUE == CanTSyn_IsSyncRequest(context->State)) &&
          ((0u == limit) || (s_SyncTxCounter < limit))) {
        CanTSyn_TransmitSYNC(domain);
      } else if (CANTSYN_MASTER_FUP == context->State) {
        CanTSyn_TransmitFUP(domain); /* @SWS_CanTSyn_00032 */
      } else {
        /* no transmission due */
      }
    }
  }
}

static void CanTSyn_MainSlave(const CanTSyn_GlobalTimeDomainType *domain) {
  CanTSyn_SlaveContextType *context = domain->U.S.Context;

  if (context->RxDebounceCounter > 0u) {
    context->RxDebounceCounter--; /* @SWS_CanTSyn_00183 */
  }

  if (CANTSYN_SLAVE_IDLE != context->State) {
    if (context->Timer > 0u) {
      context->Timer--; /* @SWS_CanTSyn_00063 */
      if (0u == context->Timer) {
        ASLOG(CANTSYNE, ("Slave timeout in state %d\n", context->State));
        context->State = CANTSYN_SLAVE_IDLE;
      }
    }
  }
}
/* ================================ [ FUNCTIONS ] ============================================== */
void CanTSyn_Init(const CanTSyn_ConfigType *configPtr) {
  int i;
  const CanTSyn_GlobalTimeDomainType *domain;
  const CanTSyn_GlobalTimeMasterType *Master = NULL;

  DET_VALIDATE(NULL != configPtr, 0x01, CANTSYN_E_INIT_FAILED, return);

  s_SyncTxCounter = 0u;
  for (i = 0; i < CANTSYN_CONFIG->NumOfGlobalTimeDomains; i++) {
    domain = &CANTSYN_CONFIG->GlobalTimeDomains[i];
    if (CANTSYN_MASTER == domain->DomainType) {
      Master = domain->U.M.Master;
      memset(domain->U.M.Context, 0, sizeof(CanTSyn_MasterContextType));
      domain->U.M.Context->Timer = Master->GlobalTimeTxPeriod;
    } else {
      memset(domain->U.S.Context, 0, sizeof(CanTSyn_SlaveContextType));
      domain->U.S.Context->SC = CANTSYNC_SC_UNKNOWN; /* @SWS_CanTSyn_00221 */
    }
  }
}

void CanTSyn_SetTransmissionMode(uint8_t ctrlIdx, CanTSyn_TransmissionModeType mode) {
  const CanTSyn_GlobalTimeDomainType *domain = NULL;
  CanTSyn_MasterContextType *context;
  uint8_t domainId;

  DET_VALIDATE(ctrlIdx < CANTSYN_CONFIG->NumOfControllerIds, 0x03, CANTSYN_E_INV_CTRL_IDX, return);
  DET_VALIDATE((CANTSYN_TX_OFF == mode) || (CANTSYN_TX_ON == mode), 0x03, CANTSYN_E_PARAM, return);

  if ((ctrlIdx < CANTSYN_CONFIG->NumOfControllerIds) &&
      (NULL != CANTSYN_CONFIG->ControllerIdToDomainIdMap)) {
    domainId = CANTSYN_CONFIG->ControllerIdToDomainIdMap[ctrlIdx];
    if (0xFFu != domainId) {
      domain = &CANTSYN_CONFIG->GlobalTimeDomains[domainId];
      if (CANTSYN_MASTER == domain->DomainType) {
        context = domain->U.M.Context;
        if (CANTSYN_TX_OFF == mode) {
          context->State = CANTSYN_MASTER_SUSPEND; /* @SWS_CanTSyn_00043 */
        } else if (CANTSYN_TX_ON == mode) {
          if (CANTSYN_MASTER_SUSPEND == context->State) {
            context->State = CANTSYN_MASTER_IDLE; /* @SWS_CanTSyn_00044 */
          }
        } else {
          /* invalid mode is reported by DET */
        }
      }
    }
  }
}

void CanTSyn_RxIndication(PduIdType rxPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_OK;
  const CanTSyn_GlobalTimeDomainType *domain = NULL;
  StbM_VirtualLocalTimeType t2r = {0u, 0u};

  DET_VALIDATE(NULL != pduInfoPtr, 0x42, CANTSYN_E_NULL_POINTER, return);
  DET_VALIDATE(NULL != pduInfoPtr->SduDataPtr, 0x42, CANTSYN_E_NULL_POINTER, return);
  DET_VALIDATE(rxPduId < CANTSYN_CONFIG->NumOfGlobalTimeDomains, 0x42, CANTSYN_E_INVALID_PDUID,
               return);

  domain = &CANTSYN_CONFIG->GlobalTimeDomains[rxPduId];
  DET_VALIDATE(CANTSYN_SLAVE == domain->DomainType, 0x42, CANTSYN_E_INVALID_PDUID, return);

  ASLOG(CANTSYN, ("[%d]RX len=%d data=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", rxPduId,
                  pduInfoPtr->SduLength, pduInfoPtr->SduDataPtr[0], pduInfoPtr->SduDataPtr[1],
                  pduInfoPtr->SduDataPtr[2], pduInfoPtr->SduDataPtr[3], pduInfoPtr->SduDataPtr[4],
                  pduInfoPtr->SduDataPtr[5], pduInfoPtr->SduDataPtr[6], pduInfoPtr->SduDataPtr[7]));
  if (TRUE == domain->UseExtendedMsgFormat) {
    if (16u != pduInfoPtr->SduLength) {
      ret = E_NOT_OK;
      ASLOG(CANTSYNE, ("[%d] message length is not 16\n", (int)rxPduId));
    }
  } else {
    if (8u != pduInfoPtr->SduLength) {
      ret = E_NOT_OK;
      ASLOG(CANTSYNE, ("[%d] message length is not 8\n", (int)rxPduId));
    }
  }

  if (E_OK == ret) {
    switch (pduInfoPtr->SduDataPtr[0]) {
    case CANTSYN_SYNC_NO_CRC:
    case CANTSYN_SYNC_WITH_CRC:
      /* @SWS_CanTSyn_00144: sample VLT before CRC/SC validation */
      ret = StbM_GetCurrentVirtualLocalTime(domain->SynchronizedTimeBaseRef, &t2r);
      if (E_OK == ret) {
        CanTSyn_HandleMsgSync(domain, pduInfoPtr->SduDataPtr, pduInfoPtr->SduLength, &t2r);
      }
      break;
    case CANTSYN_FUP_NO_CRC:
    case CANTSYN_FUP_WITH_CRC:
      CanTSyn_HandleMsgFup(domain, pduInfoPtr->SduDataPtr, pduInfoPtr->SduLength);
      break;
    default:
      ASLOG(CANTSYNE,
            ("[%d] invalid message type 0x%02x\n", (int)rxPduId, pduInfoPtr->SduDataPtr[0]));
      break;
    }
  }
}

void CanTSyn_TxConfirmation(PduIdType txPduId, Std_ReturnType result) {
  Std_ReturnType ret;
  const CanTSyn_GlobalTimeDomainType *domain = NULL;
  CanTSyn_MasterContextType *context = NULL;
  const CanTSyn_GlobalTimeMasterType *Master = NULL;
  boolean syncPending = FALSE;

  DET_VALIDATE(txPduId < CANTSYN_CONFIG->NumOfGlobalTimeDomains, 0x40, CANTSYN_E_INVALID_PDUID,
               return);

  domain = &CANTSYN_CONFIG->GlobalTimeDomains[txPduId];
  DET_VALIDATE(CANTSYN_MASTER == domain->DomainType, 0x40, CANTSYN_E_INVALID_PDUID, return);

  context = domain->U.M.Context;
  Master = domain->U.M.Master;
  syncPending = CanTSyn_IsSyncConfirmation(context->State);
  if (CANTSYN_MASTER_TIMEOUT == context->State) {
    /* @SWS_CanTSyn_00033: E_OK or E_NOT_OK ends the wait; no FUP, restart once due */
    context->State = CANTSYN_MASTER_IDLE;
    context->CyclicMsgResumeCounter = 0u;
  } else if ((TRUE == syncPending) || (CANTSYN_MASTER_FUPED == context->State)) {
    if (E_OK == result) {
      if (CANTSYN_MASTER_FUPED == context->State) {
        context->State = CANTSYN_MASTER_IDLE;
      } else {
        if (CANTSYN_MASTER_SYNCED_IMMEDIATE == context->State) {
          /* @SWS_CanTSyn_00120: start the hold-off only after a successful
           * immediate SYNC transmission, not when the request was made */
          if (Master->CyclicMsgResumeTime > 0u) {
            context->CyclicMsgResumeCounter = Master->CyclicMsgResumeTime;
          }
        }
        ret = StbM_GetCurrentVirtualLocalTime(domain->SynchronizedTimeBaseRef, &context->T1r);
        if (E_OK == ret) {
          context->State = CANTSYN_MASTER_FUP;
        } else {
          context->State = CANTSYN_MASTER_IDLE;
        }
      }

      /* @SWS_CanTSyn_00124: reload debounce after a successful confirmation */
      if (Master->GlobalTimeDebounceTime > 0u) {
        context->DebounceCounter = Master->GlobalTimeDebounceTime;
      }
    } else if (E_NOT_OK == result) {
      /* @SWS_CanTSyn_00027: failed transmission restarts with a new SYNC */
      context->State = CANTSYN_MASTER_IDLE;
      if (TRUE == syncPending) {
        context->CyclicMsgResumeCounter = 0u;
      }
    } else {
      /* unexpected confirmation result: keep the current state */
      ASLOG(CANTSYNE, ("unexpected TX confirmation result %d\n", (int)result));
    }
  } else {
    /* no pending confirmation */
  }
}

void CanTSyn_MainFunction(void) {
  int i;
  const CanTSyn_GlobalTimeDomainType *domain;

  s_SyncTxCounter = 0u; /* @SWS_CanTSyn_00229 */
  for (i = 0; i < CANTSYN_CONFIG->NumOfGlobalTimeDomains; i++) {
    domain = &CANTSYN_CONFIG->GlobalTimeDomains[i];
    if (CANTSYN_MASTER == domain->DomainType) {
      CanTSyn_MainMaster(domain);
    } else {
      CanTSyn_MainSlave(domain);
    }
  }
}

void CanTSyn_GetVersionInfo(Std_VersionInfoType *versionInfo) {
  DET_VALIDATE(NULL != versionInfo, 0x02, CANTSYN_E_NULL_POINTER, return);

  versionInfo->VendorId = STD_VENDOR_ID_AS;
  versionInfo->ModuleId = MODULE_ID_CANTSYN;
  versionInfo->SwMajorVersion = 4;
  versionInfo->SwMinorVersion = 1;
  versionInfo->SwPatchVersion = 1;
}

/** @brief release notes
 * - 4.0.1: Avoid to use uint64 to calculate time difference in CanTSyn_CalcGlobalTimestamp
 * - 4.1.0: Align the master state machine with R23-11: track immediate SYNC until
 *   confirmation, suspend transmission via state, route TX mode by controller
 *   id, and handle confirmation timeout and debounce per spec.
 * - 4.1.1: Gate SYNC requests by the per-cycle limit, replace a deferred SYNC
 *   request with the newest one, defer a request until the active SYNC/FUP
 *   sequence completes, discard SYNC during FUP timeout and apply the Time
 *   Slave RX debounce window.
 */
