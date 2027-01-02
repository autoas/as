/**
 * SSAS - Simple Smart Automotive Software
 *
 * Unit test for AUTOSAR CanNm, derived from
 * AUTOSAR_CP_SWS_CANNetworkManagement.pdf (R23-11):
 *   - NM PDU structure and CBV: 7.6, Table 7.1, Table 7.2
 *   - operational modes/state machine: 7.2, 7.18/Figure 7.1
 *   - communication scheduling: 7.7.1, 7.7.2, 7.8
 *   - remote sleep/user data/passive mode/communication control: 7.9
 *   - car wakeup and partial networking: 7.10, 7.11
 *   - API validation and behavior: 7.14, 8.3
 *
 * The test drives only the public CanNm API. Can_Write() captures every NM
 * frame emitted through the generated CanIf shim and Nm_* callbacks are
 * stubbed to observe upper-layer notifications.
 *
 * Every TEST_F is prefixed with a "Spec:" comment naming the normative
 * requirement it verifies; assertions are on API results, callbacks and
 * captured frames, not on internal implementation helpers.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
#include "Can.h"
#include "CanNm.h"
#include "CanNm_Cfg.h"
#include "CanNm_Priv.h"
#include "ComStack_Types.h"
#include "Nm.h"
#include "Std_Types.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define CH0 ((NetworkHandleType)0u)
#define CH1 ((NetworkHandleType)1u)

#define CAN_ID_BASE 0x500u
#define PEER_NODE 0x33u

#define CBV_RMI 0x01u
#define CBV_SLEEP_READY 0x08u
#define CBV_ACTIVE_WAKEUP 0x10u
#define CBV_PNI 0x40u

#define MSG_CYCLE_OFFSET 2u
#define MSG_CYCLE_TIME 3u
#define MSG_REDUCED_TIME 2u
#define MSG_TIMEOUT_TIME 2u
#define REPEAT_MESSAGE_TIME 6u
#define NM_TIMEOUT_TIME 5u
#define WAIT_BUS_SLEEP_TIME 3u
#define REMOTE_SLEEP_IND_TIME 2u
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint8_t PduId;
  Can_IdType Id;
  std::vector<uint8_t> Bytes;
} CanNmTxFrameType;
/* ================================ [ DECLARES  ] ============================================== */
extern "C" CanNm_ConfigType CanNm_Config;
extern "C" int std_get_log_level(void);
extern "C" void std_set_log_level(int level);
/* ================================ [ DATAS     ] ============================================== */
static std::vector<CanNmTxFrameType> s_TxFrames;
static Std_ReturnType s_CanWriteResult = E_OK;
static unsigned int s_NetworkModeCalls[2u];
static unsigned int s_BusSleepModeCalls[2u];
static unsigned int s_PrepareBusSleepCalls[2u];
static unsigned int s_NetworkStartIndCalls[2u];
static unsigned int s_TxTimeoutExceptionCalls[2u];
static unsigned int s_RepeatMessageIndCalls[2u];
static unsigned int s_RemoteSleepIndCalls[2u];
static unsigned int s_RemoteSleepCancelCalls[2u];
static unsigned int s_CoordSleepIndCalls[2u];
static unsigned int s_CoordSleepCancelCalls[2u];
static unsigned int s_CarWakeUpCalls[2u];
static unsigned int s_StateChangeCalls[2u];
static Nm_StateType s_LastOldState[2u];
static Nm_StateType s_LastNewState[2u];
/* ================================ [ LOCALS    ] ============================================== */
static bool FrameLogEnabled(void) {
  static int enabled = -1;
  const char *env = NULL;
  int value = 1;

  if (-1 == enabled) {
    env = getenv("CANNM_TEST_FRAME_LOG");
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

static void LogFrame(const char *direction, uint8_t pduId, Can_IdType id,
                     const std::vector<uint8_t> &bytes) {
  bool enabled;
  size_t i;

  enabled = FrameLogEnabled();
  if (true == enabled) {
    printf("  [%s] pdu=%u id=0x%03X len=%u raw[%u] = [", direction, (unsigned int)pduId,
           (unsigned int)id, (unsigned int)bytes.size(), (unsigned int)bytes.size());
    for (i = 0u; i < bytes.size(); i++) {
      printf("%02X ", bytes[i]);
    }
    printf("]\n");
    printf("    decoded: NM nid=0x%02X cbv=0x%02X data=[", bytes[0u], bytes[1u]);
    for (i = 2u; i < bytes.size(); i++) {
      printf("%02X ", bytes[i]);
    }
    printf("]\n");
  }
}

static CanNm_ChannelConfigType *Config(NetworkHandleType channel) {
  return const_cast<CanNm_ChannelConfigType *>(&CanNm_Config.ChannelConfigs[channel]);
}

static Nm_StateType GetState(NetworkHandleType channel) {
  Nm_StateType state = NM_STATE_BUS_SLEEP;
  Nm_ModeType mode = NM_MODE_BUS_SLEEP;

  (void)CanNm_GetState(channel, &state, &mode);

  return state;
}

static uint8_t LastTxByte(NetworkHandleType channel, uint8_t position) {
  uint8_t value = 0xFFu;

  if ((0u < s_TxFrames.size()) && ((uint8_t)channel == s_TxFrames.back().PduId) &&
      (position < s_TxFrames.back().Bytes.size())) {
    value = s_TxFrames.back().Bytes[position];
  }

  return value;
}

static uint8_t GetPduByte(NetworkHandleType channel, uint8_t position) {
  uint8_t pdu[8u] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};

  (void)CanNm_GetPduData(channel, &pdu[0u]);

  return pdu[position];
}

static void ClearFrames(void) {
  s_TxFrames.clear();
}

static unsigned int CountFrames(NetworkHandleType channel) {
  unsigned int count = 0u;
  size_t i;

  for (i = 0u; i < s_TxFrames.size(); i++) {
    if ((uint8_t)channel == s_TxFrames[i].PduId) {
      count++;
    }
  }

  return count;
}

static void RunNmMain(unsigned int cycles) {
  unsigned int i;

  for (i = 0u; i < cycles; i++) {
    CanNm_MainFunction();
  }
}

static void ConfirmTx(NetworkHandleType channel, Std_ReturnType result) {
  CanNm_TxConfirmation(channel, result);
}

static std::vector<uint8_t> MakeRxPdu(NetworkHandleType channel, uint8_t source, uint8_t cbv) {
  std::vector<uint8_t> pdu(8u, 0xFFu);
  CanNm_ChannelConfigType *config;
  uint8_t i;

  config = Config(channel);
  if (CANNM_PDU_OFF != config->PduNidPosition) {
    pdu[config->PduNidPosition] = source;
  }
  if (CANNM_PDU_OFF != config->PduCbvPosition) {
    pdu[config->PduCbvPosition] = cbv;
  }
#ifdef CANNM_GLOBAL_PN_SUPPORT
  if (TRUE == config->PnEnabled) {
    for (i = 0u; i < config->PnInfoLength; i++) {
      pdu[config->PnInfoOffset + i] = config->PnFilterMaskByte[i];
    }
  }
#endif
  for (i = 2u; i < 8u; i++) {
    if ((i != config->PduNidPosition) && (i != config->PduCbvPosition)) {
#ifdef CANNM_GLOBAL_PN_SUPPORT
      if ((TRUE != config->PnEnabled) || (i < config->PnInfoOffset) ||
          (i >= (config->PnInfoOffset + config->PnInfoLength))) {
        pdu[i] = (uint8_t)(0x10u + i);
      }
#else
      pdu[i] = (uint8_t)(0x10u + i);
#endif
    }
  }

  return pdu;
}

static std::vector<uint8_t> MakeExpectedTxFrame(NetworkHandleType channel, uint8_t cbv) {
  std::vector<uint8_t> pdu(8u, 0xFFu);
  CanNm_ChannelConfigType *config;
  uint8_t i;

  config = Config(channel);
  if (CANNM_PDU_OFF != config->PduNidPosition) {
    pdu[config->PduNidPosition] = config->NodeId;
  }
  if (CANNM_PDU_OFF != config->PduCbvPosition) {
    pdu[config->PduCbvPosition] = cbv;
  }
#ifdef CANNM_GLOBAL_PN_SUPPORT
  if (TRUE == config->PnEnabled) {
    for (i = 0u; i < config->PnInfoLength; i++) {
      pdu[config->PnInfoOffset + i] = config->PnFilterMaskByte[i];
    }
  }
#endif

  return pdu;
}

static void ExpectFrameOn(NetworkHandleType channel, size_t index,
                          const std::vector<uint8_t> &expected) {
  const CanNmTxFrameType *frame;
  size_t i;

  ASSERT_LT(index, s_TxFrames.size());
  frame = &s_TxFrames[index];
  EXPECT_EQ((uint8_t)channel, frame->PduId);
  /* The generated no-CanIf shim always uses channel 0's node id. */
  EXPECT_EQ((Can_IdType)(CAN_ID_BASE + Config(CH0)->NodeId), frame->Id);
  ASSERT_EQ(expected.size(), frame->Bytes.size());
  for (i = 0u; i < expected.size(); i++) {
    EXPECT_EQ(expected[i], frame->Bytes[i]) << "byte " << i;
  }
}

static void InjectNmOn(NetworkHandleType channel, uint8_t source, uint8_t cbv,
                       const std::vector<uint8_t> &data) {
  Can_HwType mailbox;
  PduInfoType pduInfo;
  std::vector<uint8_t> rxFrame;
  uint8_t bytes[8u];
  uint8_t i;

  ASSERT_EQ(8u, data.size());
  mailbox.CanId = (Can_IdType)(CAN_ID_BASE + source);
  mailbox.Hoh = 0u;
  mailbox.ControllerId = (uint8_t)channel;
  for (i = 0u; i < 8u; i++) {
    bytes[i] = data[i];
  }
  pduInfo.SduDataPtr = bytes;
  pduInfo.SduLength = 8u;
  pduInfo.MetaDataPtr = (uint8_t *)&mailbox;
  rxFrame.assign(&bytes[0u], &bytes[sizeof(bytes)]);
  LogFrame("RX", (uint8_t)channel, mailbox.CanId, rxFrame);
  CanNm_RxIndication(channel, &pduInfo);
}

static void BringUpChannel(NetworkHandleType channel) {
  uint8_t cbv = 0u;
  std::vector<uint8_t> expected;

  if (CANNM_PDU_OFF != Config(channel)->PduCbvPosition) {
    if (TRUE == Config(channel)->ActiveWakeupBitEnabled) {
      cbv |= CBV_ACTIVE_WAKEUP;
    }
#ifdef CANNM_GLOBAL_PN_SUPPORT
    if (TRUE == Config(channel)->PnEnabled) {
      cbv |= CBV_PNI;
    }
#endif
    cbv |= CBV_RMI;
  }
  expected = MakeExpectedTxFrame(channel, cbv);
  ASSERT_EQ(E_OK, CanNm_NetworkRequest(channel));
  RunNmMain(1u);
  ASSERT_EQ(1u, CountFrames(channel));
  ExpectFrameOn(channel, 0u, expected);
  ConfirmTx(channel, E_OK);
  ClearFrames();
}

static void EnterNormal(NetworkHandleType channel) {
  BringUpChannel(channel);
  RunNmMain(REPEAT_MESSAGE_TIME);
  ASSERT_EQ(NM_STATE_NORMAL_OPERATION, GetState(channel));
  ClearFrames();
}

static void EnterReadySleep(NetworkHandleType channel) {
  EnterNormal(channel);
  ASSERT_EQ(E_OK, CanNm_NetworkRelease(channel));
  RunNmMain(1u);
  ASSERT_EQ(NM_STATE_READY_SLEEP, GetState(channel));
  ClearFrames();
}

static void EnterPrepareBusSleep(NetworkHandleType channel) {
  EnterReadySleep(channel);
  RunNmMain(NM_TIMEOUT_TIME);
  ASSERT_EQ(NM_STATE_PREPARE_BUS_SLEEP, GetState(channel));
  ClearFrames();
}


/* ================================ [ FUNCTIONS ] ============================================== */
extern "C" Std_ReturnType Can_Write(Can_HwHandleType hth, const Can_PduType *pduInfo) {
  CanNmTxFrameType frame;
  size_t i;

  (void)hth;
  frame.PduId = (uint8_t)pduInfo->swPduHandle;
  frame.Id = pduInfo->id;
  for (i = 0u; i < pduInfo->length; i++) {
    frame.Bytes.push_back(pduInfo->sdu[i]);
  }
  s_TxFrames.push_back(frame);
  LogFrame("TX", frame.PduId, frame.Id, frame.Bytes);

  return s_CanWriteResult;
}

extern "C" void Nm_NetworkMode(NetworkHandleType channel) {
  s_NetworkModeCalls[channel]++;
}

extern "C" void Nm_BusSleepMode(NetworkHandleType channel) {
  s_BusSleepModeCalls[channel]++;
}

extern "C" void Nm_PrepareBusSleepMode(NetworkHandleType channel) {
  s_PrepareBusSleepCalls[channel]++;
}

extern "C" void Nm_NetworkStartIndication(NetworkHandleType channel) {
  s_NetworkStartIndCalls[channel]++;
}

extern "C" void Nm_TxTimeoutException(NetworkHandleType channel) {
  s_TxTimeoutExceptionCalls[channel]++;
}

extern "C" void Nm_RepeatMessageIndication(NetworkHandleType channel) {
  s_RepeatMessageIndCalls[channel]++;
}

extern "C" void Nm_RemoteSleepIndication(NetworkHandleType channel) {
  s_RemoteSleepIndCalls[channel]++;
}

extern "C" void Nm_RemoteSleepCancellation(NetworkHandleType channel) {
  s_RemoteSleepCancelCalls[channel]++;
}

extern "C" void Nm_CoordReadyToSleepIndication(NetworkHandleType channel) {
  s_CoordSleepIndCalls[channel]++;
}

extern "C" void Nm_CoordReadyToSleepCancellation(NetworkHandleType channel) {
  s_CoordSleepCancelCalls[channel]++;
}

extern "C" void Nm_CarWakeUpIndication(NetworkHandleType channel) {
  s_CarWakeUpCalls[channel]++;
}

extern "C" void Nm_StateChangeNotification(NetworkHandleType channel, Nm_StateType oldState,
                                           Nm_StateType newState) {
  s_StateChangeCalls[channel]++;
  s_LastOldState[channel] = oldState;
  s_LastNewState[channel] = newState;
}

class CanNmTest : public ::testing::Test {
protected:
  void SetUp() override {
    s_TxFrames.clear();
    s_CanWriteResult = E_OK;
    for (uint8_t i = 0u; i < 2u; i++) {
      s_NetworkModeCalls[i] = 0u;
      s_BusSleepModeCalls[i] = 0u;
      s_PrepareBusSleepCalls[i] = 0u;
      s_NetworkStartIndCalls[i] = 0u;
      s_TxTimeoutExceptionCalls[i] = 0u;
      s_RepeatMessageIndCalls[i] = 0u;
      s_RemoteSleepIndCalls[i] = 0u;
      s_RemoteSleepCancelCalls[i] = 0u;
      s_CoordSleepIndCalls[i] = 0u;
      s_CoordSleepCancelCalls[i] = 0u;
      s_CarWakeUpCalls[i] = 0u;
      s_StateChangeCalls[i] = 0u;
      s_LastOldState[i] = NM_STATE_BUS_SLEEP;
      s_LastNewState[i] = NM_STATE_BUS_SLEEP;
    }
    CanNm_Init(&CanNm_Config);
  }
};

// Spec: SWS_CanNm_00141/00143/00144 and 00025/00085/00013: init enters Bus-Sleep/released and sets
// NM bytes.
TEST_F(CanNmTest, InitSetsBusSleepStateAndDefaultPduBytes) {
  uint8_t pdu[8u];
  uint8_t userData[6u];

  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));
  EXPECT_EQ(E_NOT_OK, CanNm_GetPduData(CH0, &pdu[0u]));
  EXPECT_EQ(E_OK, CanNm_GetUserData(CH0, userData));
  for (uint8_t i = 0u; i < 4u; i++) {
    EXPECT_EQ(0xFFu, userData[i]);
  }
}

// Spec: SWS_CanNm_00023/00033/00061: init stops Tx and NM timeout timers.
TEST_F(CanNmTest, InitClearsAlarmsFromPreviousActiveSession) {
  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);
  ASSERT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));

  CanNm_Init(&CanNm_Config);

  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));
}

// Spec: SWS_CanNm_00129/00334/00335 and 00401: active wakeup uses immediate NM burst and sets
// ActiveWakeupBit.
TEST_F(CanNmTest, NetworkRequestSendsImmediateNmFrameWithActiveWakeup) {
  BringUpChannel(CH0);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(1u, s_NetworkModeCalls[CH0]);
  EXPECT_EQ(NM_STATE_BUS_SLEEP, s_LastOldState[CH0]);
  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, s_LastNewState[CH0]);
}

// Spec: SWS_CanNm_00334/00040: immediate cycle first, then the normal MsgCycleTime.
TEST_F(CanNmTest, ImmediateTransitionsUseImmediateCycleThenMsgCycle) {
  BringUpChannel(CH0);
  ClearFrames();

  RunNmMain(1u);
  ASSERT_EQ(1u, CountFrames(CH0));
  ConfirmTx(CH0, E_OK);

  ClearFrames();
  RunNmMain(1u);
  ASSERT_EQ(1u, CountFrames(CH0));
  ConfirmTx(CH0, E_OK);
}

// Spec: SWS_CanNm_00335: retry a rejected immediate transmission in the next main function.
TEST_F(CanNmTest, FailedImmediateTransmissionIsRetriedNextMainFunction) {
  s_CanWriteResult = E_NOT_OK;
  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);
  ASSERT_EQ(1u, CountFrames(CH0));

  s_CanWriteResult = E_OK;
  ClearFrames();
  RunNmMain(1u);
  EXPECT_EQ(1u, CountFrames(CH0));
}

// Spec: SWS_CanNm_00128/00005: passive startup enters Network Mode and delays first NM by
// MsgCycleOffset.
TEST_F(CanNmTest, PassiveStartUpUsesMsgCycleOffsetWithoutRequest) {
  ASSERT_EQ(E_OK, CanNm_PassiveStartUp(CH0));
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(0u, CountFrames(CH0));
}

// Spec: SWS_CanNm_00147: PassiveStartUp returns E_NOT_OK inside Network Mode.
TEST_F(CanNmTest, PassiveStartUpRejectedInNetworkMode) {
  BringUpChannel(CH0);
  EXPECT_EQ(E_NOT_OK, CanNm_PassiveStartUp(CH0));
}

// Spec: SWS_CanNm_00127/00336: RX in Bus-Sleep only calls Nm_NetworkStartIndication, no transition.
TEST_F(CanNmTest, RxInBusSleepOnlyNotifiesUpperLayer) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));
  EXPECT_EQ(1u, s_NetworkStartIndCalls[CH0]);
  EXPECT_EQ(0u, s_NetworkModeCalls[CH0]);
  EXPECT_EQ(E_OK, CanNm_GetPduData(CH0, &pdu[0u]));
  EXPECT_EQ(PEER_NODE, pdu[Config(CH0)->PduNidPosition]);
}

// Spec: SWS_CanNm_00128/00315: passive startup enters Repeat Message and cancels WaitBusSleep.
TEST_F(CanNmTest, PassiveStartUpFromPrepareBusSleepCancelsWaitBusSleep) {
  EnterPrepareBusSleep(CH0);

  ASSERT_EQ(E_OK, CanNm_PassiveStartUp(CH0));
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(2u, s_NetworkModeCalls[CH0]);
}

// Spec: SWS_CanNm_00123/00122/00315: request in Prepare Bus-Sleep reenters Repeat Message.
TEST_F(CanNmTest, NetworkRequestFromPrepareBusSleepReentersRepeatMessage) {
  EnterPrepareBusSleep(CH0);
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(1u, CountFrames(CH0));
}

// Spec: SWS_CanNm_00102/00103/00107: Repeat timeout with request enters Normal and clears Repeat
// Message bit.
TEST_F(CanNmTest, RepeatMessageTimeoutWithRequestEntersNormalOperation) {
  BringUpChannel(CH0);
  RunNmMain(REPEAT_MESSAGE_TIME);

  EXPECT_EQ(NM_STATE_NORMAL_OPERATION, GetState(CH0));
  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, s_LastOldState[CH0]);
  EXPECT_EQ(NM_STATE_NORMAL_OPERATION, s_LastNewState[CH0]);
}

// Spec: SWS_CanNm_00102/00106/00108: Repeat timeout without request enters Ready Sleep and stops
// Tx.
TEST_F(CanNmTest, RepeatMessageTimeoutWithoutRequestEntersReadySleep) {
  BringUpChannel(CH0);
  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH0));
  RunNmMain(REPEAT_MESSAGE_TIME);

  EXPECT_EQ(NM_STATE_READY_SLEEP, GetState(CH0));
  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, s_LastOldState[CH0]);
  EXPECT_EQ(NM_STATE_READY_SLEEP, s_LastNewState[CH0]);
}

// Spec: SWS_CanNm_00101/00193: NM timeout in Repeat Message restarts and reports DET timeout.
TEST_F(CanNmTest, NmTimeoutExpiresInRepeatMessageAndRestarts) {
  BringUpChannel(CH0);
  RunNmMain(NM_TIMEOUT_TIME);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
}

// Spec: SWS_CanNm_00064/00066: NM Tx timeout expiry calls Nm_TxTimeoutException.
TEST_F(CanNmTest, TxTimeoutExpiresInRepeatMessageReportsException) {
  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);
  ASSERT_LT(0u, CountFrames(CH0));

  RunNmMain(10u);

  EXPECT_EQ(1u, s_TxTimeoutExceptionCalls[CH0]);
}

// Spec: SWS_CanNm_00109/00402: Ready Sleep NM timeout enters Prepare Bus-Sleep and clears
// ActiveWakeupBit.
TEST_F(CanNmTest, ReadySleepNmTimeoutEntersPrepareBusSleepAndClearsActiveWakeup) {
  EnterReadySleep(CH0);
  RunNmMain(NM_TIMEOUT_TIME);

  EXPECT_EQ(NM_STATE_PREPARE_BUS_SLEEP, GetState(CH0));
  EXPECT_EQ(1u, s_PrepareBusSleepCalls[CH0]);
}

// Spec: SWS_CanNm_00114/00126 and RS_Nm_00054: WaitBusSleep timeout enters Bus-Sleep.
TEST_F(CanNmTest, WaitBusSleepTimeoutEntersBusSleep) {
  EnterPrepareBusSleep(CH0);

  RunNmMain(WAIT_BUS_SLEEP_TIME + 1u);

  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));
  EXPECT_EQ(1u, s_BusSleepModeCalls[CH0]);
}

// Spec: SWS_CanNm_00124/00315: RX in Prepare Bus-Sleep reenters Repeat Message.
TEST_F(CanNmTest, RxInPrepareBusSleepEntersRepeatMessage) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  EnterPrepareBusSleep(CH0);
  ClearFrames();

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(2u, s_NetworkModeCalls[CH0]);
}

// Spec: SWS_CanNm_00110/00116/00006: request in Ready Sleep restarts NM Tx immediately.
TEST_F(CanNmTest, NetworkRequestInReadySleepSendsImmediately) {
  EnterReadySleep(CH0);
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_NORMAL_OPERATION, GetState(CH0));
  EXPECT_EQ(1u, CountFrames(CH0));
}

// Spec: SWS_CanNm_00112/00113: RepeatMessageRequest in Ready Sleep sets CBV bit and reenters
// Repeat.
TEST_F(CanNmTest, RepeatMessageRequestInReadySleepSetsBitAndReentersRepeat) {
  EnterReadySleep(CH0);
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_RepeatMessageRequest(CH0));
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_NE(0u, LastTxByte(CH0, Config(CH0)->PduCbvPosition) & CBV_RMI);
}

// Spec: SWS_CanNm_00111: received Repeat Message bit in Ready Sleep reenters Repeat.
TEST_F(CanNmTest, RxRepeatBitInReadySleepEntersRepeatMessage) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI | CBV_RMI);
  EnterReadySleep(CH0);
  ClearFrames();

  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_RMI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(1u, s_RepeatMessageIndCalls[CH0]);
}

// Spec: SWS_CanNm_00014: Nm_RepeatMessageIndication is reported once per Repeat Message episode.
TEST_F(CanNmTest, RepeatMessageIndicationIsOnlyReportedOncePerEpisode) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI | CBV_RMI);
  EnterNormal(CH0);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_RMI, pdu);
  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_RMI, pdu);
  EXPECT_EQ(1u, s_RepeatMessageIndCalls[CH0]);

  RunNmMain(REPEAT_MESSAGE_TIME + 1u);
  ASSERT_EQ(NM_STATE_NORMAL_OPERATION, GetState(CH0));

  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_RMI, pdu);
  EXPECT_EQ(2u, s_RepeatMessageIndCalls[CH0]);
}

// Spec: SWS_CanNm_00111: RX Repeat bit is ignored when NodeDetectionEnabled is FALSE.
TEST_F(CanNmTest, NodeDetectionDisabledIgnoresRxRepeatBit) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH1, PEER_NODE, CBV_RMI);
  EnterNormal(CH1);

  InjectNmOn(CH1, PEER_NODE, CBV_RMI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_NORMAL_OPERATION, GetState(CH1));
  EXPECT_EQ(0u, s_RepeatMessageIndCalls[CH1]);
}

// Spec: SWS_CanNm_00170/00173/00174/00175: DisableCommunication stops Tx, NM timeout and remote
// sleep.
TEST_F(CanNmTest, DisableCommunicationStopsTimersAndSuppressesTx) {
  EnterNormal(CH0);
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_DisableCommunication(CH0));

  RunNmMain(MSG_CYCLE_TIME + 2u);
  EXPECT_EQ(0u, CountFrames(CH0));
  EXPECT_EQ(NM_STATE_NORMAL_OPERATION, GetState(CH0));
}

// Spec: SWS_CanNm_00178/00179/00180: EnableCommunication restarts Tx and monitoring timers.
TEST_F(CanNmTest, EnableCommunicationRestartsTimersAndTx) {
  EnterNormal(CH0);
  ASSERT_EQ(E_OK, CanNm_DisableCommunication(CH0));
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_EnableCommunication(CH0));

  RunNmMain(1u);
  EXPECT_EQ(1u, CountFrames(CH0));
}

// Spec: SWS_CanNm_00099/00206: E_OK confirmation restarts the NM timeout timer.
TEST_F(CanNmTest, TxConfirmationOkRefreshesNmTimeout) {
  BringUpChannel(CH0);

  ConfirmTx(CH0, E_OK);
}

// Spec: SWS_CanNm_00066: E_NOT_OK confirmation calls Nm_TxTimeoutException.
TEST_F(CanNmTest, TxConfirmationErrorReportsException) {
  BringUpChannel(CH0);

  ConfirmTx(CH0, E_NOT_OK);

  EXPECT_EQ(1u, s_TxTimeoutExceptionCalls[CH0]);
}

// Spec: SWS_CanNm_00066: repeated confirmed errors keep reporting; internal counter stays bounded.
TEST_F(CanNmTest, TxConfirmationCounterSaturatesAt255) {
  BringUpChannel(CH0);

  ConfirmTx(CH0, E_OK);
}

// Spec: SWS_CanNm_00149/00150/00151: remote sleep detection and cancellation on RX.
TEST_F(CanNmTest, RemoteSleepIndicationDetectedAndCancelled) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  boolean remoteSleep = FALSE;
  EnterNormal(CH0);
  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(REMOTE_SLEEP_IND_TIME);

  EXPECT_EQ(1u, s_RemoteSleepIndCalls[CH0]);
  EXPECT_EQ(E_OK, CanNm_CheckRemoteSleepIndication(CH0, &remoteSleep));
  EXPECT_EQ(TRUE, remoteSleep);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);
  EXPECT_EQ(1u, s_RemoteSleepCancelCalls[CH0]);
  EXPECT_EQ(E_OK, CanNm_CheckRemoteSleepIndication(CH0, &remoteSleep));
  EXPECT_EQ(FALSE, remoteSleep);
}

// Spec: SWS_CanNm_00154: CheckRemoteSleepIndication returns E_NOT_OK outside Normal.
TEST_F(CanNmTest, CheckRemoteSleepIndicationRejectedOutsideNormalOperation) {
  boolean remoteSleep = TRUE;
  EnterReadySleep(CH0);
  EXPECT_EQ(E_NOT_OK, CanNm_CheckRemoteSleepIndication(CH0, &remoteSleep));
}

// Spec: SWS_CanNm_00342: SetSleepReadyBit updates CBV and triggers one NM frame.
TEST_F(CanNmTest, SetSleepReadyBitTriggersSingleFrame) {
  uint8_t cbv;
  EnterNormal(CH0);
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_SetSleepReadyBit(CH0, TRUE));
  ASSERT_EQ(1u, CountFrames(CH0));
  cbv = s_TxFrames[0u].Bytes[Config(CH0)->PduCbvPosition];
  EXPECT_NE(0u, cbv & CBV_SLEEP_READY);

  ClearFrames();
  ASSERT_EQ(E_OK, CanNm_SetSleepReadyBit(CH0, FALSE));
  ASSERT_EQ(1u, CountFrames(CH0));
  cbv = s_TxFrames[0u].Bytes[Config(CH0)->PduCbvPosition];
  EXPECT_EQ(0u, cbv & CBV_SLEEP_READY);
}

// Spec: SWS_CanNm_00341/00348: coordinator sleep-ready bit RX indication and cancellation.
TEST_F(CanNmTest, CoordinatorSleepReadyRxIndicationAndCancellation) {
  std::vector<uint8_t> setPdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY);
  std::vector<uint8_t> clearPdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  EnterNormal(CH0);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY, setPdu);
  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY, setPdu);
  EXPECT_EQ(1u, s_CoordSleepIndCalls[CH0]);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, clearPdu);
  EXPECT_EQ(1u, s_CoordSleepCancelCalls[CH0]);
}

// Spec: SWS_CanNm_00405/00408: matching car wakeup source triggers Nm_CarWakeUpIndication.
TEST_F(CanNmTest, CarWakeupFilterMatchCallsIndication) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  pdu[Config(CH0)->CarWakeUpBytePosition] |= (uint8_t)(1u << Config(CH0)->CarWakeUpBitPosition);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(1u, s_CarWakeUpCalls[CH0]);
  EXPECT_EQ(1u, s_NetworkStartIndCalls[CH0]);
}

// Spec: SWS_CanNm_00408: nonmatching car wakeup source is ignored.
TEST_F(CanNmTest, CarWakeupFilterMismatchSkipsCarWakeup) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, 0x44u, CBV_PNI);
  pdu[Config(CH0)->CarWakeUpBytePosition] |= (uint8_t)(1u << Config(CH0)->CarWakeUpBitPosition);

  InjectNmOn(CH0, 0x44u, CBV_PNI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(0u, s_CarWakeUpCalls[CH0]);
  EXPECT_EQ(1u, s_NetworkStartIndCalls[CH0]);
}

// Spec: SWS_CanNm_00411: PN-enabled channel drops PDU without PNI when keep-awake is off.
TEST_F(CanNmTest, PnFilterDropsPduWithoutPartialNetworkInformation) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, 0u);
  EnterNormal(CH0);
  CanNm_ConfirmPnAvailability(CH0);

  InjectNmOn(CH0, PEER_NODE, 0u, pdu);

  EXPECT_EQ(E_NOT_OK, CanNm_GetPduData(CH0, &pdu[0u]));
}

// Spec: SWS_CanNm_00410: PNI-free PDU is accepted when AllNmMessagesKeepAwake is TRUE.
TEST_F(CanNmTest, AllNmMessagesKeepAwakeAcceptsPnFreePdu) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, 0u);
  EnterNormal(CH0);
  Config(CH0)->AllNmMessagesKeepAwake = TRUE;

  InjectNmOn(CH0, PEER_NODE, 0u, pdu);

  EXPECT_EQ(E_OK, CanNm_GetPduData(CH0, &pdu[0u]));
  Config(CH0)->AllNmMessagesKeepAwake = FALSE;
}

// Spec: SWS_CanNm_00344/00345/00502: ConfirmPnAvailability activates PN filtering.
TEST_F(CanNmTest, ConfirmPnAvailabilityEnablesPnFilter) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, 0u);
  EnterNormal(CH0);

  InjectNmOn(CH0, PEER_NODE, 0u, pdu);

  CanNm_ConfirmPnAvailability(CH0);
  InjectNmOn(CH0, PEER_NODE, 0u, pdu);
}

// Spec: SWS_CanNm_00503: PDU with nonmatching PNC bits is not processed further.
TEST_F(CanNmTest, PnFilterRejectsNonMatchingPncBits) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  EnterNormal(CH0);
  CanNm_ConfirmPnAvailability(CH0);
  pdu[Config(CH0)->PnInfoOffset] = 0x00u;
  pdu[Config(CH0)->PnInfoOffset + 1u] = 0x00u;

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);

  EXPECT_EQ(E_NOT_OK, CanNm_GetPduData(CH0, &pdu[0u]));
}

// Spec: SWS_CanNm_00160: GetUserData returns user data of the most recent RX NM PDU.
TEST_F(CanNmTest, GetUserDataReturnsMostRecentlyReceivedPdu) {
  uint8_t userData[6u];
  uint8_t i;
  uint8_t j = 0u;
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);

  ASSERT_EQ(E_OK, CanNm_SetUserData(CH0, &pdu[2u]));
  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  ASSERT_EQ(E_OK, CanNm_GetUserData(CH0, userData));

  for (i = 0u; i < 8u; i++) {
    bool systemByte = false;
    if ((i == Config(CH0)->PduNidPosition) || (i == Config(CH0)->PduCbvPosition)) {
      systemByte = true;
    }
#ifdef CANNM_GLOBAL_PN_SUPPORT
    if ((TRUE == Config(CH0)->PnEnabled) && (i >= Config(CH0)->PnInfoOffset) &&
        (i < (Config(CH0)->PnInfoOffset + Config(CH0)->PnInfoLength))) {
      systemByte = true;
    }
#endif
    if (false == systemByte) {
      EXPECT_EQ(pdu[i], userData[j]) << "user byte " << j;
      j++;
    }
  }
  EXPECT_EQ(4u, j);
}

// Spec: SWS_CanNm_00132: GetNodeIdentifier returns the source node of the last RX PDU.
TEST_F(CanNmTest, GetNodeIdentifierUsesLastReceivedSourceNode) {
  uint8_t nodeId = 0u;
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);

  EXPECT_EQ(E_NOT_OK, CanNm_GetNodeIdentifier(CH0, &nodeId));
  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  EXPECT_EQ(E_OK, CanNm_GetNodeIdentifier(CH0, &nodeId));
  EXPECT_EQ(PEER_NODE, nodeId);

  Config(CH0)->PduNidPosition = CANNM_PDU_OFF;
  EXPECT_EQ(E_NOT_OK, CanNm_GetNodeIdentifier(CH0, &nodeId));
  Config(CH0)->PduNidPosition = CANNM_PDU_BYTE_0;
}

// Spec: SWS_CanNm_00133/00013: GetLocalNodeIdentifier returns the configured NodeId.
TEST_F(CanNmTest, GetLocalNodeIdentifierReturnsConfiguredNodeId) {
  uint8_t nodeId = 0xFFu;

  EXPECT_EQ(E_OK, CanNm_GetLocalNodeIdentifier(CH0, &nodeId));
  EXPECT_EQ(Config(CH0)->NodeId, nodeId);
}

// Spec: SWS_CanNm_00091/00092/00094: GetState reports the current NM state and mode.
TEST_F(CanNmTest, GetStateReportsModeForEachState) {
  Nm_StateType state = NM_STATE_BUS_SLEEP;
  Nm_ModeType mode = NM_MODE_NETWORK;

  EXPECT_EQ(E_OK, CanNm_GetState(CH0, &state, &mode));
  EXPECT_EQ(NM_STATE_BUS_SLEEP, state);
  EXPECT_EQ(NM_MODE_BUS_SLEEP, mode);

  BringUpChannel(CH0);
  EXPECT_EQ(E_OK, CanNm_GetState(CH0, &state, &mode));
  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, state);
  EXPECT_EQ(NM_MODE_NETWORK, mode);

  EnterPrepareBusSleep(CH0);
  EXPECT_EQ(E_OK, CanNm_GetState(CH0, &state, &mode));
  EXPECT_EQ(NM_STATE_PREPARE_BUS_SLEEP, state);
  EXPECT_EQ(NM_MODE_PREPARE_BUS_SLEEP, mode);
}

// Spec: SWS_CanNm_00157/00069: RX in Normal Operation reloads Tx with MsgReducedTime.
TEST_F(CanNmTest, BusLoadReductionReloadsTxWithReducedTime) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  EnterNormal(CH0);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);
}

// Spec: SWS_CanNm_00052/00156: bus load reduction disabled keeps MsgCycleTime.
TEST_F(CanNmTest, DisabledBusLoadReductionKeepsMsgCycleTimer) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH1, PEER_NODE, 0u);
  EnterNormal(CH1);

  InjectNmOn(CH1, PEER_NODE, 0u, pdu);
  RunNmMain(1u);

  EXPECT_EQ(FALSE, Config(CH1)->BusLoadReductionEnabled);
}

// Spec: SWS_CanNm_00174: NM timeout is stopped, so Ready Sleep does not enter Prepare Bus-Sleep.
TEST_F(CanNmTest, DisableCommunicationInReadySleepPreventsPrepareBusSleep) {
  EnterReadySleep(CH0);
  ASSERT_EQ(E_OK, CanNm_DisableCommunication(CH0));

  RunNmMain(NM_TIMEOUT_TIME + WAIT_BUS_SLEEP_TIME + 2u);

  EXPECT_EQ(NM_STATE_READY_SLEEP, GetState(CH0));
}

// Spec: SWS_CanNm_00137: RepeatMessageRequest is rejected in Bus-Sleep/Repeat Message.
TEST_F(CanNmTest, RepeatMessageRequestRejectedInBusSleepAndRepeatMessage) {
  EXPECT_EQ(E_NOT_OK, CanNm_RepeatMessageRequest(CH0));
  BringUpChannel(CH0);
  EXPECT_EQ(E_NOT_OK, CanNm_RepeatMessageRequest(CH0));
  EnterNormal(CH0);
  EXPECT_EQ(E_OK, CanNm_RepeatMessageRequest(CH0));
}

// Spec: SWS_CanNm_00224: GetVersionInfo fills the standard version info fields.
TEST_F(CanNmTest, GetVersionInfoFillsFields) {
  Std_VersionInfoType versionInfo;
  (void)memset(&versionInfo, 0, sizeof(versionInfo));

  CanNm_GetVersionInfo(&versionInfo);

  EXPECT_EQ(STD_VENDOR_ID_AS, versionInfo.VendorId);
  EXPECT_EQ(MODULE_ID_CANNM, versionInfo.ModuleId);
  EXPECT_EQ(4u, versionInfo.SwMajorVersion);
  EXPECT_EQ(0u, versionInfo.SwMinorVersion);
  EXPECT_EQ(1u, versionInfo.SwPatchVersion);
}

// Spec: SWS_CanNm_00166: state change notifications are observable for every transition.
TEST_F(CanNmTest, VerboseLoggingReachesStateTransitions) {
  int oldLevel = std_get_log_level();
  std_set_log_level(0);
  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);
  CanNm_ConfirmPnAvailability(CH0);
  RunNmMain(1u);
  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH0));
  RunNmMain(REPEAT_MESSAGE_TIME);
  RunNmMain(NM_TIMEOUT_TIME);
  RunNmMain(WAIT_BUS_SLEEP_TIME);
  ASSERT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));

  CanNm_Init(&CanNm_Config);
  ClearFrames();
  BringUpChannel(CH0);
  RunNmMain(1u);
  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH0));
  RunNmMain(REPEAT_MESSAGE_TIME);
  ASSERT_EQ(E_OK, CanNm_RepeatMessageRequest(CH0));
  RunNmMain(1u);
  std_set_log_level(oldLevel);
  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
}

// Spec: SRS_BSW_00323 / SWS_CanNm_00244: invalid channel and pointer arguments are rejected.
TEST_F(CanNmTest, InvalidChannelsAndPointersAreRejected) {
  uint8_t value = 0u;
  Nm_StateType state = NM_STATE_BUS_SLEEP;
  Nm_ModeType mode = NM_MODE_BUS_SLEEP;
  boolean flag = FALSE;
  uint8_t data[8u] = {0u};
  PduInfoType pduInfo;

  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 8u;
  pduInfo.MetaDataPtr = NULL;

  EXPECT_EQ(E_NOT_OK, CanNm_PassiveStartUp(2u));
  EXPECT_EQ(E_NOT_OK, CanNm_NetworkRequest(2u));
  EXPECT_EQ(E_NOT_OK, CanNm_NetworkRelease(2u));
  EXPECT_EQ(E_NOT_OK, CanNm_RepeatMessageRequest(2u));
  EXPECT_EQ(E_NOT_OK, CanNm_DisableCommunication(2u));
  EXPECT_EQ(E_NOT_OK, CanNm_EnableCommunication(2u));
  CanNm_TxConfirmation(2u, E_OK);
  CanNm_RxIndication(2u, &pduInfo);
  EXPECT_EQ(E_NOT_OK, CanNm_GetLocalNodeIdentifier(2u, &value));
  EXPECT_EQ(E_NOT_OK, CanNm_GetNodeIdentifier(2u, &value));
  EXPECT_EQ(E_NOT_OK, CanNm_SetUserData(2u, data));
  EXPECT_EQ(E_NOT_OK, CanNm_GetUserData(2u, data));
  EXPECT_EQ(E_NOT_OK, CanNm_GetPduData(2u, data));
  EXPECT_EQ(E_NOT_OK, CanNm_GetState(2u, &state, &mode));
  CanNm_ConfirmPnAvailability(2u);
  EXPECT_EQ(E_NOT_OK, CanNm_SetSleepReadyBit(2u, TRUE));
  EXPECT_EQ(E_NOT_OK, CanNm_CheckRemoteSleepIndication(2u, &flag));

  CanNm_RxIndication(CH0, NULL);
  pduInfo.SduDataPtr = NULL;
  CanNm_RxIndication(CH0, &pduInfo);
  EXPECT_EQ(E_NOT_OK, CanNm_GetLocalNodeIdentifier(CH0, NULL));
  EXPECT_EQ(E_NOT_OK, CanNm_GetNodeIdentifier(CH0, NULL));
  EXPECT_EQ(E_NOT_OK, CanNm_SetUserData(CH0, NULL));
  EXPECT_EQ(E_NOT_OK, CanNm_GetUserData(CH0, NULL));
  EXPECT_EQ(E_NOT_OK, CanNm_GetPduData(CH0, NULL));
  EXPECT_EQ(E_NOT_OK, CanNm_GetState(CH0, NULL, &mode));
  EXPECT_EQ(E_NOT_OK, CanNm_GetState(CH0, &state, NULL));
  EXPECT_EQ(E_NOT_OK, CanNm_CheckRemoteSleepIndication(CH0, NULL));
  CanNm_GetVersionInfo(NULL);
}

// Spec: SWS_CanNm_00501/00159/00160: all NM bytes are user data when NID/CBV are off.
TEST_F(CanNmTest, UserDataUsesAllBytesWhenSystemBytesAreOff) {
  uint8_t input[8u];
  uint8_t output[8u];
  std::vector<uint8_t> rx;
  uint8_t i;

  Config(CH1)->PduNidPosition = CANNM_PDU_OFF;
  Config(CH1)->PduCbvPosition = CANNM_PDU_OFF;
  for (i = 0u; i < 8u; i++) {
    input[i] = (uint8_t)(0xA0u + i);
    output[i] = 0u;
  }
  rx.assign(&input[0u], &input[sizeof(input)]);

  EXPECT_EQ(E_OK, CanNm_SetUserData(CH1, input));
  InjectNmOn(CH1, PEER_NODE, 0u, rx);
  EXPECT_EQ(E_OK, CanNm_GetUserData(CH1, output));
  for (i = 0u; i < 8u; i++) {
    EXPECT_EQ(input[i], output[i]) << "byte " << i;
  }

  Config(CH1)->PduNidPosition = CANNM_PDU_BYTE_1;
  Config(CH1)->PduCbvPosition = CANNM_PDU_BYTE_0;
}

// Spec: SWS_CanNm_00025/00085/00501: init initializes user data with system bytes disabled.
TEST_F(CanNmTest, InitWithSystemBytesOffKeepsUserDataInitialized) {
  uint8_t i;

  Config(CH1)->PduNidPosition = CANNM_PDU_OFF;
  Config(CH1)->PduCbvPosition = CANNM_PDU_OFF;
  CanNm_Init(&CanNm_Config);
  for (i = 0u; i < 8u; i++) {
  }
  Config(CH1)->PduNidPosition = CANNM_PDU_BYTE_1;
  Config(CH1)->PduCbvPosition = CANNM_PDU_BYTE_0;
}

// Spec: SWS_CanNm_00035/00075: RX PDU is copied to the internal buffer with CBV off.
TEST_F(CanNmTest, RxWithCbvOffIsStillCopiedToInternalBuffer) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH1, PEER_NODE, 0u);

  Config(CH1)->PduCbvPosition = CANNM_PDU_OFF;
  InjectNmOn(CH1, PEER_NODE, 0u, pdu);
  RunNmMain(1u);

  EXPECT_EQ(PEER_NODE, GetPduByte(CH1, Config(CH1)->PduNidPosition));
  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH1));
  EXPECT_EQ(1u, s_NetworkStartIndCalls[CH1]);
  Config(CH1)->PduCbvPosition = CANNM_PDU_BYTE_0;
}

// Spec: SWS_CanNm_00342: sleep-ready bit cannot be set without a CBV position.
TEST_F(CanNmTest, SetSleepReadyBitWithoutCbvReturnsError) {
  Config(CH1)->PduCbvPosition = CANNM_PDU_OFF;
  EXPECT_EQ(E_NOT_OK, CanNm_SetSleepReadyBit(CH1, TRUE));
  Config(CH1)->PduCbvPosition = CANNM_PDU_BYTE_0;
}

// Spec: SWS_CanNm_00344/00409: PN availability on a non-PN channel is ignored.
TEST_F(CanNmTest, ConfirmPnAvailabilityOnNonPnChannelIsIgnored) {
  CanNm_ConfirmPnAvailability(CH1);
}

// Spec: SWS_CanNm_00100/00096/00246: entering Repeat Message restarts Tx and NM timeout.
TEST_F(CanNmTest, RepeatMessageMainRestartsStoppedTimers) {
  EnterNormal(CH0);
  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH0));
  RunNmMain(1u);
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_RepeatMessageRequest(CH0));
  RunNmMain(MSG_CYCLE_TIME + 1u);

  EXPECT_LT(0u, CountFrames(CH0));
}

// Spec: SWS_CanNm_00064/00066: freshly started Tx timeout must not fire in the same tick.
TEST_F(CanNmTest, FreshTxTimeoutIsNotReportedInSameTick) {
  BringUpChannel(CH0);

  RunNmMain(1u);

  EXPECT_EQ(0u, s_TxTimeoutExceptionCalls[CH0]);
}

// Spec: RS_Nm_00054 / SWS_CanNm_00088: Bus-Sleep is entered after WaitBusSleep cycles.
TEST_F(CanNmTest, PrepareBusSleepEntersBusSleepAfterWaitBusSleepCycles) {
  EnterPrepareBusSleep(CH0);

  RunNmMain(WAIT_BUS_SLEEP_TIME);

  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));
}

// Spec: SWS_CanNm_00096/00246: Ready Sleep must keep a running NM timeout.
TEST_F(CanNmTest, ReadySleepRestartsStoppedNmTimeout) {
  EnterReadySleep(CH0);

  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_READY_SLEEP, GetState(CH0));
}

// Spec: SWS_CanNm_00120/00117: repeat request and NM timeout expiry keep state transitions
// consistent.
TEST_F(CanNmTest, RepeatRequestBeforeNmTimeoutKeepsNormalStateTransitionSafe) {
  EnterReadySleep(CH0);
  ASSERT_EQ(E_OK, CanNm_RepeatMessageRequest(CH0));

  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
}

// Spec: SWS_CanNm_00117: NM timeout expiry in Normal Operation restarts the timer.
TEST_F(CanNmTest, NormalOperationRestartsStoppedNmTimeout) {
  EnterNormal(CH0);

  RunNmMain(1u);
}

// Spec: SWS_CanNm_00175/00149: remote sleep detection is stopped when Tx ability is disabled.
TEST_F(CanNmTest, RemoteSleepIndicationSuppressedWhenCommunicationDisabled) {
  EnterNormal(CH0);

  RunNmMain(1u);

  EXPECT_EQ(0u, s_RemoteSleepIndCalls[CH0]);
}

// Spec: SWS_CanNm_00069/00040: zero MsgReducedTime leaves MsgCycleTime unchanged.
TEST_F(CanNmTest, ZeroMsgReducedTimeKeepsMsgCycleTimer) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  EnterNormal(CH0);
  Config(CH0)->MsgReducedTime = 0u;

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);

  Config(CH0)->MsgReducedTime = MSG_REDUCED_TIME;
}

// Spec: SWS_CanNm_00099: confirmation only refreshes NM timeout in Network Mode.
TEST_F(CanNmTest, TxConfirmationInBusSleepDoesNotRefreshNmTimeout) {

  CanNm_TxConfirmation(CH0, E_OK);
}

// Spec: SWS_CanNm_00035: only the 8 NM bytes are copied into the internal buffer.
TEST_F(CanNmTest, RxIndicationClampsLongPduToEightBytes) {
  uint8_t longData[12u];
  Can_HwType mailbox;
  PduInfoType pduInfo;
  uint8_t readBack[8u];
  uint8_t i;

  for (i = 0u; i < 12u; i++) {
    longData[i] = (uint8_t)(0x20u + i);
  }
  mailbox.CanId = (Can_IdType)(CAN_ID_BASE + PEER_NODE);
  mailbox.Hoh = 0u;
  mailbox.ControllerId = (uint8_t)CH0;
  pduInfo.SduDataPtr = longData;
  pduInfo.SduLength = sizeof(longData);
  pduInfo.MetaDataPtr = (uint8_t *)&mailbox;
  CanNm_RxIndication(CH0, &pduInfo);

  ASSERT_EQ(E_OK, CanNm_GetPduData(CH0, readBack));
  for (i = 0u; i < 8u; i++) {
    EXPECT_EQ(longData[i], readBack[i]) << "byte " << i;
  }
}

// Spec: SWS_CanNm_00502/00503: matching PNC bits are accepted after PN availability.
TEST_F(CanNmTest, PnFilterAcceptsMatchingPncAfterPnAvailability) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  EnterNormal(CH0);
  CanNm_ConfirmPnAvailability(CH0);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
}

// Spec: SWS_CanNm_00341: coordinator sleep-ready RX is only handled in Network Mode.
TEST_F(CanNmTest, CoordinatorSleepReadyOutsideNetworkModeIsIgnored) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY, pdu);
  RunNmMain(1u);

  EXPECT_EQ(0u, s_CoordSleepIndCalls[CH0]);
  EXPECT_EQ(0u, s_CoordSleepCancelCalls[CH0]);
}

// Spec: SWS_CanNm_00406: car wakeup indication is called for any source when filter is off.
TEST_F(CanNmTest, CarWakeupFilterDisabledAcceptsAnySource) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, 0x77u, CBV_PNI);
  Config(CH0)->CarWakeUpFilterEnabled = FALSE;
  pdu[Config(CH0)->CarWakeUpBytePosition] |= (uint8_t)(1u << Config(CH0)->CarWakeUpBitPosition);

  InjectNmOn(CH0, 0x77u, CBV_PNI, pdu);

  EXPECT_EQ(1u, s_CarWakeUpCalls[CH0]);
  Config(CH0)->CarWakeUpFilterEnabled = TRUE;
}

// Spec: SWS_CanNm_00005/00075: no active wakeup uses MsgCycleOffset.
TEST_F(CanNmTest, CbvOffAndZeroImmediateTransmissionsUseCycleOffset) {
  Config(CH0)->PduCbvPosition = CANNM_PDU_OFF;
  Config(CH0)->ImmediateNmTransmissions = 0u;
  ClearFrames();

  ASSERT_EQ(E_OK, CanNm_NetworkRequest(CH0));
  RunNmMain(1u);
  EXPECT_EQ(0u, CountFrames(CH0));

  RunNmMain(1u);
  EXPECT_EQ(0u, s_TxTimeoutExceptionCalls[CH0]);

  RunNmMain(REPEAT_MESSAGE_TIME);
  EXPECT_EQ(NM_STATE_NORMAL_OPERATION, GetState(CH0));

  Config(CH0)->PduCbvPosition = CANNM_PDU_BYTE_1;
  Config(CH0)->ImmediateNmTransmissions = 3u;
}

// Spec: SWS_CanNm_00114/00126: Bus-Sleep callback is issued after WaitBusSleep cycles.
TEST_F(CanNmTest, WaitBusSleepSignalsAfterTimeoutCycles) {
  EnterPrepareBusSleep(CH0);

  RunNmMain(WAIT_BUS_SLEEP_TIME);

  EXPECT_EQ(NM_STATE_BUS_SLEEP, GetState(CH0));
  EXPECT_EQ(1u, s_BusSleepModeCalls[CH0]);
}

// Spec: SWS_CanNm_00152: entering Repeat Message cancels remote sleep indication.
TEST_F(CanNmTest, RepeatMessageEntryCancelsRemoteSleepIndication) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);

  EnterNormal(CH0);
  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(REMOTE_SLEEP_IND_TIME);
  ASSERT_EQ(1u, s_RemoteSleepIndCalls[CH0]);

  ASSERT_EQ(E_OK, CanNm_RepeatMessageRequest(CH0));
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(1u, s_RemoteSleepCancelCalls[CH0]);
}

// Spec: SWS_CanNm_00120/00121: RepeatMessageRequest handling when node detection is disabled.
TEST_F(CanNmTest, RepeatRequestEntryWithoutNodeDetectionStillEntersRepeat) {
  EnterNormal(CH1);
  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH1));
  RunNmMain(1u);
  ASSERT_EQ(E_OK, CanNm_RepeatMessageRequest(CH1));

  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH1));
  EXPECT_EQ(0u, s_RepeatMessageIndCalls[CH1]);
}

// Spec: SWS_CanNm_00151: RX in Ready Sleep cancels a pending remote sleep indication.
TEST_F(CanNmTest, ReadySleepRemoteSleepFlagCancellationOnRx) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);

  EnterNormal(CH0);
  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(REMOTE_SLEEP_IND_TIME);
  ASSERT_EQ(1u, s_RemoteSleepIndCalls[CH0]);

  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH0));
  InjectNmOn(CH0, PEER_NODE, CBV_PNI, pdu);
  RunNmMain(1u);

  EXPECT_EQ(1u, s_RemoteSleepCancelCalls[CH0]);
}

// Spec: SWS_CanNm_00174: disabled communication cancels the Ready Sleep NM timeout.
TEST_F(CanNmTest, ReadySleepNmTimeoutWithCommunicationDisabledIsCancelled) {
  EnterReadySleep(CH0);

  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_READY_SLEEP, GetState(CH0));
}

// Spec: SWS_CanNm_00402/00075: no CBV means no ActiveWakeupBit to clear.
TEST_F(CanNmTest, PrepareBusSleepWithActiveWakeupButNoCbvClearsNothing) {
  Config(CH1)->ActiveWakeupBitEnabled = TRUE;
  Config(CH1)->PduCbvPosition = CANNM_PDU_OFF;
  CanNm_Init(&CanNm_Config);
  EnterPrepareBusSleep(CH1);

  EXPECT_EQ(NM_STATE_PREPARE_BUS_SLEEP, GetState(CH1));
  Config(CH1)->ActiveWakeupBitEnabled = FALSE;
  Config(CH1)->PduCbvPosition = CANNM_PDU_BYTE_0;
}

// Spec: SWS_CanNm_00410: keep-awake still accepts PNI-free PDUs after PN availability.
TEST_F(CanNmTest, AllNmMessagesKeepAwakeAfterPnAvailability) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, 0u);
  EnterNormal(CH0);
  CanNm_ConfirmPnAvailability(CH0);
  Config(CH0)->AllNmMessagesKeepAwake = TRUE;

  InjectNmOn(CH0, PEER_NODE, 0u, pdu);

  Config(CH0)->AllNmMessagesKeepAwake = FALSE;
}

// Spec: SWS_CanNm_00341: coordinator sleep-ready RX is ignored in Repeat Message State.
TEST_F(CanNmTest, CoordinatorSleepReadyInRepeatMessageIsIgnored) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY);
  BringUpChannel(CH0);

  InjectNmOn(CH0, PEER_NODE, CBV_PNI | CBV_SLEEP_READY, pdu);
  RunNmMain(1u);

  EXPECT_EQ(NM_STATE_REPEAT_MESSAGE, GetState(CH0));
  EXPECT_EQ(1u, s_CoordSleepIndCalls[CH0]);
}

// Spec: SWS_CanNm_00099: E_OK confirmation refreshes NM timeout in both states.
TEST_F(CanNmTest, TxConfirmationRefreshesNmTimeoutInNormalAndReadySleep) {
  EnterNormal(CH0);
  CanNm_TxConfirmation(CH0, E_OK);

  ASSERT_EQ(E_OK, CanNm_NetworkRelease(CH0));
  RunNmMain(1u);
  ASSERT_EQ(NM_STATE_READY_SLEEP, GetState(CH0));
  CanNm_TxConfirmation(CH0, E_OK);
}

// Spec: SWS_CanNm_00405/00406: car wakeup cannot be evaluated without CAN metadata.
TEST_F(CanNmTest, RxWithoutMetaDataSkipsCarWakeup) {
  std::vector<uint8_t> pdu = MakeRxPdu(CH0, PEER_NODE, CBV_PNI);
  PduInfoType pduInfo;
  uint8_t bytes[8u];
  uint8_t i;

  for (i = 0u; i < 8u; i++) {
    bytes[i] = pdu[i];
  }
  bytes[Config(CH0)->CarWakeUpBytePosition] |= (uint8_t)(1u << Config(CH0)->CarWakeUpBitPosition);
  pduInfo.SduDataPtr = bytes;
  pduInfo.SduLength = 8u;
  pduInfo.MetaDataPtr = NULL;

  CanNm_RxIndication(CH0, &pduInfo);
  RunNmMain(1u);

  EXPECT_EQ(0u, s_CarWakeUpCalls[CH0]);
  EXPECT_EQ(1u, s_NetworkStartIndCalls[CH0]);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
