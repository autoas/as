/**
 * SSAS - Simple Smart Automotive Software
 *
 * Unit test for AUTOSAR CanSM, derived from
 * AUTOSAR_CP_SWS_CANStateManager.pdf (R23-11):
 *   - BSM state machine and effects: 7.2, Figure 7.1, 7.2.12-7.2.18
 *   - WUVALIDATION / PRE_NOCOM / PRE_FULLCOM: 7.2.19, 7.2.20, 7.2.22
 *   - FULLCOM bus-off and TX-timeout recovery: 7.2.23, Figures 7.8/7.9
 *   - ECU passive mode: 7.4
 *   - API/callback behavior: 8.3, 8.4, 8.5
 *
 * SWS_CanSM_00385 (mode-request repetition runtime error) is intentionally out
 * of scope and is not asserted by this suite.
 *
 * The test drives only public CanSM APIs and CanIf notification callbacks.
 * State and timer behavior is inferred from API results, upper-layer callback
 * counts and captured CanIf calls; no CanSM context member is accessed.
 *
 * Every TEST_F is prefixed with a "Spec:" comment naming the normative
 * requirement it verifies. Call logging is enabled with CANSM_TEST_CALL_LOG=1
 * and uses two-space indentation for both the call and decoded line.
 *
 * ASLOG() is runtime-gated by the global log level, so the suite runs twice by
 * default: once with logging enabled and once with logging disabled.  This is
 * an observability-only mechanism; it does not change CanSM behavior.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
#include "BswM_CanSM.h"
#include "CanIf.h"
#include "CanNm.h"
#include "CanSM.h"
#include "CanSM_CanIf.h"
#include "ComM.h"
#include "ComStack_Types.h"
#include "Dem.h"
#include "Modules.h"
#include "Std_Debug.h"
#include "Std_Types.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define NET0 ((NetworkHandleType)0u)
#define NET1 ((NetworkHandleType)1u)
#define INVALID_NETWORK ((NetworkHandleType)9u)

#define L1_CYCLES 2u
#define L2_CYCLES 4u
#define TX_ENSURED_CYCLES 3u
#define TX_RECOVERY_CYCLES 2u

#define BUSOFF_EVENT0 ((Dem_EventIdType)100u)
#define BUSOFF_EVENT1 ((Dem_EventIdType)101u)
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern "C" const CanSM_ConfigType CanSM_Config;
/* ================================ [ DATAS     ] ============================================== */
static Can_ControllerStateType s_ControllerMode[2u];
static CanTrcv_TrcvModeType s_TrcvMode[2u];
static CanIf_PduModeType s_PduMode[2u];
static Std_ReturnType s_SetControllerResult = E_OK;
static Std_ReturnType s_SetTrcvResult = E_OK;
static Std_ReturnType s_SetPduResult = E_OK;
static Std_ReturnType s_GetPduResult = E_OK;
static Std_ReturnType s_SetControllerModeResult[4u];
static Std_ReturnType s_SetTrcvModeResult[3u];
static Std_ReturnType s_SetPduModeResult[4u];

static unsigned int s_SetControllerCalls[2u];
static unsigned int s_SetTrcvCalls[2u];
static unsigned int s_SetControllerModeCalls[2u][4u];
static unsigned int s_SetTrcvModeCalls[2u][3u];
static unsigned int s_SetPduCalls[2u][4u];
static unsigned int s_GetPduCalls[2u];
static unsigned int s_ComMCalls[2u];
static unsigned int s_BswMCalls[2u];
static unsigned int s_DemCalls[2u];
static unsigned int s_PnConfirmCalls[2u];

static Can_ControllerStateType s_LastControllerMode[2u];
static CanTrcv_TrcvModeType s_LastTrcvMode[2u];
static CanIf_PduModeType s_LastPduMode[2u];
static ComM_ModeType s_LastComMMode[2u];
static CanSM_BswMCurrentStateType s_LastBswMState[2u];
static Dem_EventStatusType s_LastDemStatus[2u];
/* ================================ [ LOCALS    ] ============================================== */
static bool CallLogEnabled(void) {
  static int enabled = -1;
  const char *env = NULL;
  int value = 0;

  if (-1 == enabled) {
    env = getenv("CANSM_TEST_CALL_LOG");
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

static const char *ControllerName(Can_ControllerStateType mode) {
  const char *name = "UNKNOWN";

  switch (mode) {
  case CAN_CS_UNINIT:
    name = "UNINIT";
    break;
  case CAN_CS_STARTED:
    name = "STARTED";
    break;
  case CAN_CS_STOPPED:
    name = "STOPPED";
    break;
  case CAN_CS_SLEEP:
    name = "SLEEP";
    break;
  default:
    break;
  }
  return name;
}

static const char *TrcvName(CanTrcv_TrcvModeType mode) {
  const char *name = "UNKNOWN";

  switch (mode) {
  case CANTRCV_TRCVMODE_SLEEP:
    name = "SLEEP";
    break;
  case CANTRCV_TRCVMODE_STANDBY:
    name = "STANDBY";
    break;
  case CANTRCV_TRCVMODE_NORMAL:
    name = "NORMAL";
    break;
  default:
    break;
  }
  return name;
}

static const char *PduModeName(CanIf_PduModeType mode) {
  const char *name = "UNKNOWN";

  switch (mode) {
  case CANIF_OFFLINE:
    name = "OFFLINE";
    break;
  case CANIF_TX_OFFLINE:
    name = "TX_OFFLINE";
    break;
  case CANIF_TX_OFFLINE_ACTIVE:
    name = "TX_OFFLINE_ACTIVE";
    break;
  case CANIF_ONLINE:
    name = "ONLINE";
    break;
  default:
    break;
  }
  return name;
}

static const char *ComModeName(ComM_ModeType mode) {
  const char *name = "UNKNOWN";

  switch (mode) {
  case COMM_NO_COMMUNICATION:
    name = "NO_COM";
    break;
  case COMM_SILENT_COMMUNICATION:
    name = "SILENT_COM";
    break;
  case COMM_FULL_COMMUNICATION:
    name = "FULL_COM";
    break;
  default:
    break;
  }
  return name;
}

static const char *BswMStateName(CanSM_BswMCurrentStateType state) {
  const char *name = "UNKNOWN";

  switch (state) {
  case CANSM_BSWM_NO_COMMUNICATION:
    name = "NO_COM";
    break;
  case CANSM_BSWM_SILENT_COMMUNICATION:
    name = "SILENT_COM";
    break;
  case CANSM_BSWM_FULL_COMMUNICATION:
    name = "FULL_COM";
    break;
  case CANSM_BSWM_BUS_OFF:
    name = "BUS_OFF";
    break;
  case CANSM_BSWM_CHANGE_BAUDRATE:
    name = "CHANGE_BAUDRATE";
    break;
  default:
    break;
  }
  return name;
}

static const char *DemStatusName(Dem_EventStatusType status) {
  const char *name = "UNKNOWN";

  switch (status) {
  case DEM_EVENT_STATUS_PASSED:
    name = "PASSED";
    break;
  case DEM_EVENT_STATUS_PREFAILED:
    name = "PREFAILED";
    break;
  default:
    break;
  }
  return name;
}

static void LogCall(const char *fmt, const char *detail) {
  if (true == CallLogEnabled()) {
    printf("  [CALL] ");
    printf(fmt, detail);
    printf("\n    decoded: %s\n", detail);
  }
}

static void LogCanIf(uint8_t id, const char *api, const char *mode, Std_ReturnType ret) {
  char detail[96];

  snprintf(detail, sizeof(detail), "%s id=%u mode=%s ret=%s", api, (unsigned int)id, mode,
           (E_OK == ret) ? "E_OK" : "E_NOT_OK");
  LogCall("%s", detail);
}

static void ClearCalls(void) {
  uint8_t i;
  uint8_t mode;

  for (i = 0u; i < 2u; i++) {
    s_SetControllerCalls[i] = 0u;
    s_SetTrcvCalls[i] = 0u;
    s_GetPduCalls[i] = 0u;
    s_ComMCalls[i] = 0u;
    s_BswMCalls[i] = 0u;
    s_DemCalls[i] = 0u;
    s_PnConfirmCalls[i] = 0u;
    for (mode = 0u; mode < 4u; mode++) {
      s_SetControllerModeCalls[i][mode] = 0u;
      s_SetPduCalls[i][mode] = 0u;
    }
    for (mode = 0u; mode < 3u; mode++) {
      s_SetTrcvModeCalls[i][mode] = 0u;
    }
  }
}

static void ResetStubs(void) {
  uint8_t i;

  for (i = 0u; i < 2u; i++) {
    s_ControllerMode[i] = CAN_CS_STOPPED;
    s_TrcvMode[i] = CANTRCV_TRCVMODE_STANDBY;
    s_PduMode[i] = CANIF_OFFLINE;
    s_LastControllerMode[i] = CAN_CS_STOPPED;
    s_LastTrcvMode[i] = CANTRCV_TRCVMODE_STANDBY;
    s_LastPduMode[i] = CANIF_OFFLINE;
    s_LastComMMode[i] = COMM_NO_COMMUNICATION;
    s_LastBswMState[i] = CANSM_BSWM_NO_COMMUNICATION;
    s_LastDemStatus[i] = DEM_EVENT_STATUS_UNKNOWN;
  }
  s_SetControllerResult = E_OK;
  s_SetTrcvResult = E_OK;
  s_SetPduResult = E_OK;
  s_GetPduResult = E_OK;
  for (i = 0u; i < 4u; i++) {
    s_SetControllerModeResult[i] = E_OK;
    s_SetPduModeResult[i] = E_OK;
  }
  for (i = 0u; i < 3u; i++) {
    s_SetTrcvModeResult[i] = E_OK;
  }
  ClearCalls();
}

static void SetPduState(uint8_t controller, CanIf_PduModeType mode) {
  s_PduMode[controller] = mode;
}

static void FailControllerMode(Can_ControllerStateType mode, Std_ReturnType result) {
  if ((uint8_t)mode < 4u) {
    s_SetControllerModeResult[(uint8_t)mode] = result;
  }
}

static void FailTrcvMode(CanTrcv_TrcvModeType mode, Std_ReturnType result) {
  if ((uint8_t)mode < 3u) {
    s_SetTrcvModeResult[(uint8_t)mode] = result;
  }
}

static void FailPduMode(CanIf_PduModeType mode, Std_ReturnType result) {
  if ((uint8_t)mode < 4u) {
    s_SetPduModeResult[(uint8_t)mode] = result;
  }
}

static unsigned int CountSetControllerMode(uint8_t controller, Can_ControllerStateType mode) {
  unsigned int count = 0u;

  if ((uint8_t)mode < 4u) {
    count = s_SetControllerModeCalls[controller][(uint8_t)mode];
  }
  return count;
}

static unsigned int CountSetTrcvMode(uint8_t controller, CanTrcv_TrcvModeType mode) {
  unsigned int count = 0u;

  if ((uint8_t)mode < 3u) {
    count = s_SetTrcvModeCalls[controller][(uint8_t)mode];
  }
  return count;
}

static unsigned int CountSetPdu(uint8_t controller, CanIf_PduModeType mode) {
  return s_SetPduCalls[controller][mode];
}

static unsigned int CountAllSetPdu(uint8_t controller) {
  unsigned int count = 0u;
  uint8_t mode;

  for (mode = 0u; mode < 4u; mode++) {
    count += s_SetPduCalls[controller][mode];
  }
  return count;
}

static CanSM_BswMCurrentStateType LastBswM(NetworkHandleType network) {
  return s_LastBswMState[network];
}

static ComM_ModeType LastComM(NetworkHandleType network) {
  return s_LastComMMode[network];
}

static void RunNmMain(unsigned int cycles) {
  unsigned int i;

  for (i = 0u; i < cycles; i++) {
    CanSM_MainFunction();
  }
}

static void Initialize(void) {
  CanSM_Init(&CanSM_Config);
}

static void InitializeAndReachNoCom(void) {
  Initialize();
  RunNmMain(1u);
  ClearCalls();
}

static void EnterFullCom(NetworkHandleType network) {
  InitializeAndReachNoCom();
  (void)CanSM_RequestComMode(network, COMM_FULL_COMMUNICATION);
  RunNmMain(1u);
  ClearCalls();
}

static void EnterNoCom(NetworkHandleType network) {
  (void)CanSM_RequestComMode(network, COMM_NO_COMMUNICATION);
  RunNmMain(1u);
  RunNmMain(1u);
  RunNmMain(1u);
}

static void EnterSilentCom(NetworkHandleType network) {
  EnterFullCom(network);
  (void)CanSM_RequestComMode(network, COMM_SILENT_COMMUNICATION);
  RunNmMain(1u);
  ClearCalls();
}
/* ================================ [ FUNCTIONS ] ============================================== */
extern "C" Std_ReturnType CanIf_SetControllerMode(uint8_t ControllerId,
                                                  Can_ControllerStateType ControllerMode) {
  Std_ReturnType ret = s_SetControllerResult;

  if (E_OK == ret) {
    if ((uint8_t)ControllerMode < 4u) {
      ret = s_SetControllerModeResult[(uint8_t)ControllerMode];
      s_SetControllerModeCalls[ControllerId][(uint8_t)ControllerMode]++;
    }
  }
  s_SetControllerCalls[ControllerId]++;
  if (E_OK == ret) {
    s_ControllerMode[ControllerId] = ControllerMode;
  }
  s_LastControllerMode[ControllerId] = ControllerMode;
  LogCanIf(ControllerId, "SetControllerMode", ControllerName(ControllerMode), ret);
  return ret;
}

extern "C" Std_ReturnType CanIf_SetTrcvMode(uint8_t TransceiverId,
                                            CanTrcv_TrcvModeType TransceiverMode) {
  Std_ReturnType ret = s_SetTrcvResult;

  if (E_OK == ret) {
    if ((uint8_t)TransceiverMode < 3u) {
      ret = s_SetTrcvModeResult[(uint8_t)TransceiverMode];
      s_SetTrcvModeCalls[TransceiverId][(uint8_t)TransceiverMode]++;
    }
  }
  s_SetTrcvCalls[TransceiverId]++;
  if (E_OK == ret) {
    s_TrcvMode[TransceiverId] = TransceiverMode;
  }
  s_LastTrcvMode[TransceiverId] = TransceiverMode;
  LogCanIf(TransceiverId, "SetTrcvMode", TrcvName(TransceiverMode), ret);
  return ret;
}

extern "C" Std_ReturnType CanIf_SetPduMode(uint8_t ControllerId, CanIf_PduModeType PduModeRequest) {
  Std_ReturnType ret = s_SetPduResult;

  if (E_OK == ret) {
    if ((uint8_t)PduModeRequest < 4u) {
      ret = s_SetPduModeResult[(uint8_t)PduModeRequest];
    }
  }
  s_SetPduCalls[ControllerId][PduModeRequest]++;
  if (E_OK == ret) {
    s_PduMode[ControllerId] = PduModeRequest;
  }
  s_LastPduMode[ControllerId] = PduModeRequest;
  LogCanIf(ControllerId, "SetPduMode", PduModeName(PduModeRequest), ret);
  return ret;
}

extern "C" Std_ReturnType CanIf_GetPduMode(uint8_t ControllerId, CanIf_PduModeType *PduModePtr) {
  Std_ReturnType ret = s_GetPduResult;

  s_GetPduCalls[ControllerId]++;
  if (E_OK == ret) {
    *PduModePtr = s_PduMode[ControllerId];
  }
  if (true == CallLogEnabled()) {
    printf("  [CALL] CanIf GetPduMode id=%u -> %s\n", (unsigned int)ControllerId,
           (E_OK == ret) ? "E_OK" : "E_NOT_OK");
  }
  return ret;
}

extern "C" void ComM_BusSM_ModeIndication(NetworkHandleType Channel, ComM_ModeType ComMode) {
  s_ComMCalls[Channel]++;
  s_LastComMMode[Channel] = ComMode;
  if (true == CallLogEnabled()) {
    printf("  [CALL] ComM BusSM_ModeIndication net=%u mode=%s\n", (unsigned int)Channel,
           ComModeName(ComMode));
  }
}

extern "C" void BswM_CanSM_CurrentState(NetworkHandleType Network,
                                        CanSM_BswMCurrentStateType CurrentState) {
  s_BswMCalls[Network]++;
  s_LastBswMState[Network] = CurrentState;
  if (true == CallLogEnabled()) {
    printf("  [CALL] BswM CanSM_CurrentState net=%u state=%s\n", (unsigned int)Network,
           BswMStateName(CurrentState));
  }
}

extern "C" Std_ReturnType Dem_SetEventStatus(Dem_EventIdType EventId,
                                             Dem_EventStatusType EventStatus) {
  uint8_t network = (uint8_t)((BUSOFF_EVENT1 == EventId) ? 1u : 0u);

  s_DemCalls[network]++;
  s_LastDemStatus[network] = EventStatus;
  if (true == CallLogEnabled()) {
    printf("  [CALL] Dem SetEventStatus event=%u status=%s\n", (unsigned int)EventId,
           DemStatusName(EventStatus));
  }
  return E_OK;
}

extern "C" void CanNm_ConfirmPnAvailability(NetworkHandleType nmChannelHandle) {
  s_PnConfirmCalls[nmChannelHandle]++;
  if (true == CallLogEnabled()) {
    printf("  [CALL] CanNm ConfirmPnAvailability channel=%u\n", (unsigned int)nmChannelHandle);
  }
}

class CanSMTest : public ::testing::Test {
protected:
  void SetUp() override {
    ResetStubs();
    Initialize();
    RunNmMain(1u);
    CanSM_DeInit();
    ResetStubs();
  }
};

// Spec: SWS_CanSM_00184/00188/00282/00611/00618: APIs are denied before CanSM_Init.
TEST_F(CanSMTest, ApisRejectedBeforeInit) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;
  CanSM_BusOffRecoveryStateType bor = CANSM_BOR_IDLE;

  EXPECT_EQ(E_NOT_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  EXPECT_EQ(E_NOT_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(E_NOT_OK, CanSM_StartWakeupSource(NET0));
  EXPECT_EQ(E_NOT_OK, CanSM_StopWakeupSource(NET0));
  EXPECT_EQ(E_NOT_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(E_NOT_OK, CanSM_SetEcuPassive(TRUE));
}

// Spec: SWS_CanSM_00065/00167: MainFunction of an uninitialized module has no effects.
TEST_F(CanSMTest, MainFunctionBeforeInitDoesNothing) {
  RunNmMain(3u);
  EXPECT_EQ(0u, s_SetControllerCalls[0u]);
  EXPECT_EQ(0u, s_SetTrcvCalls[0u]);
  EXPECT_EQ(0u, CountAllSetPdu(0u));
  EXPECT_EQ(0u, s_ComMCalls[0u]);
}

// Spec: SWS_CanSM_00464/00468/00472/00476/00651: PRE_NOCOM stops CC, sleeps CC,
// sets transceiver standby and reports NO_COM to ComM/BswM.
TEST_F(CanSMTest, InitCompletesPreNoComAndReportsModes) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;

  Initialize();
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
  EXPECT_EQ(CAN_CS_SLEEP, s_ControllerMode[0u]);
  EXPECT_EQ(CANTRCV_TRCVMODE_STANDBY, s_TrcvMode[0u]);
  EXPECT_EQ(1u, s_ComMCalls[0u]);
  EXPECT_EQ(COMM_NO_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(1u, s_BswMCalls[0u]);
  EXPECT_EQ(CANSM_BSWM_NO_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00369/00370/00555: mode requests are denied until the initial
// NO_COM transition has finished, then accepted only for valid modes.
TEST_F(CanSMTest, RequestComModeRejectedUntilInitialTransitionDone) {
  Initialize();
  EXPECT_EQ(E_NOT_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  EXPECT_EQ(E_NOT_OK, CanSM_RequestComMode(INVALID_NETWORK, COMM_FULL_COMMUNICATION));

  RunNmMain(1u);
  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  EXPECT_EQ(E_NOT_OK, CanSM_RequestComMode(NET0, (ComM_ModeType)0xFFu));
}

// Spec: SWS_CanSM_00483/00487/00491/00539/00435/00540: FULL_COM brings the
// transceiver/controller up, sets PDU mode ONLINE and notifies ComM/BswM.
TEST_F(CanSMTest, RequestFullComDrivesSequenceAndNotifications) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
  EXPECT_EQ(CAN_CS_STARTED, s_ControllerMode[0u]);
  EXPECT_EQ(CANTRCV_TRCVMODE_NORMAL, s_TrcvMode[0u]);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(CANSM_BSWM_FULL_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00266/00284/00186: GetCurrentComMode reports the stored mode.
TEST_F(CanSMTest, GetCurrentComModeReportsFullSilentAndNo) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  EnterFullCom(NET0);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);

  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_SILENT_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);

  EnterNoCom(NET0);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00434/00541/00538: FULL_TO_SILENT sets CANIF_TX_OFFLINE and
// reports SILENT_COM to BswM/ComM on a successful transition.
TEST_F(CanSMTest, SilentRequestStopsTxAndNotifies) {
  EnterFullCom(NET0);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_SILENT_COMMUNICATION));
  RunNmMain(1u);

  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(CANSM_BSWM_SILENT_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00434/00431: BswM is notified only after the FULL_TO_SILENT
// transition succeeds, not on each MainFunction while FULL_COM is retained.
TEST_F(CanSMTest, SilentStateIsReportedOnlyAfterSuccessfulTransition) {
  EnterFullCom(NET0);
  ClearCalls();

  FailPduMode(CANIF_TX_OFFLINE, E_NOT_OK);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_SILENT_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(0u, s_BswMCalls[0u]);

  FailPduMode(CANIF_TX_OFFLINE, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, s_BswMCalls[0u]);
  EXPECT_EQ(CANSM_BSWM_SILENT_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00550/00539/00435: SILENT_TO_FULL is the same as E_FULL_COM.
TEST_F(CanSMTest, FullRequestFromSilentRestoresTx) {
  EnterFullCom(NET0);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_SILENT_COMMUNICATION));
  RunNmMain(1u);
  ClearCalls();

  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(CANSM_BSWM_FULL_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00426/00541/00651: NO_COM from FULL first enters SILENT_COM,
// then PRE_NOCOM and finally reports NO_COM.
TEST_F(CanSMTest, NoRequestFromFullGoesThroughSilentAndPreNoCom) {
  EnterFullCom(NET0);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_NO_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, LastComM(NET0));

  RunNmMain(1u);
  RunNmMain(1u);
  EXPECT_EQ(COMM_NO_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(CANSM_BSWM_NO_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00607/00623/00627/00631: StartWakeupSource runs
// WUVALIDATION and waits without enabling TX.
TEST_F(CanSMTest, StartWakeupRunsValidationAndWaits) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_OK, CanSM_StartWakeupSource(NET0));
  RunNmMain(1u);

  EXPECT_EQ(CAN_CS_STARTED, s_ControllerMode[0u]);
  EXPECT_EQ(CANTRCV_TRCVMODE_NORMAL, s_TrcvMode[0u]);
  EXPECT_EQ(0u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00425/00555/00616: a wakeup requested directly after Init moves
// out of PRE_NOCOM, so the following FULL request is accepted and reaches FULL_COM.
TEST_F(CanSMTest, FullRequestAfterWakeupDuringInitialTransitionIsAccepted) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  Initialize();
  EXPECT_EQ(E_OK, CanSM_StartWakeupSource(NET0));
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
}

// Spec: SWS_CanSM_00425/00432: a FULL request during WUVALIDATION enters FULL_COM.
TEST_F(CanSMTest, FullRequestDuringWakeupValidationEntersFullCom) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_OK, CanSM_StartWakeupSource(NET0));
  RunNmMain(1u);
  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
}

// Spec: SWS_CanSM_00608/00426: StopWakeupSource cancels WUVALIDATION back to NO_COM.
TEST_F(CanSMTest, StopWakeupDuringValidationReturnsToNoCom) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_OK, CanSM_StartWakeupSource(NET0));
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_StopWakeupSource(NET0));
  RunNmMain(1u);
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00500/00508/00521/00522: bus-off reports BswM/ComM/Dem and
// stops TX before restarting the controller.
TEST_F(CanSMTest, BusOffReportsNotificationsAndRecoversL1) {
  EnterFullCom(NET0);
  CanSM_ControllerBusOff(0u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE));

  RunNmMain(1u);
  EXPECT_EQ(CANSM_BSWM_BUS_OFF, LastBswM(NET0));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(DEM_EVENT_STATUS_PREFAILED, s_LastDemStatus[0u]);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_OFFLINE));

  RunNmMain(1u);
  RunNmMain(L1_CYCLES);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, LastComM(NET0));
  EXPECT_EQ(CANSM_BSWM_FULL_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00521: GetCurrentComMode reports SILENT while FULLCOM is in
// bus-off recovery substates.
TEST_F(CanSMTest, GetCurrentComModeIsSilentDuringBusOffRecovery) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  EnterFullCom(NET0);
  CanSM_ControllerBusOff(0u);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);

  RunNmMain(1u + L1_CYCLES);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00515: repeated bus-off within the ensured time uses L2 recovery.
TEST_F(CanSMTest, BusOffL2TimerUsedAfterRepeatedBusOffWithinEnsuredTime) {
  CanSM_BusOffRecoveryStateType bor = CANSM_BOR_IDLE;

  EnterFullCom(NET0);
  CanSM_ControllerBusOff(0u);
  RunNmMain(1u + 1u + L1_CYCLES);

  CanSM_ControllerBusOff(0u);
  RunNmMain(2u);
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_S_BUS_OFF_RECOVERY_L2, bor);

  RunNmMain(L2_CYCLES);
  EXPECT_EQ(CANSM_BSWM_FULL_COMMUNICATION, LastBswM(NET0));
}

// Spec: SWS_CanSM_00648: ECU passive uses CANIF_TX_OFFLINE_ACTIVE for E_TX_ON.
TEST_F(CanSMTest, BusOffPassiveModeUsesTxOfflineActive) {
  EnterFullCom(NET0);
  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(TRUE));
  ClearCalls();

  CanSM_ControllerBusOff(0u);
  RunNmMain(1u + 1u + L1_CYCLES);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE_ACTIVE));
  EXPECT_EQ(0u, CountSetPdu(0u, CANIF_ONLINE));
}

// Spec: SWS_CanSM_00584/00582/00655: TX timeout restarts the controller and
// returns PDU mode to ONLINE after TxRecoveryTime.
TEST_F(CanSMTest, TxTimeoutExceptionRecoversControllerAndTx) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  EnterFullCom(NET0);
  RunNmMain(TX_ENSURED_CYCLES);
  ClearCalls();
  CanSM_TxTimeoutException(0u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE));

  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);

  RunNmMain(TX_RECOVERY_CYCLES);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00649/00650/00656: SetEcuPassive immediately converts
// currently ONLINE PDU channels and back.
TEST_F(CanSMTest, SetEcuPassiveImmediatelyChangesOnlinePduMode) {
  EnterFullCom(NET0);
  ClearCalls();

  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(TRUE));
  EXPECT_EQ(1u, s_GetPduCalls[0u]);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE_ACTIVE));

  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(FALSE));
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
}

// Spec: SWS_CanSM_00649/00650: no PDU call is made when the requested passive
// mode is already active.
TEST_F(CanSMTest, SetEcuPassiveDoesNothingWhenModeAlreadyMatches) {
  EnterFullCom(NET0);
  SetPduState(0u, CANIF_TX_OFFLINE);
  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(TRUE));
  EXPECT_EQ(0u, CountAllSetPdu(0u));
}

// Spec: SWS_CanSM_00644: SetEcuPassive is denied before initialization.
TEST_F(CanSMTest, SetEcuPassiveRejectedBeforeInit) {
  EXPECT_EQ(E_NOT_OK, CanSM_SetEcuPassive(TRUE));
}

// Spec: SWS_CanSM_00422/00419/00667/91004: PN confirmation callbacks forward
// the related network to CanNm only for configured transceivers/controllers.
TEST_F(CanSMTest, ConfirmPnAvailabilityForwardsToCanNm) {
  InitializeAndReachNoCom();

  CanSM_ConfirmPnAvailability(1u);
  EXPECT_EQ(1u, s_PnConfirmCalls[1u]);

  CanSM_ConfirmCtrlPnAvailability(0u);
  EXPECT_EQ(1u, s_PnConfirmCalls[0u]);

  CanSM_ConfirmPnAvailability(9u);
  CanSM_ConfirmCtrlPnAvailability(9u);
  EXPECT_EQ(1u, s_PnConfirmCalls[1u]);
  EXPECT_EQ(1u, s_PnConfirmCalls[0u]);
}

// Spec: SWS_CanSM_00397/00400/00413/00416: mode/WUF indication callbacks are
// accepted for configured IDs and do not change the state machine.
TEST_F(CanSMTest, ModeIndicationCallbacksAcceptConfiguredIds) {
  InitializeAndReachNoCom();

  CanSM_ControllerModeIndication(0u, CAN_CS_STARTED);
  CanSM_TransceiverModeIndication(0u, CANTRCV_TRCVMODE_NORMAL);
  CanSM_TransceiverModeIndication(0u, CANTRCV_TRCVMODE_SLEEP);
  CanSM_ClearTrcvWufFlagIndication(0u);
  CanSM_CheckTransceiverWakeFlagIndication(0u);

  CanSM_ControllerModeIndication(9u, CAN_CS_STARTED);
  CanSM_TransceiverModeIndication(9u, CANTRCV_TRCVMODE_NORMAL);
  CanSM_ClearTrcvWufFlagIndication(9u);
  CanSM_CheckTransceiverWakeFlagIndication(9u);

  EXPECT_EQ(0u, CountAllSetPdu(0u));
}

// Spec: SWS_CanSM_00189/00190: bus-off for an unconfigured controller is ignored.
TEST_F(CanSMTest, InvalidControllerBusOffIsIgnored) {
  InitializeAndReachNoCom();
  CanSM_ControllerBusOff(9u);
  EXPECT_EQ(0u, CountAllSetPdu(0u));
}

// Spec: SWS_CanSM_00411/00412: TX timeout for an unconfigured channel is ignored.
TEST_F(CanSMTest, TxTimeoutExceptionInvalidNetworkIgnored) {
  InitializeAndReachNoCom();
  CanSM_TxTimeoutException(INVALID_NETWORK);
  EXPECT_EQ(0u, CountAllSetPdu(0u));
}

// Spec: SWS_CanSM_00091-style BOR reporting: GetBusoff_Substate is valid only
// in FULLCOM and reports BUS_OFF_CHECK, recovery levels and BOR_IDLE.
TEST_F(CanSMTest, GetBusoffSubstateReportsStates) {
  CanSM_BusOffRecoveryStateType bor = CANSM_S_BUS_OFF_CHECK;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_NOT_OK, CanSM_GetBusoff_Substate(NET0, &bor));

  EnterFullCom(NET0);
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_S_BUS_OFF_CHECK, bor);

  CanSM_ControllerBusOff(0u);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_S_BUS_OFF_RECOVERY_L1, bor);

  RunNmMain(L1_CYCLES);
  RunNmMain(TX_ENSURED_CYCLES);
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_BOR_IDLE, bor);
}

// Spec: SWS_CanSM_00024/00374: GetVersionInfo fills vendor/module/version fields.
TEST_F(CanSMTest, GetVersionInfoFillsFields) {
  Std_VersionInfoType info;

  CanSM_GetVersionInfo(&info);
  EXPECT_EQ(STD_VENDOR_ID_AS, info.VendorId);
  EXPECT_EQ(MODULE_ID_CANSM, info.ModuleId);
  EXPECT_EQ(4u, info.SwMajorVersion);
  EXPECT_EQ(0u, info.SwMinorVersion);
  EXPECT_EQ(0u, info.SwPatchVersion);
}

// Spec: SRS_BSW_00323 / SWS_CanSM_00360: null pointer arguments are rejected.
TEST_F(CanSMTest, NullPointersAreRejected) {
  InitializeAndReachNoCom();
  EXPECT_EQ(E_NOT_OK, CanSM_GetCurrentComMode(NET0, NULL));
  EXPECT_EQ(E_NOT_OK, CanSM_GetBusoff_Substate(NET0, NULL));
  CanSM_GetVersionInfo(NULL);
}

// Spec: SWS_CanSM_00658/00660: DeInit is rejected until all networks are in
// NO_COM and then makes the APIs unavailable again.
TEST_F(CanSMTest, DeInitRejectedBeforeNoComAndSucceedsAfter) {
  Initialize();
  CanSM_DeInit();
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));

  EnterNoCom(NET0);
  CanSM_DeInit();
  EXPECT_EQ(E_NOT_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
}

// Spec: SWS_CanSM_00266: each network owns its own state machine and bus-off.
TEST_F(CanSMTest, MultipleNetworksAreIndependent) {
  ComM_ModeType mode0 = COMM_NO_COMMUNICATION;
  ComM_ModeType mode1 = COMM_FULL_COMMUNICATION;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET1, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);

  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode0));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET1, &mode1));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode0);
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode1);

  CanSM_ControllerBusOff(1u);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode0));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode0);
  EXPECT_EQ(1u, s_DemCalls[1u]);
  EXPECT_EQ(0u, s_DemCalls[0u]);
}

// Spec: SWS_CanSM_00464/00468/00472/00476: a failed PRE_NOCOM CanIf request
// keeps the substate unchanged and is retried on the next MainFunction.
TEST_F(CanSMTest, PreNoComRetriesFailedCanIfRequests) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;

  FailControllerMode(CAN_CS_STOPPED, E_NOT_OK);
  Initialize();
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
  EXPECT_EQ(0u, s_ComMCalls[0u]);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STOPPED));
  EXPECT_EQ(0u, CountSetControllerMode(0u, CAN_CS_SLEEP));

  ClearCalls();
  FailControllerMode(CAN_CS_STOPPED, E_OK);
  FailControllerMode(CAN_CS_SLEEP, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(0u, s_ComMCalls[0u]);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_SLEEP));
  EXPECT_EQ(0u, CountSetTrcvMode(0u, CANTRCV_TRCVMODE_NORMAL));

  ClearCalls();
  FailControllerMode(CAN_CS_SLEEP, E_OK);
  FailTrcvMode(CANTRCV_TRCVMODE_NORMAL, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(0u, s_ComMCalls[0u]);
  EXPECT_EQ(1u, CountSetTrcvMode(0u, CANTRCV_TRCVMODE_NORMAL));
  EXPECT_EQ(0u, CountSetTrcvMode(0u, CANTRCV_TRCVMODE_STANDBY));

  ClearCalls();
  FailTrcvMode(CANTRCV_TRCVMODE_NORMAL, E_OK);
  FailTrcvMode(CANTRCV_TRCVMODE_STANDBY, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(0u, s_ComMCalls[0u]);
  EXPECT_EQ(1u, CountSetTrcvMode(0u, CANTRCV_TRCVMODE_STANDBY));

  ClearCalls();
  FailTrcvMode(CANTRCV_TRCVMODE_STANDBY, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, s_ComMCalls[0u]);
  EXPECT_EQ(COMM_NO_COMMUNICATION, LastComM(NET0));
}

// Spec: SWS_CanSM_00616/00623/00627/00631: a wakeup request raised during the
// initial PRE_NOCOM transition switches to WUVALIDATION after deinitialization.
TEST_F(CanSMTest, WakeupRequestDuringPreNoComEntersValidation) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;

  Initialize();
  EXPECT_EQ(E_OK, CanSM_StartWakeupSource(NET0));
  RunNmMain(1u);

  EXPECT_EQ(CAN_CS_STARTED, s_ControllerMode[0u]);
  EXPECT_EQ(CANTRCV_TRCVMODE_NORMAL, s_TrcvMode[0u]);
  EXPECT_EQ(0u, s_ComMCalls[0u]);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00623/00627/00631: failed WUVALIDATION CanIf requests keep
// the validation substate and are retried on subsequent MainFunctions.
TEST_F(CanSMTest, WakeupValidationRetriesFailedCanIfRequests) {
  InitializeAndReachNoCom();

  FailTrcvMode(CANTRCV_TRCVMODE_NORMAL, E_NOT_OK);
  EXPECT_EQ(E_OK, CanSM_StartWakeupSource(NET0));
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetTrcvMode(0u, CANTRCV_TRCVMODE_NORMAL));
  EXPECT_EQ(0u, s_SetControllerCalls[0u]);

  ClearCalls();
  FailTrcvMode(CANTRCV_TRCVMODE_NORMAL, E_OK);
  FailControllerMode(CAN_CS_STOPPED, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STOPPED));
  EXPECT_EQ(0u, CountSetControllerMode(0u, CAN_CS_STARTED));

  ClearCalls();
  FailControllerMode(CAN_CS_STOPPED, E_OK);
  FailControllerMode(CAN_CS_STARTED, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STARTED));
  EXPECT_EQ(0u, CountAllSetPdu(0u));

  ClearCalls();
  FailControllerMode(CAN_CS_STARTED, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(CAN_CS_STARTED, s_ControllerMode[0u]);
  EXPECT_EQ(0u, CountAllSetPdu(0u));
}

// Spec: SWS_CanSM_00483/00487/00491/00539: failed PRE_FULLCOM requests keep
// the substate, and the configured passive PDU mode is applied at E_FULL_COM.
TEST_F(CanSMTest, PreFullComRetriesFailedCanIfRequests) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  InitializeAndReachNoCom();

  FailTrcvMode(CANTRCV_TRCVMODE_NORMAL, E_NOT_OK);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetTrcvMode(0u, CANTRCV_TRCVMODE_NORMAL));
  EXPECT_EQ(0u, s_SetControllerCalls[0u]);

  ClearCalls();
  FailTrcvMode(CANTRCV_TRCVMODE_NORMAL, E_OK);
  FailControllerMode(CAN_CS_STOPPED, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STOPPED));
  EXPECT_EQ(0u, CountSetControllerMode(0u, CAN_CS_STARTED));

  ClearCalls();
  FailControllerMode(CAN_CS_STOPPED, E_OK);
  FailControllerMode(CAN_CS_STARTED, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STARTED));
  EXPECT_EQ(0u, CountAllSetPdu(0u));

  ClearCalls();
  FailControllerMode(CAN_CS_STARTED, E_OK);
  FailPduMode(CANIF_ONLINE, E_NOT_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);

  ClearCalls();
  FailPduMode(CANIF_ONLINE, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00647/00649: E_FULL_COM uses CANIF_TX_OFFLINE_ACTIVE when
// the ECU is passive.
TEST_F(CanSMTest, PassiveEcuEntersFullComWithTxOfflineActive) {
  InitializeAndReachNoCom();
  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(TRUE));
  ClearCalls();

  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE_ACTIVE));
  EXPECT_EQ(0u, CountSetPdu(0u, CANIF_ONLINE));
}

// Spec: SWS_CanSM_00434/00538: a failed E_FULL_TO_SILENT PDU request leaves
// the network in FULL_COM and does not notify ComM.
TEST_F(CanSMTest, FullToSilentRetriesFailedPduRequest) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  EnterFullCom(NET0);
  ClearCalls();
  FailPduMode(CANIF_TX_OFFLINE, E_NOT_OK);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_SILENT_COMMUNICATION));
  RunNmMain(1u);

  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
  EXPECT_EQ(COMM_FULL_COMMUNICATION, LastComM(NET0));

  ClearCalls();
  FailPduMode(CANIF_TX_OFFLINE, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, LastComM(NET0));
}

// Spec: SWS_CanSM_00550/00647/00649: SILENT_TO_FULL honors passive mode and
// retries a failed PDU request in the next MainFunction.
TEST_F(CanSMTest, SilentToFullComHonorsPassiveModeAndRetries) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  EnterSilentCom(NET0);
  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(TRUE));
  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE_ACTIVE));
  EXPECT_EQ(0u, CountSetPdu(0u, CANIF_ONLINE));

  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_SetEcuPassive(FALSE));
  FailPduMode(CANIF_ONLINE, E_NOT_OK);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_SILENT_COMMUNICATION));
  RunNmMain(1u);
  ClearCalls();
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_FULL_COMMUNICATION));
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);

  ClearCalls();
  FailPduMode(CANIF_ONLINE, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00508/00509/00516: failed CanIf calls during bus-off
// recovery keep the BSM in its recovery substate until a retry succeeds.
TEST_F(CanSMTest, BusOffRecoveryRetriesFailedCanIfRequests) {
  CanSM_BusOffRecoveryStateType bor = CANSM_BOR_IDLE;

  EnterFullCom(NET0);
  ClearCalls();
  FailPduMode(CANIF_OFFLINE, E_NOT_OK);
  FailControllerMode(CAN_CS_STARTED, E_NOT_OK);
  CanSM_ControllerBusOff(0u);
  ClearCalls();
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_OFFLINE));
  EXPECT_EQ(0u, CountSetControllerMode(0u, CAN_CS_STOPPED));
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STARTED));
  EXPECT_EQ(CANSM_BSWM_BUS_OFF, LastBswM(NET0));
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_S_RESTART_CC, bor);

  ClearCalls();
  FailPduMode(CANIF_OFFLINE, E_OK);
  FailControllerMode(CAN_CS_STARTED, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STARTED));

  FailPduMode(CANIF_ONLINE, E_NOT_OK);
  RunNmMain(L1_CYCLES);
  EXPECT_EQ(2u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_S_BUS_OFF_RECOVERY_L1, bor);

  ClearCalls();
  FailPduMode(CANIF_ONLINE, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, LastComM(NET0));

  ClearCalls();
  FailControllerMode(CAN_CS_STOPPED, E_NOT_OK);
  FailControllerMode(CAN_CS_STARTED, E_NOT_OK);
  CanSM_ControllerBusOff(0u);
  ClearCalls();
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STOPPED));
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STARTED));
  EXPECT_EQ(E_OK, CanSM_GetBusoff_Substate(NET0, &bor));
  EXPECT_EQ(CANSM_S_RESTART_CC, bor);

  ClearCalls();
  FailControllerMode(CAN_CS_STOPPED, E_OK);
  FailControllerMode(CAN_CS_STARTED, E_OK);
  RunNmMain(1u);
  RunNmMain(L2_CYCLES);
  EXPECT_EQ(COMM_FULL_COMMUNICATION, LastComM(NET0));
}

// Spec: SWS_CanSM_00584/00655: failed CanIf calls during TX timeout recovery
// keep the exception substate until the next successful retry.
TEST_F(CanSMTest, TxTimeoutRecoveryRetriesFailedCanIfRequests) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;

  EnterFullCom(NET0);
  RunNmMain(TX_ENSURED_CYCLES);
  ClearCalls();

  FailPduMode(CANIF_OFFLINE, E_NOT_OK);
  CanSM_TxTimeoutException(0u);
  ClearCalls();
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_OFFLINE));
  EXPECT_EQ(0u, s_SetControllerCalls[0u]);

  ClearCalls();
  FailPduMode(CANIF_OFFLINE, E_OK);
  FailControllerMode(CAN_CS_STOPPED, E_NOT_OK);
  CanSM_TxTimeoutException(0u);
  ClearCalls();
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STOPPED));
  EXPECT_EQ(0u, CountSetControllerMode(0u, CAN_CS_STARTED));

  ClearCalls();
  FailControllerMode(CAN_CS_STOPPED, E_OK);
  FailControllerMode(CAN_CS_STARTED, E_NOT_OK);
  CanSM_TxTimeoutException(0u);
  ClearCalls();
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetControllerMode(0u, CAN_CS_STARTED));
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_OFFLINE));

  ClearCalls();
  FailControllerMode(CAN_CS_STARTED, E_OK);
  CanSM_TxTimeoutException(0u);
  ClearCalls();
  RunNmMain(1u);
  FailPduMode(CANIF_ONLINE, E_NOT_OK);
  RunNmMain(TX_RECOVERY_CYCLES);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);

  ClearCalls();
  FailPduMode(CANIF_ONLINE, E_OK);
  RunNmMain(1u);
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_ONLINE));
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_FULL_COMMUNICATION, mode);
}

// Spec: SWS_CanSM_00649/00650: SetEcuPassive returns E_NOT_OK when CanIf
// cannot read or write the current PDU mode.
TEST_F(CanSMTest, SetEcuPassiveReportsCanIfFailures) {
  EnterFullCom(NET0);
  ClearCalls();

  s_GetPduResult = E_NOT_OK;
  EXPECT_EQ(E_NOT_OK, CanSM_SetEcuPassive(TRUE));
  EXPECT_EQ(0u, CountAllSetPdu(0u));

  ClearCalls();
  s_GetPduResult = E_OK;
  FailPduMode(CANIF_TX_OFFLINE_ACTIVE, E_NOT_OK);
  EXPECT_EQ(E_NOT_OK, CanSM_SetEcuPassive(TRUE));
  EXPECT_EQ(1u, CountSetPdu(0u, CANIF_TX_OFFLINE_ACTIVE));
}

// Spec: SWS_CanSM_00508/00541: bus-off in SILENT_COM reports the event and
// returns to SILENT_COM, or to PRE_NOCOM when NO_COM is requested.
TEST_F(CanSMTest, BusOffInSilentComRecoversToRequestedMode) {
  ComM_ModeType mode = COMM_FULL_COMMUNICATION;

  EnterSilentCom(NET0);
  CanSM_ControllerBusOff(0u);
  RunNmMain(1u);
  EXPECT_EQ(CANSM_BSWM_BUS_OFF, LastBswM(NET0));
  EXPECT_EQ(DEM_EVENT_STATUS_PREFAILED, s_LastDemStatus[0u]);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);

  RunNmMain(2u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_SILENT_COMMUNICATION, mode);
  EXPECT_EQ(CANSM_BSWM_SILENT_COMMUNICATION, LastBswM(NET0));

  CanSM_ControllerBusOff(0u);
  EXPECT_EQ(E_OK, CanSM_RequestComMode(NET0, COMM_NO_COMMUNICATION));
  RunNmMain(1u);
  RunNmMain(2u);
  RunNmMain(1u);
  EXPECT_EQ(E_OK, CanSM_GetCurrentComMode(NET0, &mode));
  EXPECT_EQ(COMM_NO_COMMUNICATION, mode);
  EXPECT_EQ(COMM_NO_COMMUNICATION, LastComM(NET0));
}

// Spec: SWS_CanSM_00190/00412: bus-off and TX-timeout indications received in
// NOT_INITIALIZED do not change the PDU mode. PN callbacks only forward the
// configured network and have no runtime state side effect.
TEST_F(CanSMTest, EventIndicationsBeforeInitDoNotChangePduMode) {
  CanSM_ControllerBusOff(0u);
  CanSM_TxTimeoutException(NET0);
  CanSM_ControllerModeIndication(0u, CAN_CS_STARTED);
  CanSM_TransceiverModeIndication(0u, CANTRCV_TRCVMODE_NORMAL);
  CanSM_ClearTrcvWufFlagIndication(0u);
  CanSM_CheckTransceiverWakeFlagIndication(0u);
  CanSM_ConfirmPnAvailability(0u);
  CanSM_ConfirmCtrlPnAvailability(0u);
  CanSM_DeInit();

  EXPECT_EQ(0u, CountAllSetPdu(0u));
  EXPECT_EQ(2u, s_PnConfirmCalls[0u]);
}

// Spec: SWS_CanSM_00370/00372/00612/00620: invalid network handles are
// rejected by all public APIs that carry a NetworkHandleType.
TEST_F(CanSMTest, InvalidNetworkHandlesAreRejected) {
  ComM_ModeType mode = COMM_NO_COMMUNICATION;
  CanSM_BusOffRecoveryStateType bor = CANSM_BOR_IDLE;

  InitializeAndReachNoCom();
  EXPECT_EQ(E_NOT_OK, CanSM_RequestComMode(INVALID_NETWORK, COMM_FULL_COMMUNICATION));
  EXPECT_EQ(E_NOT_OK, CanSM_GetCurrentComMode(INVALID_NETWORK, &mode));
  EXPECT_EQ(E_NOT_OK, CanSM_StartWakeupSource(INVALID_NETWORK));
  EXPECT_EQ(E_NOT_OK, CanSM_StopWakeupSource(INVALID_NETWORK));
  EXPECT_EQ(E_NOT_OK, CanSM_GetBusoff_Substate(INVALID_NETWORK, &bor));
  CanSM_TxTimeoutException(INVALID_NETWORK);
  EXPECT_EQ(0u, CountAllSetPdu(0u));
}

// Spec: SWS_CanSM_00091-style BOR reporting: bus-off substate reporting is
// rejected in substates that are not part of bus-off recovery.
TEST_F(CanSMTest, GetBusoffSubstateRejectedInTxTimeoutException) {
  CanSM_BusOffRecoveryStateType bor = CANSM_BOR_IDLE;

  EnterFullCom(NET0);
  RunNmMain(TX_ENSURED_CYCLES);
  CanSM_TxTimeoutException(0u);
  RunNmMain(1u);

  EXPECT_EQ(E_NOT_OK, CanSM_GetBusoff_Substate(NET0, &bor));
}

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
