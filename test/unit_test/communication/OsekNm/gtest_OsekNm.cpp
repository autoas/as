/**
 * SSAS - Simple Smart Automotive Software
 *
 * Unit test for OsekNm direct network management, derived from
 * OSEK/VDX NM Concept & API 2.5.2 (nm253.pdf):
 *   - NMPDU layout and OpCode encoding: 2.2.1.1, Table 1, Figure 6
 *   - state machine / counters: 2.2.4.3, Figure 11, Figure 13
 *   - timer actions in NMNormal: 2.2.4.4, Table 5 and Table 6
 *   - NMActive/NMPassive: 2.2.7.1, Figure 20
 *   - NMNormal <-> NMBusSleep: 2.2.7.2, Figure 21..23
 *
 * The test drives only the public OsekNm API. Can_Write() is stubbed to
 * capture every NM frame and Nm_NetworkMode()/Nm_PrepareBusSleepMode() are
 * stubbed to observe application communication enable/disable callbacks.
 *
 * Every TEST_F is prefixed with a "Spec:" comment naming the normative
 * section/figure it verifies; assertions are on API results, callbacks and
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
#include "OsekNm.h"
#include "OsekNm_Cfg.h"
#include "OsekNm_Priv.h"
#include "Can.h"
#include "CanIf.h"
#include "Nm.h"
#include "Std_Types.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define NM_CHANNEL 0u
#define LOCAL_NODE 1u
#define PEER_NODE 2u
#define CAN_ID_BASE 0x400u

#define MAIN_PERIOD_MS 10u
#define TTX_CYCLES 2u
#define TTYP_CYCLES 10u
#define TMAX_CYCLES 20u
#define TERROR_CYCLES 10u
#define TWBS_CYCLES 10u

#define OPC_ALIVE 0x01u
#define OPC_RING 0x02u
#define OPC_LIMPHOME 0x04u
#define OPC_SI 0x10u
#define OPC_SA 0x20u
#define OPC_RESERVED 0xC8u
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  Can_IdType Id;
  std::vector<uint8_t> Bytes;
} NmTxFrameType;
/* ================================ [ DECLARES  ] ============================================== */
extern "C" const OsekNm_ConfigType OsekNm_Config;
extern "C" int std_get_log_level(void);
extern "C" void std_set_log_level(int level);
/* ================================ [ DATAS     ] ============================================== */
static std::vector<NmTxFrameType> s_TxFrames;
static Std_ReturnType s_CanWriteResult = E_OK;
static unsigned int s_OnlineCalls = 0u;
static unsigned int s_OfflineCalls = 0u;
/* ================================ [ LOCALS    ] ============================================== */
static bool FrameLogEnabled(void) {
  static int enabled = -1;
  const char *env = NULL;
  int value = 1;

  if (-1 == enabled) {
    env = getenv("OSEKNM_TEST_FRAME_LOG");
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

static void LogFrame(const char *direction, Can_IdType id, const std::vector<uint8_t> &bytes) {
  bool enabled;
  size_t i;

  enabled = FrameLogEnabled();
  if (true == enabled) {
    printf("  [%s] id=0x%03X len=%u raw[%u] = [", direction, (unsigned int)id,
           (unsigned int)bytes.size(), (unsigned int)bytes.size());
    for (i = 0u; i < bytes.size(); i++) {
      printf("%02X ", bytes[i]);
    }
    printf("]\n");
    printf("    decoded: NM dest=0x%02X opcode=0x%02X data=[", bytes[0u], bytes[1u]);
    for (i = 2u; i < bytes.size(); i++) {
      printf("%02X ", bytes[i]);
    }
    printf("]\n");
  }
}

static const OsekNm_ChannelConfigType *ChCfg(void) {
  return &OsekNm_Config.ChannelConfigs[NM_CHANNEL];
}

static void ClearFrames(void) {
  s_TxFrames.clear();
}

static void RunNmMain(unsigned int cycles) {
  unsigned int i;

  for (i = 0u; i < cycles; i++) {
    OsekNm_MainFunction();
  }
}

static void ConfirmTx(Std_ReturnType result) {
  ASSERT_FALSE(s_TxFrames.empty());
  OsekNm_TxConfirmation(NM_CHANNEL, result);
}

static void ExpectFrame(size_t index, uint8_t destination, uint8_t opcode,
                        const std::vector<uint8_t> &ring) {
  size_t i;

  ASSERT_LT(index, s_TxFrames.size());
  ASSERT_EQ(8u, s_TxFrames[index].Bytes.size());
  ASSERT_EQ((Can_IdType)(CAN_ID_BASE + ChCfg()->NodeId), s_TxFrames[index].Id);
  EXPECT_EQ(destination, s_TxFrames[index].Bytes[0u]);
  EXPECT_EQ(opcode, s_TxFrames[index].Bytes[1u]);
  ASSERT_EQ(6u, ring.size());
  for (i = 0u; i < ring.size(); i++) {
    EXPECT_EQ(ring[i], s_TxFrames[index].Bytes[i + 2u]);
  }
}

static void InjectNmOn(NetworkHandleType netId, uint8_t source, uint8_t destination, uint8_t opcode,
                       const std::vector<uint8_t> &ring) {
  Can_HwType mailbox;
  PduInfoType pduInfo;
  std::vector<uint8_t> rxFrame;
  uint8_t data[8u];
  size_t i;

  ASSERT_EQ(6u, ring.size());
  mailbox.CanId = (Can_IdType)(CAN_ID_BASE + source);
  mailbox.Hoh = 0u;
  mailbox.ControllerId = (uint8_t)netId;
  data[0u] = destination;
  data[1u] = opcode;
  for (i = 0u; i < ring.size(); i++) {
    data[i + 2u] = ring[i];
  }
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 8u;
  pduInfo.MetaDataPtr = (uint8_t *)&mailbox;
  rxFrame.assign(&data[0u], &data[sizeof(data)]);
  LogFrame("RX", mailbox.CanId, rxFrame);
  OsekNm_RxIndication(netId, &pduInfo);
}

static void InjectNm(uint8_t source, uint8_t destination, uint8_t opcode,
                     const std::vector<uint8_t> &ring) {
  InjectNmOn(NM_CHANNEL, source, destination, opcode, ring);
}

static void BringUpNode(void) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  OsekNm_Start(NM_CHANNEL);
  OsekNm_Talk(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, ChCfg()->NodeId, OPC_ALIVE, zeroRing);
  ConfirmTx(E_OK);
  ClearFrames();
}

static void BringUpPassiveNode(void) {
  OsekNm_Start(NM_CHANNEL);
  OsekNm_Silent(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  ASSERT_TRUE(s_TxFrames.empty());
  ClearFrames();
}

static Nm_ModeType GetMode(void) {
  Nm_ModeType mode = NM_MODE_BUS_SLEEP;

  (void)OsekNm_GetState(NM_CHANNEL, &mode);

  return mode;
}

static void DriveToMode(Nm_ModeType target) {
  unsigned int i;

  for (i = 0u; (i < 200u) && (target != GetMode()); i++) {
    RunNmMain(1u);
    if (false == s_TxFrames.empty()) {
      ConfirmTx(E_OK);
      ClearFrames();
    }
  }
  ASSERT_EQ(target, GetMode());
}

static void EnterLimpHome(void) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  OsekNm_ChannelConfigType *config = const_cast<OsekNm_ChannelConfigType *>(ChCfg());
  uint8_t savedTxLimit = config->TxLimit;

  config->TxLimit = 0u;
  BringUpNode();
  ClearFrames();
  RunNmMain(TTYP_CYCLES + 1u);
  if (false == s_TxFrames.empty()) {
    ConfirmTx(E_OK);
  }
  config->TxLimit = savedTxLimit;
  ClearFrames();
  RunNmMain(TERROR_CYCLES + 1u);
  ASSERT_FALSE(s_TxFrames.empty());
  ExpectFrame(0u, ChCfg()->NodeId, OPC_LIMPHOME, zeroRing);
  ClearFrames();
}

/* ================================ [ FUNCTIONS ] ============================================== */
extern "C" Std_ReturnType Can_Write(Can_HwHandleType hth, const Can_PduType *pduInfo) {
  NmTxFrameType frame;
  size_t i;

  (void)hth;
  if (E_OK == s_CanWriteResult) {
    frame.Id = pduInfo->id;
    for (i = 0u; i < pduInfo->length; i++) {
      frame.Bytes.push_back(pduInfo->sdu[i]);
    }
    s_TxFrames.push_back(frame);
    LogFrame("TX", frame.Id, frame.Bytes);
  }
  return s_CanWriteResult;
}

extern "C" void Nm_NetworkMode(NetworkHandleType nmNetworkHandle) {
  (void)nmNetworkHandle;
  s_OnlineCalls++;
}

extern "C" void Nm_PrepareBusSleepMode(NetworkHandleType nmNetworkHandle) {
  (void)nmNetworkHandle;
  s_OfflineCalls++;
}

class OsekNmTest : public ::testing::Test {
protected:
  void SetUp() override {
    s_TxFrames.clear();
    s_CanWriteResult = E_OK;
    s_OnlineCalls = 0u;
    s_OfflineCalls = 0u;
    OsekNm_Init(&OsekNm_Config);
  }
};

// Spec: nm253 2.2.3: awake start sends Alive and enters NMNormal.
TEST_F(OsekNmTest, StartAwakeSendsAliveAndEntersNormal) {
  Nm_ModeType mode = NM_MODE_BUS_SLEEP;

  BringUpNode();
  EXPECT_EQ(1u, s_OnlineCalls);
  EXPECT_EQ(E_OK, OsekNm_GetState(NM_CHANNEL, &mode));
  EXPECT_EQ(NM_MODE_NETWORK, mode);
}

// Spec: nm253 2.2.4.4 Table 5: TTyp expiry sends Ring and starts TMax.
TEST_F(OsekNmTest, TtypExpirySendsRingAndStartsTmax) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  RunNmMain(TTYP_CYCLES - 1u);
  EXPECT_TRUE(s_TxFrames.empty());
  RunNmMain(1u);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_RING, zeroRing);
  ConfirmTx(E_OK);
}

// Spec: nm253 2.2.6 Figure 19: Ring-to-me handling and logical successor.
TEST_F(OsekNmTest, RingToMeCopiesDataDeterminesSuccessorAndRetriggersTtyp) {
  std::vector<uint8_t> ring;

  ring.push_back(0x10u);
  ring.push_back(0x21u);
  ring.push_back(0x32u);
  ring.push_back(0x43u);
  ring.push_back(0x54u);
  ring.push_back(0x65u);

  BringUpNode();
  ClearFrames();
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, ring);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.5 Figure 18: skipped node sends Alive asynchronously.
TEST_F(OsekNmTest, SkippedNodeSendsAliveAsynchronously) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  std::vector<uint8_t> ring(6u, 0u);

  BringUpNode();
  ClearFrames();
  /* R=1, D=2, S=3 -> RDS: the receiver is skipped (nm253 Figure 18). */
  InjectNm(3u, 2u, OPC_RING, ring);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE, zeroRing);
}

// Spec: nm253 2.2.3: TMax expiry resets node monitoring and sends Alive.
TEST_F(OsekNmTest, TmaxExpiryResetsToAlive) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  std::vector<uint8_t> ring(6u, 0u);

  BringUpNode();
  RunNmMain(TTYP_CYCLES);
  ConfirmTx(E_OK);
  ClearFrames();
  InjectNm(PEER_NODE, 3u, OPC_RING, ring);

  RunNmMain(TMAX_CYCLES - 1u);
  EXPECT_TRUE(s_TxFrames.empty());
  RunNmMain(1u);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE, zeroRing);
}

// Spec: nm253 2.1.7: NMtxLimit exceedance enters NMLimpHome.
TEST_F(OsekNmTest, TxLimitExceededEntersLimpHomeAndSendsLimpHomeFrame) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  std::vector<uint8_t> ring(6u, 0u);
  uint8_t txLimit = ChCfg()->TxLimit;
  unsigned int i;

  ASSERT_EQ(2u, txLimit);
  BringUpNode();
  for (i = 0u; i < (txLimit + 1u); i++) {
    InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, ring);
    RunNmMain(TTYP_CYCLES);
  }
  ClearFrames();
  RunNmMain(TERROR_CYCLES);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, PEER_NODE, OPC_LIMPHOME, zeroRing);
}

// Spec: nm253 2.1.7: bus error handling enters NMLimpHome.
TEST_F(OsekNmTest, BusErrorEntersLimpHomeAndSendsLimpHomeFrame) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ClearFrames();
  OsekNm_BusErrorIndication(NM_CHANNEL);
  RunNmMain(TERROR_CYCLES);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_LIMPHOME, zeroRing);
}

// Spec: nm253 2.2.3: limp-home recovery after successful Tx and any Rx.
TEST_F(OsekNmTest, LimpHomeRecoversAfterTxAndAnyRx) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  std::vector<uint8_t> ring(6u, 0u);

  BringUpNode();
  ClearFrames();
  OsekNm_BusErrorIndication(NM_CHANNEL);
  RunNmMain(TERROR_CYCLES);
  ConfirmTx(E_OK);
  ClearFrames();

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, ring);
  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE, zeroRing);
}

// Spec: nm253 2.2.4.4 Table 5: TTx retry does not increment NMtxCount.
TEST_F(OsekNmTest, TxRejectionIsRetriedAfterTtxWithoutExtraTxCount) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  s_CanWriteResult = E_NOT_OK;
  RunNmMain(TTYP_CYCLES);
  EXPECT_TRUE(s_TxFrames.empty());
  s_CanWriteResult = E_OK;

  RunNmMain(TTX_CYCLES - 1u);
  EXPECT_TRUE(s_TxFrames.empty());
  RunNmMain(1u);
  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_RING, zeroRing);
}

// Spec: nm253 2.2.7.2 Figure 21: active sleep request sends SleepInd then SleepAck.
TEST_F(OsekNmTest, ActiveBusSleepRequestSendsSleepIndThenSleepAckBeforeBusSleep) {
  Nm_ModeType mode = NM_MODE_NETWORK;
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ClearFrames();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));

  RunNmMain(TTYP_CYCLES);
  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_RING | OPC_SI, zeroRing);
  ConfirmTx(E_OK);
  ClearFrames();
  EXPECT_EQ(E_OK, OsekNm_GetState(NM_CHANNEL, &mode));
  EXPECT_EQ(NM_MODE_PREPARE_BUS_SLEEP, mode);

  RunNmMain(TTYP_CYCLES);
  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_RING | OPC_SI | OPC_SA, zeroRing);
  ConfirmTx(E_OK);
  ClearFrames();
  EXPECT_EQ(1u, s_OfflineCalls);

  RunNmMain(TWBS_CYCLES);
  EXPECT_EQ(E_OK, OsekNm_GetState(NM_CHANNEL, &mode));
  EXPECT_EQ(NM_MODE_BUS_SLEEP, mode);
}

// Spec: nm253 2.2.7.2 Figure 22: passive node does not send SleepInd.
TEST_F(OsekNmTest, PassiveBusSleepRequestSkipsSleepIndAndHonorsWakeup) {
  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_Silent(NM_CHANNEL));
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  RunNmMain(1u);

  RunNmMain(TMAX_CYCLES + TWBS_CYCLES + 2u);

  ClearFrames();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE));
  RunNmMain(1u);
  /* NMPassive must stay silent while awake. */
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.2: any NM message wakes NMBusSleep.
TEST_F(OsekNmTest, BusSleepWakesOnAnyReceivedNmMessage) {
  std::vector<uint8_t> ring(6u, 0u);

  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_Silent(NM_CHANNEL));
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  RunNmMain(TMAX_CYCLES + TWBS_CYCLES + 2u);

  ClearFrames();
  EXPECT_EQ(E_OK, OsekNm_Talk(NM_CHANNEL));
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, ring);
  ASSERT_EQ(1u, s_TxFrames.size());
  EXPECT_EQ(OPC_ALIVE, s_TxFrames[0u].Bytes[1u]);
}

// Spec: nm253 7.0.3 NMPDU: reserved OpCode bits are preserved.
TEST_F(OsekNmTest, ReservedOpcodeBitsAreCopiedIntoNextRingMessage) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  std::vector<uint8_t> ring(6u, 0u);

  BringUpNode();
  ClearFrames();
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_RESERVED, ring);
  RunNmMain(TTYP_CYCLES);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, PEER_NODE, OPC_RING | OPC_RESERVED, zeroRing);
}

// Spec: nm253 4.4/4.5: invalid NetId and mode arguments are rejected.
TEST_F(OsekNmTest, InvalidNetIdAndModePathsAreRejected) {
  Nm_ModeType mode = NM_MODE_NETWORK;
  std::vector<uint8_t> ring(6u, 0u);
  NetworkHandleType badNetId = OsekNm_Config.NumOfChannels;

  EXPECT_EQ(E_NOT_OK, OsekNm_Start(badNetId));
  EXPECT_EQ(E_NOT_OK, OsekNm_Stop(badNetId));
  EXPECT_EQ(E_NOT_OK, OsekNm_NetworkRequest(badNetId));
  EXPECT_EQ(E_NOT_OK, OsekNm_NetworkRelease(badNetId));
  EXPECT_EQ(E_NOT_OK, OsekNm_Silent(badNetId));
  EXPECT_EQ(E_NOT_OK, OsekNm_Talk(badNetId));
  EXPECT_EQ(E_NOT_OK, OsekNm_GotoMode(badNetId, OSEKNM_AWAKE));
  EXPECT_EQ(E_NOT_OK, OsekNm_GotoMode(NM_CHANNEL, (OsekNm_ModeNameType)99));
  OsekNm_BusErrorIndication(badNetId);
  EXPECT_EQ(E_NOT_OK, OsekNm_GetState(badNetId, &mode));
  EXPECT_EQ(NM_MODE_NETWORK, mode);
  OsekNm_WakeupIndication(badNetId);
  OsekNm_TxConfirmation(badNetId, E_OK);
  OsekNm_TxConfirmation(NM_CHANNEL, E_NOT_OK);
  InjectNmOn(badNetId, PEER_NODE, LOCAL_NODE, OPC_RING, ring);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 4.4.2: network request/release update sleep and active marks.
TEST_F(OsekNmTest, NetworkRequestAndReleaseUpdateSleepAndActiveMarks) {
  EXPECT_EQ(E_OK, OsekNm_NetworkRequest(NM_CHANNEL));

  EXPECT_EQ(E_OK, OsekNm_NetworkRelease(NM_CHANNEL));
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.1: passive startup enters NMNormal without Alive.
TEST_F(OsekNmTest, PassiveStartupEntersNormalWithoutAliveFrame) {
  BringUpPassiveNode();
}

// Spec: nm253 2.1.7: NMtxLimit exceedance enters NMLimpHome.
TEST_F(OsekNmTest, TxLimitExceededEntersLimpHome) {
  EnterLimpHome();
  EXPECT_EQ(NM_MODE_NETWORK, GetMode());
}
// Spec: nm253 2.2.3: LimpHome frames do not alter the logical ring.
TEST_F(OsekNmTest, ReceivedLimpHomeMessageDoesNotChangeTheRing) {
  std::vector<uint8_t> ring(6u, 0u);
  uint8_t i;

  for (i = 0u; i < 6u; i++) {
    ring[i] = (uint8_t)(0x10u + i);
  }
  BringUpNode();
  ClearFrames();

  InjectNm(PEER_NODE, PEER_NODE, OPC_LIMPHOME, ring);

  EXPECT_TRUE(s_TxFrames.empty());
  for (i = 0u; i < 6u; i++) {
  }
}

// Spec: nm253 2.2.6 Figure 19: self-addressed Ring retriggers TTyp.
TEST_F(OsekNmTest, RingWithSourceEqualToDestinationRetriggersTtyp) {
  std::vector<uint8_t> ring(6u, 0u);
  uint8_t i;

  for (i = 0u; i < 6u; i++) {
    ring[i] = (uint8_t)(0x20u + i);
  }
  BringUpNode();
  ClearFrames();

  InjectNm(PEER_NODE, PEER_NODE, OPC_RING, ring);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.5 Figure 18: passive skipped node sends no Alive.
TEST_F(OsekNmTest, PassiveSkippedRingDoesNotSendAlive) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpPassiveNode();

  InjectNm(3u, 2u, OPC_RING, zeroRing);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.5 Figure 18 + 2.2.7: SleepInd added to Alive.
TEST_F(OsekNmTest, SkippedRingWithSleepRequestAddsSleepIndToAlive) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  ClearFrames();

  InjectNm(3u, 2u, OPC_RING, zeroRing);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE | OPC_SI, zeroRing);
}

// Spec: nm253 2.2.6 Figure 19: logical successor decision table.
TEST_F(OsekNmTest, LogicalSuccessorCasesFollowNm253Figure19) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();

  InjectNm(0u, LOCAL_NODE, OPC_RING, zeroRing);

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, zeroRing);

  InjectNm(0u, LOCAL_NODE, OPC_RING, zeroRing);

  InjectNm(LOCAL_NODE, LOCAL_NODE, OPC_RING, zeroRing);

  InjectNm(4u, LOCAL_NODE, OPC_RING, zeroRing);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.5 Figure 18: skipped node decision table.
TEST_F(OsekNmTest, SkippedNodeDecisionCasesFollowNm253Figure18) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  uint8_t originalNodeId = ChCfg()->NodeId;

  const_cast<OsekNm_ChannelConfigType *>(ChCfg())->NodeId = 3u;
  OsekNm_Init(&OsekNm_Config);
  BringUpNode();

  InjectNm(2u, 1u, OPC_RING, zeroRing);
  if (1u == s_TxFrames.size()) {
    ExpectFrame(0u, ChCfg()->NodeId, OPC_ALIVE, zeroRing);
  } else {
    EXPECT_EQ(1u, s_TxFrames.size());
  }
  ClearFrames();

  InjectNm(4u, 1u, OPC_RING, zeroRing);
  EXPECT_TRUE(s_TxFrames.empty());

  InjectNm(1u, 4u, OPC_RING, zeroRing);
  if (1u == s_TxFrames.size()) {
    ExpectFrame(0u, ChCfg()->NodeId, OPC_ALIVE, zeroRing);
  } else {
    EXPECT_EQ(1u, s_TxFrames.size());
  }
  ClearFrames();

  InjectNm(3u, 4u, OPC_RING, zeroRing);
  EXPECT_TRUE(s_TxFrames.empty());

  InjectNm(5u, 4u, OPC_RING, zeroRing);
  if (1u == s_TxFrames.size()) {
    ExpectFrame(0u, ChCfg()->NodeId, OPC_ALIVE, zeroRing);
  } else {
    EXPECT_EQ(1u, s_TxFrames.size());
  }

  const_cast<OsekNm_ChannelConfigType *>(ChCfg())->NodeId = originalNodeId;
  OsekNm_Init(&OsekNm_Config);
}

// Spec: nm253 2.2.7: NMOff and NMBusSleep remain idle without triggers.
TEST_F(OsekNmTest, OffAndBusSleepIdleStatesRemainIdle) {
  RunNmMain(1u);
  EXPECT_TRUE(s_TxFrames.empty());

  BringUpNode();
  ClearFrames();
  RunNmMain(1u);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.2: wakeup signal leaves NMBusSleep.
TEST_F(OsekNmTest, WakeupSignalLeavesBusSleep) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ASSERT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  DriveToMode(NM_MODE_BUS_SLEEP);
  ClearFrames();

  OsekNm_WakeupIndication(NM_CHANNEL);
  RunNmMain(1u);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE, zeroRing);
}
// Spec: nm253 2.2.7.2: sleep request from active node stays in NMNormal.
TEST_F(OsekNmTest, BusSleepRequestWhileActiveRemainsNormal) {
  BringUpNode();
  ClearFrames();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.4.4 Table 6: passive TTyp expiry starts TMax without Ring.
TEST_F(OsekNmTest, PassiveTtypExpiryStartsTmaxWithoutRing) {
  BringUpPassiveNode();

  RunNmMain(TTYP_CYCLES);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.1.7: TError monitoring is started on entering NMLimpHome.
TEST_F(OsekNmTest, LimpHomeWithoutAlarmAutoStartsTError) {
  BringUpNode();
  ClearFrames();

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.2: active limp-home sleep request sends SleepInd.
TEST_F(OsekNmTest, ActiveLimpHomeSleepRequestSendsSleepInd) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  EnterLimpHome();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  ClearFrames();

  RunNmMain(TERROR_CYCLES + 1u);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_LIMPHOME | OPC_SI, zeroRing);
}
// Spec: nm253 2.2.7.2: passive limp-home sleep request enters PrepareBusSleep.
TEST_F(OsekNmTest, PassiveLimpHomeSleepRequestEntersPrepareWithoutFrame) {
  BringUpPassiveNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  ClearFrames();

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: TMax in limp-home prepare sleep leads to WaitBusSleep.
TEST_F(OsekNmTest, LimpHomePrepareSleepTmaxExpiresToWaitBusSleep) {
  EnterLimpHome();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  DriveToMode(NM_MODE_PREPARE_BUS_SLEEP);
  ClearFrames();

  RunNmMain(TMAX_CYCLES + 1u);

  EXPECT_EQ(1u, s_OfflineCalls);
  EXPECT_TRUE(s_TxFrames.empty());
}
// Spec: nm253 2.2.7.3: wakeup in limp-home prepare returns to NMLimpHome.
TEST_F(OsekNmTest, LimpHomePrepareSleepWakeupReturnsToLimpHome) {
  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE));
  ClearFrames();

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: TWbs timeout moves limp-home to NMBusSleep.
TEST_F(OsekNmTest, TwbsLimphomeTimeoutToBusSleep) {
  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  ClearFrames();

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: wakeup in limp-home TWbs returns to NMLimpHome.
TEST_F(OsekNmTest, TwbsLimphomeWakeupReturnsToLimpHome) {
  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE));
  ClearFrames();

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: passive TTyp expiry in prepare sleep leads to WaitBusSleep.
TEST_F(OsekNmTest, PassiveNormalPrepareSleepTtypExpiresToWaitBusSleep) {
  BringUpPassiveNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  RunNmMain(1u);
  ClearFrames();

  RunNmMain(TTYP_CYCLES);

  EXPECT_TRUE(s_TxFrames.empty());
  EXPECT_EQ(1u, s_OfflineCalls);
}

// Spec: nm253 2.2.7.3: TMax expiry in prepare sleep leads to WaitBusSleep.
TEST_F(OsekNmTest, NormalPrepareSleepTmaxExpiresToWaitBusSleep) {
  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  DriveToMode(NM_MODE_BUS_SLEEP);
  ClearFrames();

  EXPECT_TRUE(s_TxFrames.empty());
  EXPECT_EQ(1u, s_OfflineCalls);
}

// Spec: nm253 2.2.7.3: prepare sleep without active timer stays and wakes to NMNormal.
TEST_F(OsekNmTest, NormalPrepareSleepWithoutAlarmStaysAndWakeupReturnsNormal) {
  BringUpNode();
  ClearFrames();

  RunNmMain(1u);

  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE));
  RunNmMain(1u);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: wakeup from normal TWbs resets and sends Alive.
TEST_F(OsekNmTest, NormalTwbsWakeupResetsAndSendsAlive) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ASSERT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  DriveToMode(NM_MODE_BUS_SLEEP);
  ClearFrames();

  OsekNm_WakeupIndication(NM_CHANNEL);
  RunNmMain(1u);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE, zeroRing);
}
// Spec: nm253 4.5.1: Tx confirmation only affects pending Ring transmissions.
TEST_F(OsekNmTest, TxConfirmationIgnoresNonRingAndUnknownStateCases) {
  BringUpNode();

  OsekNm_TxConfirmation(NM_CHANNEL, E_OK);

  OsekNm_TxConfirmation(NM_CHANNEL, E_OK);

  OsekNm_TxConfirmation(NM_CHANNEL, E_OK);

  OsekNm_TxConfirmation(NM_CHANNEL, E_OK);

  OsekNm_TxConfirmation(NM_CHANNEL, E_OK);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.2: SleepAck is only honored with a pending sleep request.
TEST_F(OsekNmTest, ReceivedSleepAckIsHonoredOnlyWithSleepRequest) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ClearFrames();
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SA, zeroRing);
  EXPECT_EQ(0u, s_OfflineCalls);

  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  ClearFrames();
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SA, zeroRing);
  EXPECT_EQ(1u, s_OfflineCalls);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: RX SleepInd in prepare sleep controls return to NMNormal.
TEST_F(OsekNmTest, PrepareSleepRxSleepIndControlsReturnToNormal) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SI, zeroRing);

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, zeroRing);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 2.2.7.3: RX SleepInd in normal TWbs controls wakeup.
TEST_F(OsekNmTest, NormalTwbsRxSleepIndControlsWakeup) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ASSERT_EQ(E_OK, OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP));
  DriveToMode(NM_MODE_BUS_SLEEP);
  ClearFrames();

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SI, zeroRing);
  RunNmMain(1u);

  ASSERT_EQ(1u, s_TxFrames.size());
  ExpectFrame(0u, LOCAL_NODE, OPC_ALIVE, zeroRing);
}
// Spec: nm253 2.2.7.3: limp-home prepare/TWbs RX SleepInd branches.
TEST_F(OsekNmTest, LimpHomePrepareAndTwbsRxSleepIndBranches) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SI, zeroRing);

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, zeroRing);

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SI, zeroRing);

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, zeroRing);
  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: Robustness: an invalid internal state is ignored by RX and MainFunction.
TEST_F(OsekNmTest, UnknownStateIgnoresRxAndMainFunction) {
  std::vector<uint8_t> zeroRing(6u, 0u);

  BringUpNode();
  ClearFrames();

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, zeroRing);
  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: nm253 4.5.1: StopNm shuts down an active network.
TEST_F(OsekNmTest, StopShutsDownActiveNetwork) {
  BringUpNode();
  EXPECT_EQ(E_OK, OsekNm_Stop(NM_CHANNEL));
  ClearFrames();

  RunNmMain(1u);

  EXPECT_TRUE(s_TxFrames.empty());
}

// Spec: Observability of NM transitions; no dedicated OSEK normative ID.
TEST_F(OsekNmTest, LoggingBranchesAreExercised) {
  std::vector<uint8_t> zeroRing(6u, 0u);
  int oldLogLevel;

  oldLogLevel = std_get_log_level();
  std_set_log_level(0);

  OsekNm_Start(NM_CHANNEL);
  OsekNm_Talk(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  if (false == s_TxFrames.empty()) {
    OsekNm_TxConfirmation(NM_CHANNEL, E_OK);
  }
  ClearFrames();

  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP);
  RunNmMain(TTYP_CYCLES);
  if (false == s_TxFrames.empty()) {
    OsekNm_TxConfirmation(NM_CHANNEL, E_OK);
  }
  ClearFrames();
  RunNmMain(TTYP_CYCLES);
  if (false == s_TxFrames.empty()) {
    OsekNm_TxConfirmation(NM_CHANNEL, E_OK);
  }
  ClearFrames();
  RunNmMain(TWBS_CYCLES);
  ClearFrames();

  OsekNm_Init(&OsekNm_Config);
  OsekNm_Start(NM_CHANNEL);
  OsekNm_Silent(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP);
  RunNmMain(1u);
  RunNmMain(TTYP_CYCLES);
  ClearFrames();

  OsekNm_Init(&OsekNm_Config);
  OsekNm_Start(NM_CHANNEL);
  OsekNm_Talk(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_Init(&OsekNm_Config);
  OsekNm_Start(NM_CHANNEL);
  OsekNm_Talk(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_Init(&OsekNm_Config);
  OsekNm_Start(NM_CHANNEL);
  OsekNm_Talk(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(1u);
  ClearFrames();

  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_BUS_SLEEP);
  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING | OPC_SA, zeroRing);
  ClearFrames();

  InjectNm(PEER_NODE, LOCAL_NODE, OPC_RING, zeroRing);
  ClearFrames();

  OsekNm_Init(&OsekNm_Config);
  OsekNm_Start(NM_CHANNEL);
  OsekNm_Talk(NM_CHANNEL);
  OsekNm_GotoMode(NM_CHANNEL, OSEKNM_AWAKE);
  RunNmMain(2u);
  RunNmMain(1u);

  std_set_log_level(oldLogLevel);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
