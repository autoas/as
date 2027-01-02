/**
 * SSAS - Simple Smart Automotive Software
 *
 * Unit test for AUTOSAR CanTSyn, derived from
 * AUTOSAR_CP_SWS_TimeSyncOverCAN.pdf (R23-11):
 *   - master SYNC/FUP state machine, debouncing and TX confirmation: 7.4.1, 7.4.4
 *   - slave SYNC/FUP validation and time calculation: 7.5.1, 7.5.3
 *   - sequence counter validation: 7.5.3.4
 *   - callbacks and API behavior: 8.3 - 8.5
 *
 * The test drives only public CanTSyn APIs and lower-layer callbacks. State and
 * timer behavior is inferred from captured CanIf/StbM calls; no CanTSyn context
 * member is accessed. Every TEST_F has a "Spec:" comment naming the requirement.
 *
 * CANTSYN_TEST_CALL_LOG=1 prints captured calls with two-space indentation.
 * ASLOG() is runtime-gated, so the suite runs twice (log level 0 and 4) unless
 * a gtest_repeat or gtest_filter argument is supplied by the caller.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "CanIf.h"
#include "CanTSyn.h"
#include "ComStack_Types.h"
#include "Crc.h"
#include "Modules.h"
#include "Std_Debug.h"
#include "Std_Timer.h"
#include "Std_Types.h"
#include "StbM.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define MASTER0 0u
#define SLAVE_IGNORED 1u
#define SLAVE_VALIDATED 2u
#define SLAVE_NOT_VALIDATED 3u
#define SLAVE_OPTIONAL 4u
#define SLAVE_EXTENDED 5u
#define MASTER_EXTENDED 6u
#define MASTER_LIMITED 7u
#define SLAVE_NO_JUMP_CHECK 8u
#define SLAVE_HYSTERESIS 9u
#define MASTER_RESUME 10u
#define SLAVE_DEBOUNCE 11u

#define TB_MASTER0 0u
#define TB_IGNORED 1u
#define TB_VALIDATED 2u
#define TB_NOT_VALIDATED 3u
#define TB_OPTIONAL 4u
#define TB_EXTENDED 5u
#define TB_MASTER_EXTENDED 6u
#define TB_MASTER_LIMITED 7u
#define TB_NO_JUMP_CHECK 8u
#define TB_HYSTERESIS 9u
#define TB_MASTER_RESUME 10u
#define TB_DEBOUNCE 11u

#define NS_PER_SECOND 1000000000ull
#define DOMAIN_ID_IGNORED 1u
#define DOMAIN_ID_VALIDATED 2u
#define DOMAIN_ID_NOT_VALIDATED 3u
#define DOMAIN_ID_OPTIONAL 4u
#define DOMAIN_ID_EXTENDED 5u
#define DOMAIN_ID_NO_JUMP_CHECK 8u
#define DOMAIN_ID_HYSTERESIS 9u
#define DOMAIN_ID_DEBOUNCE 11u

#define TX_PDU_MASTER0 0u
#define TX_PDU_MASTER_EXTENDED 6u
#define TX_PDU_MASTER_LIMITED 7u
#define TX_PDU_MASTER_RESUME 10u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern "C" const CanTSyn_ConfigType CanTSyn_Config;
/* ================================ [ DATAS     ] ============================================== */
static StbM_TimeTupleType s_Tuple[12];
static StbM_UserDataType s_UserData[12];
static uint8_t s_UpdateCounter[12];
static Std_ReturnType s_GetTimeResult[12];
static Std_ReturnType s_GetTxTimeResult[12];
static Std_ReturnType s_GetVltResult[12];

static Std_ReturnType s_TransmitResult;
static Std_ReturnType s_BusSetResult;
static unsigned int s_TxCalls[12];
static uint8_t s_TxData[12][16];
static uint8_t s_TxLength[12];

static unsigned int s_BusSetCalls;
static StbM_TimeStampType s_LastGlobalTime;
static StbM_UserDataType s_LastUserData;
static StbM_MeasurementType s_LastMeasure;

/* ================================ [ LOCALS    ] ============================================== */
static bool CallLogEnabled(void) {
  static int enabled = -1;
  const char *env = NULL;
  int value = 0;

  if (-1 == enabled) {
    env = getenv("CANTSYN_TEST_CALL_LOG");
    if (NULL != env) {
      value = atoi(env);
    }
    if (0 == value) {
      enabled = 0;
    } else {
      enabled = 1;
    }
  }
  return (1 == enabled);
}

static void LogCall(const char *fmt, const char *detail) {
  if (true == CallLogEnabled()) {
    printf("  [CALL] ");
    printf(fmt, detail);
    printf("\n    decoded: %s\n", detail);
  }
}

static void ClearTxCalls(void) {
  unsigned int i;

  for (i = 0u; i < 12u; i++) {
    s_TxCalls[i] = 0u;
    s_TxLength[i] = 0u;
    memset(&s_TxData[i][0], 0, sizeof(s_TxData[i]));
  }
}

static void ResetStubs(void) {
  unsigned int i;

  for (i = 0u; i < 12u; i++) {
    memset(&s_Tuple[i], 0, sizeof(s_Tuple[i]));
    memset(&s_UserData[i], 0, sizeof(s_UserData[i]));
    s_UpdateCounter[i] = 0u;
    s_GetTimeResult[i] = E_OK;
    s_GetTxTimeResult[i] = E_OK;
    s_GetVltResult[i] = E_OK;
  }
  s_Tuple[TB_MASTER0].timeBaseStatus = STBM_STATUS_GLOBAL_TIME_BASE;
  s_Tuple[TB_MASTER_EXTENDED].timeBaseStatus = STBM_STATUS_GLOBAL_TIME_BASE;
  s_Tuple[TB_MASTER_LIMITED].timeBaseStatus = STBM_STATUS_GLOBAL_TIME_BASE;
  s_Tuple[TB_MASTER_RESUME].timeBaseStatus = STBM_STATUS_GLOBAL_TIME_BASE;
  s_Tuple[TB_MASTER0].globalTime.seconds = 0x01020304u;
  s_Tuple[TB_MASTER0].globalTime.nanoseconds = 0x10000000u;
  s_UserData[TB_MASTER_EXTENDED].userDataLength = 3u;
  s_UserData[TB_MASTER_EXTENDED].userByte0 = 0xA1u;
  s_UserData[TB_MASTER_EXTENDED].userByte1 = 0xB2u;
  s_UserData[TB_MASTER_EXTENDED].userByte2 = 0xC3u;

  s_TransmitResult = E_OK;
  s_BusSetResult = E_OK;
  s_BusSetCalls = 0u;
  memset(&s_LastGlobalTime, 0, sizeof(s_LastGlobalTime));
  memset(&s_LastUserData, 0, sizeof(s_LastUserData));
  memset(&s_LastMeasure, 0, sizeof(s_LastMeasure));
  ClearTxCalls();
}

static void SetVlt(uint8_t timeBase, uint64_t nanoseconds) {
  s_Tuple[timeBase].virtualLocalTime.nanosecondsHi = (uint32_t)(nanoseconds >> 32);
  s_Tuple[timeBase].virtualLocalTime.nanosecondsLo = (uint32_t)(nanoseconds & 0xFFFFFFFFull);
}

static uint8_t ExpectedCrc(const uint8_t *data, uint8_t length, uint8_t dataId) {
  uint8_t crc;

  crc = Crc_CalculateCRC8H2F(&data[2], (uint32_t)(length - 2u), 0xFFu, TRUE);
  crc = Crc_CalculateCRC8H2F(&dataId, 1u, crc, FALSE);

  return crc;
}

static void MakeSync(uint8_t *data, uint8_t domainId, uint8_t sc, bool crcSecured, uint32_t seconds,
                     uint8_t userByte1, uint8_t userByte0) {
  data[0] = crcSecured ? 0x20u : 0x10u;
  data[2] = (uint8_t)((domainId << 4) + sc);
  data[4] = (uint8_t)((seconds >> 24) & 0xFFu);
  data[5] = (uint8_t)((seconds >> 16) & 0xFFu);
  data[6] = (uint8_t)((seconds >> 8) & 0xFFu);
  data[7] = (uint8_t)(seconds & 0xFFu);
  if (true == crcSecured) {
    data[3] = 0u;
    data[1] = ExpectedCrc(data, 8u, sc);
  } else {
    data[1] = userByte1;
    data[3] = userByte0;
  }
}

static void MakeFup(uint8_t *data, uint8_t domainId, uint8_t sc, bool crcSecured, uint8_t ovs,
                    bool sgw, uint32_t t4r, uint8_t userByte2) {
  data[0] = crcSecured ? 0x28u : 0x18u;
  data[2] = (uint8_t)((domainId << 4) + sc);
  if (true == sgw) {
    data[3] = (uint8_t)(0x04u + ovs);
  } else {
    data[3] = ovs;
  }
  data[4] = (uint8_t)((t4r >> 24) & 0xFFu);
  data[5] = (uint8_t)((t4r >> 16) & 0xFFu);
  data[6] = (uint8_t)((t4r >> 8) & 0xFFu);
  data[7] = (uint8_t)(t4r & 0xFFu);
  if (true == crcSecured) {
    data[1] = ExpectedCrc(data, 8u, (uint8_t)(16u + sc));
  } else {
    data[1] = userByte2;
  }
}

static void ReceiveFrame(uint8_t rxPduId, const uint8_t *data, uint8_t length) {
  PduInfoType info = {(uint8_t *)data, NULL, length};

  CanTSyn_RxIndication(rxPduId, &info);
}

static void Advance(unsigned int cycles) {
  unsigned int i;

  for (i = 0u; i < cycles; i++) {
    CanTSyn_MainFunction();
  }
}

static void TriggerImmediate(uint8_t timeBase) {
  s_UpdateCounter[timeBase]++;
  CanTSyn_MainFunction();
}

static void ExpectTxFrame(PduIdType pduId, unsigned int expectedCalls, const uint8_t *expected,
                          uint8_t expectedLength) {
  char detail[96];

  EXPECT_EQ(expectedCalls, s_TxCalls[pduId]);
  if ((expectedCalls > 0u) && (NULL != expected)) {
    EXPECT_EQ(expectedLength, s_TxLength[pduId]);
    EXPECT_EQ(0, memcmp(expected, &s_TxData[pduId][0], expectedLength));
  }
  snprintf(detail, sizeof(detail), "txPdu=%u calls=%u len=%u data=%02X%02X%02X%02X%02X%02X%02X%02X",
           (unsigned int)pduId, s_TxCalls[pduId], s_TxLength[pduId], s_TxData[pduId][0],
           s_TxData[pduId][1], s_TxData[pduId][2], s_TxData[pduId][3], s_TxData[pduId][4],
           s_TxData[pduId][5], s_TxData[pduId][6], s_TxData[pduId][7]);
  LogCall("%s", detail);
}

extern "C" std_time_t Std_GetTime(void) {
  return 0;
}

extern "C" Std_ReturnType CanIf_Transmit(PduIdType txPduId, const PduInfoType *pduInfo) {
  char detail[96];
  uint8_t i;

  s_TxCalls[txPduId]++;
  s_TxLength[txPduId] = pduInfo->SduLength;
  for (i = 0u; i < pduInfo->SduLength; i++) {
    s_TxData[txPduId][i] = pduInfo->SduDataPtr[i];
  }
  snprintf(detail, sizeof(detail), "CanIf_Transmit id=%u len=%u ret=%s", (unsigned int)txPduId,
           (unsigned int)pduInfo->SduLength, (E_OK == s_TransmitResult) ? "E_OK" : "E_NOT_OK");
  LogCall("%s", detail);

  return s_TransmitResult;
}

extern "C" Std_ReturnType StbM_GetCurrentTime(StbM_SynchronizedTimeBaseType timeBaseId,
                                              StbM_TimeTupleType *timeTuple,
                                              StbM_UserDataType *userData) {
  char detail[96];
  Std_ReturnType result;

  if (NULL != userData) {
    result = s_GetTxTimeResult[timeBaseId];
  } else {
    result = s_GetTimeResult[timeBaseId];
  }
  if (E_OK == result) {
    *timeTuple = s_Tuple[timeBaseId];
    if (NULL != userData) {
      *userData = s_UserData[timeBaseId];
    }
  }
  snprintf(detail, sizeof(detail), "StbM_GetCurrentTime tb=%u ret=%s", (unsigned int)timeBaseId,
           (E_OK == result) ? "E_OK" : "E_NOT_OK");
  LogCall("%s", detail);

  return result;
}

extern "C" Std_ReturnType StbM_GetCurrentVirtualLocalTime(StbM_SynchronizedTimeBaseType timeBaseId,
                                                          StbM_VirtualLocalTimeType *localTimePtr) {
  char detail[96];

  if (E_OK == s_GetVltResult[timeBaseId]) {
    *localTimePtr = s_Tuple[timeBaseId].virtualLocalTime;
  }
  snprintf(detail, sizeof(detail), "StbM_GetVirtualTime tb=%u ret=%s", (unsigned int)timeBaseId,
           (E_OK == s_GetVltResult[timeBaseId]) ? "E_OK" : "E_NOT_OK");
  LogCall("%s", detail);

  return s_GetVltResult[timeBaseId];
}

extern "C" uint8_t StbM_GetTimeBaseUpdateCounter(StbM_SynchronizedTimeBaseType timeBaseId) {
  return s_UpdateCounter[timeBaseId];
}

extern "C" Std_ReturnType StbM_BusSetGlobalTime(StbM_SynchronizedTimeBaseType timeBaseId,
                                                const StbM_TimeStampType *globalTimePtr,
                                                const StbM_UserDataType *userDataPtr,
                                                const StbM_MeasurementType *measureDataPtr,
                                                const StbM_VirtualLocalTimeType *localTimePtr) {
  char detail[96];

  s_BusSetCalls++;
  s_LastGlobalTime = *globalTimePtr;
  if (NULL != userDataPtr) {
    s_LastUserData = *userDataPtr;
  }
  if (NULL != measureDataPtr) {
    s_LastMeasure = *measureDataPtr;
  }
  snprintf(detail, sizeof(detail), "StbM_BusSetGlobalTime tb=%u sec=%u nsec=%u",
           (unsigned int)timeBaseId, (unsigned int)globalTimePtr->seconds,
           (unsigned int)globalTimePtr->nanoseconds);
  LogCall("%s", detail);
  (void)localTimePtr;

  return s_BusSetResult;
}

class CanTSynTest : public ::testing::Test {
protected:
  void SetUp() override {
    ResetStubs();
    CanTSyn_Init(&CanTSyn_Config);
    ClearTxCalls();
  }
};
/* ================================ [ TESTS     ] ============================================== */
// Spec: SWS_CanTSyn_00094, SWS_CanTSyn_00089 (version info; DET path for NULL config).
// DET reporting itself is provided by the Det library; the test only checks that
// the invalid calls return without side effects.
TEST_F(CanTSynTest, VersionInfoAndInvalidInitArgument) {
  Std_VersionInfoType info;

  memset(&info, 0, sizeof(info));
  CanTSyn_GetVersionInfo(&info);
  EXPECT_EQ(STD_VENDOR_ID_AS, info.VendorId);
  EXPECT_EQ(MODULE_ID_CANTSYN, info.ModuleId);
  EXPECT_EQ(4u, info.SwMajorVersion);
  EXPECT_EQ(1u, info.SwMinorVersion);
  EXPECT_EQ(1u, info.SwPatchVersion);

  CanTSyn_GetVersionInfo(NULL);
  CanTSyn_Init(NULL);
  EXPECT_EQ(0u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00043, SWS_CanTSyn_00044, SWS_CanTSyn_00134 (TX mode).
// Invalid CtrlIdx/Mode exercise the DET path; the observable requirement is that
// no transmission is requested while TX is OFF and that TX_ON restores requests.
TEST_F(CanTSynTest, TransmissionModeSuppressesAndResumesTx) {
  CanTSyn_SetTransmissionMode(0u, 0x55u);         /* invalid mode */
  CanTSyn_SetTransmissionMode(4u, CANTSYN_TX_ON); /* mapped to no master domain */
  CanTSyn_SetTransmissionMode(5u, CANTSYN_TX_ON); /* invalid controller */

  CanTSyn_SetTransmissionMode(0u, CANTSYN_TX_OFF);
  TriggerImmediate(TB_MASTER0);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);

  CanTSyn_SetTransmissionMode(0u, CANTSYN_TX_ON);
  CanTSyn_SetTransmissionMode(0u, CANTSYN_TX_ON); /* redundant TX_ON keeps the state */
  TriggerImmediate(TB_MASTER0);
  ExpectTxFrame(TX_PDU_MASTER0, 1u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00043, SWS_CanTSyn_00044, SWS_CanTSyn_00124, SWS_CanTSyn_00125.
// TX_OFF moves the master to SUSPEND: all master timers freeze and no TX is
// emitted; TX_ON restores IDLE with those timers preserved.
TEST_F(CanTSynTest, SuspendFreezesMasterTimersAndResumeRestoresTransmission) {
  TriggerImmediate(TB_MASTER0);
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK); /* FUP pending, debounce reloaded */
  ClearTxCalls();

  CanTSyn_SetTransmissionMode(0u, CANTSYN_TX_OFF);
  Advance(10u); /* debounce must stay frozen while TX is stopped */
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);

  CanTSyn_SetTransmissionMode(0u, CANTSYN_TX_ON);
  TriggerImmediate(TB_MASTER0); /* the still-active debounce defers this SYNC */
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);

  Advance(2u); /* debounce reaches 0 after resume */
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
}

// Spec: SWS_CanTSyn_00043, SWS_CanTSyn_00044 (TX mode is per CAN controller).
// The ControllerId -> domain map routes TX mode to the matching master only.
TEST_F(CanTSynTest, TransmissionModeUsesControllerDomainMap) {
  CanTSyn_SetTransmissionMode(1u, CANTSYN_TX_OFF); /* master on controller 1 */
  TriggerImmediate(TB_MASTER_EXTENDED);
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 0u, NULL, 0u);

  TriggerImmediate(TB_MASTER0); /* controller 0 is unaffected */
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);

  CanTSyn_SetTransmissionMode(1u, CANTSYN_TX_ON);
  TriggerImmediate(TB_MASTER_EXTENDED);
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER_EXTENDED]);
}

// Spec: SWS_CanTSyn_00089, SWS_CanTSyn_00097, SWS_CanTSyn_00100 (callback DET paths).
// DET reporting is owned by the Det library; this test checks that invalid
// callback arguments cannot produce a time update or a transmit request.
TEST_F(CanTSynTest, CallbacksRejectInvalidArguments) {
  uint8_t data[8] = {0u};
  PduInfoType info = {data, NULL, 8u};

  CanTSyn_RxIndication(MASTER0, &info);
  CanTSyn_RxIndication(99u, &info);
  CanTSyn_RxIndication(SLAVE_IGNORED, NULL);
  info.SduDataPtr = NULL;
  CanTSyn_RxIndication(SLAVE_IGNORED, &info);
  CanTSyn_TxConfirmation(99u, E_OK);
  CanTSyn_TxConfirmation(SLAVE_IGNORED, E_OK);

  EXPECT_EQ(0u, s_BusSetCalls);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00028, SWS_CanTSyn_00031, SWS_CanTSyn_00048, SWS_CanTSyn_00054.
TEST_F(CanTSynTest, CyclicSyncUsesStbMTupleAndDataIdCrc) {
  uint8_t expected[8];

  Advance(3u);

  memset(expected, 0, sizeof(expected));
  expected[0] = 0x20u;
  expected[4] = 0x01u;
  expected[5] = 0x02u;
  expected[6] = 0x03u;
  expected[7] = 0x04u;
  expected[1] = ExpectedCrc(expected, 8u, 0u); /* SC 0 -> SyncDataIdList[0] */
  ExpectTxFrame(TX_PDU_MASTER0, 1u, expected, 8u);
}

// Spec: SWS_CanTSyn_00117, SWS_CanTSyn_00118, SWS_CanTSyn_00048, SWS_CanTSyn_00125.
TEST_F(CanTSynTest, ImmediateSyncIsDeferredByDebounce) {
  TriggerImmediate(TB_MASTER0);
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);

  ClearTxCalls();
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);
  Advance(2u); /* debounce reaches 0, the pending FUP is sent */
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);

  ClearTxCalls();
  TriggerImmediate(TB_MASTER0); /* debounce is active after the FUP confirmation */
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);

  Advance(2u); /* debounce reaches 0, the deferred SYNC is sent */
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
  EXPECT_EQ(1u, s_TxData[TX_PDU_MASTER0][2] & 0x0Fu);
}

// Spec: SWS_CanTSyn_00233 (a SYNC requested during a pending FUP is deferred, not lost).
TEST_F(CanTSynTest, ImmediateSyncDuringPendingFupIsDeferredUntilSequenceCompletes) {
  TriggerImmediate(TB_MASTER_EXTENDED);
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_EXTENDED]);
  ClearTxCalls();
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);

  TriggerImmediate(TB_MASTER_EXTENDED); /* update counter changes while FUP is pending */
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_EXTENDED]);
  EXPECT_EQ(0x18u, s_TxData[TX_PDU_MASTER_EXTENDED][0]); /* FUP, not a new SYNC */
  ClearTxCalls();
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);

  Advance(1u); /* the deferred immediate SYNC is sent after the sequence completes */
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 1u, NULL, 0u);
  EXPECT_EQ((uint8_t)((6u << 4) | 1u), s_TxData[TX_PDU_MASTER_EXTENDED][2]);
}

// Spec: SWS_CanTSyn_00027 (failed SYNC confirmation resets the sequence).
TEST_F(CanTSynTest, FailedSyncConfirmationSuppressesFup) {
  TriggerImmediate(TB_MASTER0);
  ClearTxCalls();
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_NOT_OK);

  Advance(1u);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00033 (wait for late E_OK confirmation, send no FUP, then restart).
TEST_F(CanTSynTest, TxTimeoutWaitsForLateOkConfirmationBeforeRestart) {
  TriggerImmediate(TB_MASTER0);
  Advance(3u); /* confirmation timeout expires */

  ClearTxCalls();
  Advance(1u); /* TIMEOUT waits: no FUP and no new SYNC */
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);

  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);
  ClearTxCalls();
  Advance(1u); /* trigger is due again: start a new SYNC from IDLE */
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
}

// Spec: SWS_CanTSyn_00033 (a late E_NOT_OK confirmation also ends the wait).
TEST_F(CanTSynTest, TxTimeoutWaitsForLateNotOkConfirmationBeforeRestart) {
  TriggerImmediate(TB_MASTER0);
  Advance(3u); /* confirmation timeout expires */

  ClearTxCalls();
  Advance(1u); /* TIMEOUT waits: no FUP and no new SYNC */
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);

  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_NOT_OK);
  ClearTxCalls();
  Advance(1u); /* trigger is due again: start a new SYNC from IDLE */
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
}

// Spec: SWS_CanTSyn_00150, SWS_CanTSyn_00027 (VLT capture failure resets sequence).
TEST_F(CanTSynTest, VltFailureInConfirmationSuppressesFup) {
  TriggerImmediate(TB_MASTER0);
  ClearTxCalls();
  s_GetVltResult[TB_MASTER0] = E_NOT_OK;
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);

  Advance(1u);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00026, SWS_CanTSyn_00151, SWS_CanTSyn_00030, SWS_CanTSyn_00047.
TEST_F(CanTSynTest, SuccessfulSyncConfirmationSendsFupWithOvsAndSgw) {
  uint8_t expected[8];
  uint64_t t1r;
  uint32_t t4r;

  s_Tuple[TB_MASTER0].timeBaseStatus |= STBM_STATUS_SYNC_TO_GATEWAY;
  TriggerImmediate(TB_MASTER0);
  t1r = NS_PER_SECOND + 0x12345678ull;
  SetVlt(TB_MASTER0, t1r);
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);
  ClearTxCalls();
  Advance(2u); /* @SWS_CanTSyn_00124: debounce also separates SYNC and FUP */

  t4r = (uint32_t)((t1r + s_Tuple[TB_MASTER0].globalTime.nanoseconds) % NS_PER_SECOND);
  memset(expected, 0, sizeof(expected));
  expected[0] = 0x28u;
  expected[2] = 0x00u; /* SC of the preceding SYNC */
  expected[3] = 0x05u; /* SGW bit + OVS 1 */
  expected[4] = (uint8_t)((t4r >> 24) & 0xFFu);
  expected[5] = (uint8_t)((t4r >> 16) & 0xFFu);
  expected[6] = (uint8_t)((t4r >> 8) & 0xFFu);
  expected[7] = (uint8_t)(t4r & 0xFFu);
  expected[1] = ExpectedCrc(expected, 8u, 16u); /* FupDataIdList[0] */
  ExpectTxFrame(TX_PDU_MASTER0, 1u, expected, 8u);

  ClearTxCalls();
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);
  Advance(1u);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00047, SWS_CanTSyn_00154, SWS_CanTSyn_00086 (FUP OVS range
// is limited to two bits and SyncTimeNSec to the StbM nanoseconds range).
TEST_F(CanTSynTest, FupOverflowResetsState) {
  TriggerImmediate(TB_MASTER0);
  SetVlt(TB_MASTER0, 10ull * NS_PER_SECOND);
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);
  ClearTxCalls();

  Advance(1u);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00010, SWS_CanTSyn_00015, SWS_CanTSyn_00011 - 00014.
TEST_F(CanTSynTest, ExtendedMasterFrameUses16BytesAndUserData) {
  uint8_t expected[16];

  TriggerImmediate(TB_MASTER_EXTENDED);

  memset(expected, 0, sizeof(expected));
  expected[0] = 0x10u;
  expected[1] = 0xB2u;
  expected[2] = 0x60u;
  expected[3] = 0xA1u;
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 1u, expected, 16u);
}

// Spec: SWS_CanTSyn_00228 - SWS_CanTSyn_00230 (sync transmissions per cycle).
TEST_F(CanTSynTest, SyncTransmissionsPerCycleLimitIsEnforced) {
  s_UpdateCounter[TB_MASTER_LIMITED] = 1u;
  TriggerImmediate(TB_MASTER0);

  ExpectTxFrame(TX_PDU_MASTER0, 1u, NULL, 0u);
  ExpectTxFrame(TX_PDU_MASTER_LIMITED, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00057 - SWS_CanTSyn_00064, SWS_CanTSyn_00086, SWS_CanTSyn_00115,
// SWS_CanTSyn_00133.
TEST_F(CanTSynTest, CrcIgnoredAcceptsSyncFupPair) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 5u, false, 0x11223344u, 0xAAu, 0xBBu);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeFup(data, DOMAIN_ID_IGNORED, 5u, false, 2u, true, 0x33445566u, 0xCCu);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(0x11223346u, s_LastGlobalTime.seconds);
  EXPECT_EQ(0x33445566u, s_LastGlobalTime.nanoseconds);
  EXPECT_EQ(STBM_STATUS_SYNC_TO_GATEWAY, s_LastGlobalTime.timeBaseStatus);
  EXPECT_EQ(3u, s_LastUserData.userDataLength);
  EXPECT_EQ(0xBBu, s_LastUserData.userByte0);
  EXPECT_EQ(0xAAu, s_LastUserData.userByte1);
  EXPECT_EQ(0xCCu, s_LastUserData.userByte2);
  EXPECT_EQ(0u, s_LastMeasure.pathDelay);
}

// Spec: SWS_CanTSyn_00059, SWS_CanTSyn_00062 (CRC_IGNORED accepts protected frames).
TEST_F(CanTSynTest, CrcIgnoredAcceptsCrcProtectedPair) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 3u, true, 0x22223333u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 3u, true, 0u, false, 0x22334455u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(0x22223333u, s_LastGlobalTime.seconds);
  EXPECT_EQ(0x22334455u, s_LastGlobalTime.nanoseconds);
}

// Spec: SWS_CanTSyn_00057, SWS_CanTSyn_00060 (CRC_VALIDATED).
TEST_F(CanTSynTest, CrcValidatedRejectsBadCrcAndAcceptsGoodPair) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_VALIDATED, 2u, true, 0u, 0u, 0u);
  data[1] ^= 0xFFu;
  ReceiveFrame(SLAVE_VALIDATED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_VALIDATED, 2u, false, 0u, 0u, 0u);
  ReceiveFrame(SLAVE_VALIDATED, data, 8u);
  MakeSync(data, DOMAIN_ID_VALIDATED, 2u, true, 0u, 0u, 0u);
  ReceiveFrame(SLAVE_VALIDATED, data, 8u);

  MakeFup(data, DOMAIN_ID_VALIDATED, 2u, true, 0u, false, 0u, 0u);
  data[1] ^= 0xFFu;
  ReceiveFrame(SLAVE_VALIDATED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeFup(data, DOMAIN_ID_VALIDATED, 2u, true, 0u, false, 0x12345678u, 0u);
  ReceiveFrame(SLAVE_VALIDATED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(0x12345678u, s_LastGlobalTime.nanoseconds);
}

// Spec: SWS_CanTSyn_00058, SWS_CanTSyn_00061 (CRC_NOT_VALIDATED).
TEST_F(CanTSynTest, CrcNotValidatedRejectsProtectedFrames) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_NOT_VALIDATED, 1u, true, 0u, 0u, 0u);
  ReceiveFrame(SLAVE_NOT_VALIDATED, data, 8u);

  MakeSync(data, DOMAIN_ID_NOT_VALIDATED, 1u, false, 0u, 0u, 0u);
  ReceiveFrame(SLAVE_NOT_VALIDATED, data, 8u);
  MakeFup(data, DOMAIN_ID_NOT_VALIDATED, 1u, true, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_NOT_VALIDATED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeFup(data, DOMAIN_ID_NOT_VALIDATED, 1u, false, 0u, false, 0x11111111u, 0u);
  ReceiveFrame(SLAVE_NOT_VALIDATED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(0x11111111u, s_LastGlobalTime.nanoseconds);
}

// Spec: SWS_CanTSyn_00109, SWS_CanTSyn_00110 (CRC_OPTIONAL).
TEST_F(CanTSynTest, CrcOptionalAcceptsBothAndRejectsBadCrc) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_OPTIONAL, 4u, false, 0u, 0u, 0u);
  ReceiveFrame(SLAVE_OPTIONAL, data, 8u);
  MakeFup(data, DOMAIN_ID_OPTIONAL, 4u, false, 0u, false, 0x22222222u, 0u);
  ReceiveFrame(SLAVE_OPTIONAL, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_OPTIONAL, 5u, true, 0u, 0u, 0u);
  data[1] ^= 0xFFu;
  ReceiveFrame(SLAVE_OPTIONAL, data, 8u);
  EXPECT_EQ(1u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_OPTIONAL, 5u, true, 0u, 0u, 0u);
  ReceiveFrame(SLAVE_OPTIONAL, data, 8u);
  MakeFup(data, DOMAIN_ID_OPTIONAL, 5u, true, 0u, false, 0x33333333u, 0u);
  ReceiveFrame(SLAVE_OPTIONAL, data, 8u);
  ASSERT_EQ(2u, s_BusSetCalls);
  EXPECT_EQ(0x33333333u, s_LastGlobalTime.nanoseconds);
}

// Spec: SWS_CanTSyn_00076, SWS_CanTSyn_00086 (FUP validation).
TEST_F(CanTSynTest, InvalidFupFieldsAreDiscarded) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 5u, false, 0x1000u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  MakeFup(data, DOMAIN_ID_IGNORED, 6u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeFup(data, 2u, 5u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeFup(data, DOMAIN_ID_IGNORED, 5u, false, 0u, false, (uint32_t)NS_PER_SECOND, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeFup(data, DOMAIN_ID_IGNORED, 5u, false, 0u, false, 0x04444444u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00221, SWS_CanTSyn_00223 (first SC and jump width).
TEST_F(CanTSynTest, FirstSequenceCounterIsAcceptedThenJumpWidthIsChecked) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 15u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 15u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_IGNORED, 0u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 0u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  ASSERT_EQ(2u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_IGNORED, 5u, false, 3u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 5u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(2u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00222 (SC check disabled when jump width is 0).
TEST_F(CanTSynTest, ZeroJumpWidthDisablesSequenceCounterCheck) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_NO_JUMP_CHECK, 2u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_NO_JUMP_CHECK, data, 8u);
  MakeFup(data, DOMAIN_ID_NO_JUMP_CHECK, 2u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_NO_JUMP_CHECK, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_NO_JUMP_CHECK, 9u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_NO_JUMP_CHECK, data, 8u);
  MakeFup(data, DOMAIN_ID_NO_JUMP_CHECK, 9u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_NO_JUMP_CHECK, data, 8u);
  ASSERT_EQ(2u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00224 - SWS_CanTSyn_00227 (timeout hysteresis).
TEST_F(CanTSynTest, TimeoutSequenceCounterHysteresisIsApplied) {
  uint8_t data[8];

  s_Tuple[TB_HYSTERESIS].timeBaseStatus = STBM_STATUS_TIMEOUT;

  MakeSync(data, DOMAIN_ID_HYSTERESIS, 1u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);

  /* first non-stuck SC in timeout: accepted even if the jump exceeds the width */
  MakeSync(data, DOMAIN_ID_HYSTERESIS, 5u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 5u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  ASSERT_EQ(2u, s_BusSetCalls);

  /* stuck SC during timeout is invalid */
  MakeSync(data, DOMAIN_ID_HYSTERESIS, 5u, false, 3u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 5u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  EXPECT_EQ(2u, s_BusSetCalls);

  /* first valid jump after that only reaches hysteresis count 1 */
  MakeSync(data, DOMAIN_ID_HYSTERESIS, 7u, false, 4u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 7u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  EXPECT_EQ(2u, s_BusSetCalls);

  /* second consecutive valid jump exceeds hysteresis and is accepted;
   * the delta is still measured against the last accepted SC (5). */
  MakeSync(data, DOMAIN_ID_HYSTERESIS, 8u, false, 5u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 8u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  ASSERT_EQ(3u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00063, SWS_CanTSyn_00182 (timeout resets the sequence).
TEST_F(CanTSynTest, NewSyncAfterFollowUpTimeoutRestartsSequence) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 0u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  Advance(2u);

  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(2u, s_LastGlobalTime.seconds);
}

// Spec: SWS_CanTSyn_00010, SWS_CanTSyn_00086 (extended RX length).
TEST_F(CanTSynTest, ExtendedSlaveRequires16ByteFrames) {
  uint8_t data[16];

  memset(data, 0, sizeof(data));
  MakeSync(data, DOMAIN_ID_EXTENDED, 2u, false, 0x88u, 0u, 0u);
  ReceiveFrame(SLAVE_EXTENDED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_EXTENDED, 2u, false, 0x88u, 0u, 0u);
  ReceiveFrame(SLAVE_EXTENDED, data, 16u);
  MakeFup(data, DOMAIN_ID_EXTENDED, 2u, false, 0u, false, 0x99u, 0u);
  ReceiveFrame(SLAVE_EXTENDED, data, 16u);
  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(0x88u, s_LastGlobalTime.seconds);
}

// Spec: SWS_CanTSyn_00105, SWS_CanTSyn_00144 (mandatory StbM interface failures).
TEST_F(CanTSynTest, StbMTimeTupleFailureRejectsSync) {
  uint8_t data[8];

  s_GetTimeResult[TB_IGNORED] = E_NOT_OK;
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00105, SWS_CanTSyn_00144 (VLT snapshot failure).
TEST_F(CanTSynTest, VirtualLocalTimeFailureRejectsSync) {
  uint8_t data[8];

  s_GetVltResult[TB_IGNORED] = E_NOT_OK;
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00064, SWS_CanTSyn_00206 (BusSetGlobalTime failure).
TEST_F(CanTSynTest, BusSetFailureStillCompletesSequence) {
  uint8_t data[8];

  s_BusSetResult = E_NOT_OK;
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(1u, s_BusSetCalls);

  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(1u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00130, SWS_CanTSyn_00131, SWS_CanTSyn_00086 (message type validation).
TEST_F(CanTSynTest, InvalidMessageTypeIsIgnored) {
  uint8_t data[8];

  memset(data, 0, sizeof(data));
  data[0] = 0x99u;
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00148, SWS_CanTSyn_00075 (virtual-local-time borrow).
TEST_F(CanTSynTest, FupComputesVirtualLocalTimeBorrow) {
  uint8_t data[8];
  uint64_t t2r = 0xFFFFFFF0ull;
  uint64_t t3r = 0x100000010ull;

  SetVlt(TB_IGNORED, t2r);
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 7u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  SetVlt(TB_IGNORED, t3r);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0x100u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(7u, s_LastGlobalTime.seconds);
  EXPECT_EQ(0x120u, s_LastGlobalTime.nanoseconds);
}

// Spec: SWS_CanTSyn_00086 (implausible virtual-local-time delta is discarded).
TEST_F(CanTSynTest, ImplausibleVirtualLocalTimeDeltaIsDiscarded) {
  uint8_t data[8];

  SetVlt(TB_IGNORED, 0x10ull);
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 7u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  SetVlt(TB_IGNORED, 0x100000010ull);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0x100u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);
}
// Spec: SWS_CanTSyn_00028, SWS_CanTSyn_00105 (StbM time query failure suppresses TX).
TEST_F(CanTSynTest, MasterTimeQueryFailureSuppressesTransmission) {
  s_GetTimeResult[TB_MASTER0] = E_NOT_OK;
  TriggerImmediate(TB_MASTER0);
  Advance(2u);

  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00046, SWS_CanTSyn_00118 (no global time base suppresses TX).
TEST_F(CanTSynTest, MasterWithoutGlobalTimeBaseSuppressesTransmission) {
  s_Tuple[TB_MASTER0].timeBaseStatus = 0u;
  TriggerImmediate(TB_MASTER0);
  Advance(2u);

  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00027 (failed SYNC transmission does not advance the state).
TEST_F(CanTSynTest, SyncTransmissionFailureDoesNotAdvanceMasterState) {
  s_TransmitResult = E_NOT_OK;
  TriggerImmediate(TB_MASTER0);
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);

  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);
  s_TransmitResult = E_OK;
  ClearTxCalls();
  Advance(1u);
  ExpectTxFrame(TX_PDU_MASTER0, 1u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00149, SWS_CanTSyn_00105 (time tuple failure suppresses SYNC).
TEST_F(CanTSynTest, SyncTimeTupleFailureSuppressesTransmission) {
  s_GetTxTimeResult[TB_MASTER_EXTENDED] = E_NOT_OK;
  TriggerImmediate(TB_MASTER_EXTENDED);

  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00048 (sequence counter wraps after 15).
TEST_F(CanTSynTest, SyncSequenceCounterWrapsAtFifteen) {
  unsigned int sc;

  for (sc = 0u; sc <= 15u; sc++) {
    ClearTxCalls();
    TriggerImmediate(TB_MASTER_EXTENDED);
    ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_EXTENDED]);
    EXPECT_EQ((uint8_t)((6u << 4) | sc), s_TxData[TX_PDU_MASTER_EXTENDED][2]);

    CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);
    ClearTxCalls();
    Advance(1u);
    ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_EXTENDED]);
    EXPECT_EQ((uint8_t)((6u << 4) | sc), s_TxData[TX_PDU_MASTER_EXTENDED][2]);
    CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);
  }
}

// Spec: SWS_CanTSyn_00151, SWS_CanTSyn_00027 (T1 before T0 resets the sequence).
TEST_F(CanTSynTest, FupWithEarlierVirtualLocalTimeResetsSequence) {
  SetVlt(TB_MASTER0, 0x1000ull);
  TriggerImmediate(TB_MASTER0);
  SetVlt(TB_MASTER0, 0u);
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);

  ClearTxCalls();
  Advance(3u);
  ExpectTxFrame(TX_PDU_MASTER0, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00047, SWS_CanTSyn_00154 (OVS 3 with the maximum valid
// SyncTimeNSec is the last representable FUP value).
TEST_F(CanTSynTest, FupAtMaximumOvsAndNanosecondsIsSent) {
  uint8_t expected[16];
  uint32_t t4r;
  uint32_t nsec;

  t4r = (3u * 1000000000u) + 999999999u;
  nsec = t4r - (3u * 1000000000u);
  TriggerImmediate(TB_MASTER_EXTENDED);
  SetVlt(TB_MASTER_EXTENDED, t4r);
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);
  ClearTxCalls();
  Advance(1u);

  memset(expected, 0, sizeof(expected));
  expected[0] = 0x18u;
  expected[2] = 0x60u;
  expected[3] = 0x03u;
  expected[4] = (uint8_t)((nsec >> 24) & 0xFFu);
  expected[5] = (uint8_t)((nsec >> 16) & 0xFFu);
  expected[6] = (uint8_t)((nsec >> 8) & 0xFFu);
  expected[7] = (uint8_t)(nsec & 0xFFu);
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 1u, expected, 16u);
}

// Spec: SWS_CanTSyn_00047, SWS_CanTSyn_00154, SWS_CanTSyn_00086 (OVS cannot
// represent four seconds; the FUP is rejected and the master returns to IDLE).
TEST_F(CanTSynTest, FupOvsBeyondMaximumIsRejected) {
  TriggerImmediate(TB_MASTER_EXTENDED);
  SetVlt(TB_MASTER_EXTENDED, 4ull * NS_PER_SECOND);
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);
  ClearTxCalls();
  Advance(1u);
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 0u, NULL, 0u);

  TriggerImmediate(TB_MASTER_EXTENDED);
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 1u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00016, SWS_CanTSyn_00017 (extended FUP uses 16 bytes and user byte 2).
TEST_F(CanTSynTest, ExtendedMasterSends16ByteFupWithoutCrc) {
  uint8_t expected[16];

  TriggerImmediate(TB_MASTER_EXTENDED);
  SetVlt(TB_MASTER_EXTENDED, 0x11223344ull);
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);
  ClearTxCalls();
  Advance(1u);

  memset(expected, 0, sizeof(expected));
  expected[0] = 0x18u;
  expected[1] = 0u;
  expected[2] = 0x60u;
  expected[3] = 0u;
  expected[4] = 0x11u;
  expected[5] = 0x22u;
  expected[6] = 0x33u;
  expected[7] = 0x44u;
  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 1u, expected, 16u);
}

// Spec: SWS_CanTSyn_00027 (failed FUP transmission does not enter FUPED state).
TEST_F(CanTSynTest, FupTransmissionFailureDoesNotAdvanceMasterState) {
  TriggerImmediate(TB_MASTER_EXTENDED);
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);
  s_TransmitResult = E_NOT_OK;
  ClearTxCalls();

  Advance(1u);
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_EXTENDED]);
}

// Spec: SWS_CanTSyn_00028, SWS_CanTSyn_00120 (cyclic SYNC confirmation does not resume cyclic TX).
TEST_F(CanTSynTest, CyclicSyncConfirmationDoesNotSetCyclicResumeCounter) {
  Advance(3u);
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
  CanTSyn_TxConfirmation(TX_PDU_MASTER0, E_OK);

  ClearTxCalls();
  Advance(2u);
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER0]);
  EXPECT_EQ(0x28u, s_TxData[TX_PDU_MASTER0][0]);
}

// Spec: SWS_CanTSyn_00120 (the hold-off starts on a successful immediate
// confirmation, not when the immediate transmission is requested). The master
// used here has no debounce, so the resume timing is directly observable.
TEST_F(CanTSynTest, CyclicResumeStartsOnlyAfterSuccessfulImmediateConfirmation) {
  TriggerImmediate(TB_MASTER_RESUME);
  Advance(2u); /* confirmation is delayed by two main cycles */
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_RESUME]);
  CanTSyn_TxConfirmation(TX_PDU_MASTER_RESUME, E_OK);

  ClearTxCalls();
  Advance(1u); /* FUP due, still two cycles before the hold-off expires */
  ASSERT_EQ(1u, s_TxCalls[TX_PDU_MASTER_RESUME]);
  CanTSyn_TxConfirmation(TX_PDU_MASTER_RESUME, E_OK);
  ClearTxCalls();

  Advance(2u); /* cyclicMsgResumeCounter is still running */
  ExpectTxFrame(TX_PDU_MASTER_RESUME, 0u, NULL, 0u);

  Advance(1u); /* counter reaches 0: resume cyclic SYNC in this call */
  EXPECT_EQ(1u, s_TxCalls[TX_PDU_MASTER_RESUME]);
}

// Spec: SWS_CanTSyn_00102 (confirmation without pending transmission is ignored).
TEST_F(CanTSynTest, ConfirmationWithoutPendingTransmissionIsIgnored) {
  CanTSyn_TxConfirmation(TX_PDU_MASTER_EXTENDED, E_OK);

  ExpectTxFrame(TX_PDU_MASTER_EXTENDED, 0u, NULL, 0u);
}

// Spec: SWS_CanTSyn_00086 (SYNC domain ID must match the configured time domain).
TEST_F(CanTSynTest, SyncWithMismatchedDomainIsDiscarded) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED + 1u, 0u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 0u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  EXPECT_EQ(0u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00182 (a new SYNC while FUP is pending is discarded).
TEST_F(CanTSynTest, NewSyncWhileFollowUpPendingIsDiscarded) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 0u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_IGNORED, 2u, false, 3u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 2u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(3u, s_LastGlobalTime.seconds);
}

// Spec: SWS_CanTSyn_00183 (RX debounce discards a message inside the window).
TEST_F(CanTSynTest, RxDebounceDiscardsSecondTimesyncMessage) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_DEBOUNCE, 1u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_DEBOUNCE, data, 8u);
  MakeFup(data, DOMAIN_ID_DEBOUNCE, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_DEBOUNCE, data, 8u);
  EXPECT_EQ(0u, s_BusSetCalls);

  Advance(2u);
  MakeSync(data, DOMAIN_ID_DEBOUNCE, 2u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_DEBOUNCE, data, 8u);
  Advance(2u);
  MakeFup(data, DOMAIN_ID_DEBOUNCE, 2u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_DEBOUNCE, data, 8u);

  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(2u, s_LastGlobalTime.seconds);
}

// Spec: SWS_CanTSyn_00223 (sequence counter jump beyond the configured width is discarded).
TEST_F(CanTSynTest, SequenceCounterJumpBeyondWidthIsDiscarded) {
  uint8_t data[8];

  MakeSync(data, DOMAIN_ID_IGNORED, 0u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 0u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_IGNORED, 5u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  MakeFup(data, DOMAIN_ID_IGNORED, 5u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  EXPECT_EQ(1u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00226, SWS_CanTSyn_00227 (large jump resets timeout hysteresis).
TEST_F(CanTSynTest, TimeoutHysteresisJumpBeyondWidthResetsCounter) {
  uint8_t data[8];

  s_Tuple[TB_HYSTERESIS].timeBaseStatus = STBM_STATUS_TIMEOUT;

  MakeSync(data, DOMAIN_ID_HYSTERESIS, 1u, false, 1u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 1u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  ASSERT_EQ(1u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_HYSTERESIS, 5u, false, 2u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 5u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  ASSERT_EQ(2u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_HYSTERESIS, 9u, false, 3u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 9u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  EXPECT_EQ(2u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_HYSTERESIS, 8u, false, 4u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 8u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  EXPECT_EQ(2u, s_BusSetCalls);

  MakeSync(data, DOMAIN_ID_HYSTERESIS, 7u, false, 5u, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  MakeFup(data, DOMAIN_ID_HYSTERESIS, 7u, false, 0u, false, 0u, 0u);
  ReceiveFrame(SLAVE_HYSTERESIS, data, 8u);
  ASSERT_EQ(3u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00148 (implausible virtual-local-time borrow is discarded).
TEST_F(CanTSynTest, ImplausibleVirtualLocalTimeBorrowIsDiscarded) {
  uint8_t data[8];

  SetVlt(TB_IGNORED, 0x100000010ull);
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 7u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  SetVlt(TB_IGNORED, 0x10ull);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 0x100u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  EXPECT_EQ(0u, s_BusSetCalls);
}

// Spec: SWS_CanTSyn_00148 (nanosecond carry is propagated into seconds).
TEST_F(CanTSynTest, GlobalTimeNanosecondCarryIsApplied) {
  uint8_t data[8];

  SetVlt(TB_IGNORED, 100ull);
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 5u, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  SetVlt(TB_IGNORED, 300ull);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 0u, false, 999999900u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(6u, s_LastGlobalTime.seconds);
  EXPECT_EQ(100u, s_LastGlobalTime.nanoseconds);
}

// Spec: SWS_CanTSyn_00086 (seconds overflow is reported through secondsHi).
TEST_F(CanTSynTest, GlobalTimeSecondsOverflowSetsSecondsHi) {
  uint8_t data[8];

  SetVlt(TB_IGNORED, 0xF0000000ull);
  MakeSync(data, DOMAIN_ID_IGNORED, 1u, false, 0xFFFFFFFAu, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);
  SetVlt(TB_IGNORED, 0x100000000ull + 0xEFFFFFFFull);
  MakeFup(data, DOMAIN_ID_IGNORED, 1u, false, 3u, false, 0u, 0u);
  ReceiveFrame(SLAVE_IGNORED, data, 8u);

  ASSERT_EQ(1u, s_BusSetCalls);
  EXPECT_EQ(1u, s_LastGlobalTime.secondsHi);
  EXPECT_EQ(1u, s_LastGlobalTime.seconds);
}

// Spec: SWS_CanTSyn_00130, SWS_CanTSyn_00131 (short non-extended frame is discarded).
TEST_F(CanTSynTest, ShortNonExtendedFrameIsDiscarded) {
  uint8_t data[8] = {0u};

  ReceiveFrame(SLAVE_IGNORED, data, 7u);

  EXPECT_EQ(0u, s_BusSetCalls);
}

/* ================================ [ MAIN      ] ============================================== */
class LogLevelListener : public ::testing::EmptyTestEventListener {
public:
  void OnTestIterationStart(const ::testing::UnitTest &unitTest, int iteration) override {
    (void)unitTest;
    if (0 == (iteration & 1)) {
      std_set_log_level(0);
    } else {
      std_set_log_level(4);
    }
  }
};

int main(int argc, char **argv) {
  bool repeatSpecified = false;
  bool filterSpecified = false;
  int i;

  for (i = 1; i < argc; i++) {
    if (NULL != strstr(argv[i], "--gtest_repeat")) {
      repeatSpecified = true;
    }
    if (NULL != strstr(argv[i], "--gtest_filter")) {
      filterSpecified = true;
    }
  }

  if ((false == repeatSpecified) && (false == filterSpecified)) {
    char repeatArg[] = "--gtest_repeat=2";
    argv[argc++] = repeatArg;
  }

  ::testing::InitGoogleTest(&argc, argv);
  ::testing::UnitTest::GetInstance()->listeners().Append(new LogLevelListener());
  return RUN_ALL_TESTS();
}
