/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Unit test for AUTOSAR EthIf (R22-11, Document ID 417).
 * Eth_* and TcpIp_* lower/upper interfaces are stubbed; tests assert exact
 * forwarded arguments and payload bytes. Every TEST_F carries a "Spec:" comment.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstring>

extern "C" {
#include "Det.h"
#include "Eth.h"
#include "EthIf.h"
#include "EthIf_Cfg.h"
#include "Modules.h"
#include "Std_Types.h"
#include "TcpIp.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define ETHIF_CH0 0u
#define ETHIF_CH1 1u
#define ETH_CH0 0u
#define ETH_CH1 1u
#define BAD_ETH_IDX 9u
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint8 InitCount;
  Eth_ModeType Mode;
  uint8 PhysAddr[ETH_MAC_ADDR_LENGTH];
  uint8 RecvCount;
  uint8 TxConfCount;
  BufReq_ReturnType BufRet;
  uint8 Priority;
  Eth_BufIdxType BufIdx;
  uint8 *BufPtr;
  uint16 LenByte;
  Eth_FrameType FrameType;
  boolean TxConfirmation;
  uint8 DestMac[ETH_MAC_ADDR_LENGTH];
  Eth_FilterActionType FilterAction;
  Std_ReturnType FilterRet;
} EthStubType;

typedef struct {
  uint16 ModuleId;
  uint8 ApiId;
  uint8 ErrorId;
} DetEventType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static EthStubType ethStub[2];
static DetEventType detEvents[16];
static uint8 detCount;
static uint8 rxIndCount;
static uint8 txConfCount;
static uint8 rxCtrlIdx;
static uint8 txCtrlIdx;
static Eth_FrameType rxFrameType;
static uint8 rxPayload[64];
static uint16 rxLen;
static Eth_BufIdxType lastTxConfBufIdx;
static Std_ReturnType lastTxConfResult;
static uint8 txPayload[64];
static Std_ReturnType forceGetModeRet = E_OK;
/* ================================ [ LOCALS    ] ============================================== */
static void ResetStubs(void) {
  uint8 i;

  memset(ethStub, 0, sizeof(ethStub));
  memset(detEvents, 0, sizeof(detEvents));
  detCount = 0u;
  rxIndCount = 0u;
  txConfCount = 0u;
  rxCtrlIdx = 0xFFu;
  txCtrlIdx = 0xFFu;
  rxFrameType = 0u;
  rxLen = 0u;
  lastTxConfBufIdx = 0u;
  lastTxConfResult = E_NOT_OK;
  forceGetModeRet = E_OK;
  for (i = 0u; i < sizeof(txPayload); i++) {
    txPayload[i] = (uint8)(i + 3u);
  }
  for (i = 0u; i < 2u; i++) {
    ethStub[i].Mode = ETH_MODE_DOWN;
    ethStub[i].BufRet = BUFREQ_OK;
    ethStub[i].FilterRet = E_OK;
  }
}

extern "C" {
Std_ReturnType __wrap_Det_ReportError(uint16_t ModuleId, uint8_t InstanceId, uint8_t ApiId,
                                      uint8_t ErrorId) {
  (void)InstanceId;
  if (detCount < 16u) {
    detEvents[detCount].ModuleId = ModuleId;
    detEvents[detCount].ApiId = ApiId;
    detEvents[detCount].ErrorId = ErrorId;
    detCount++;
  }
  return E_OK;
}

void TcpIpV2_RxIndication(uint8 CtrlIdx, Eth_FrameType FrameType, boolean IsBroadcast,
                        const uint8 *PhysAddrPtr, const uint8 *DataPtr, uint16 LenByte) {
  (void)IsBroadcast;
  (void)PhysAddrPtr;
  rxIndCount++;
  rxCtrlIdx = CtrlIdx;
  rxFrameType = FrameType;
  rxLen = LenByte;
  if (LenByte > sizeof(rxPayload)) {
    LenByte = sizeof(rxPayload);
  }
  memcpy(rxPayload, DataPtr, LenByte);
}

void TcpIpV2_TxConfirmation(uint8 CtrlIdx, Eth_BufIdxType BufIdx, Std_ReturnType Result) {
  txConfCount++;
  txCtrlIdx = CtrlIdx;
  lastTxConfBufIdx = BufIdx;
  lastTxConfResult = Result;
}

void Eth_Init(const Eth_ConfigType *configPtr) {
  (void)configPtr;
  ethStub[0].InitCount++;
  ethStub[1].InitCount++;
}

Std_ReturnType Eth_SetControllerMode(uint8 ctrlIdx, Eth_ModeType ctrlMode) {
  ethStub[ctrlIdx].Mode = ctrlMode;
  return E_OK;
}

Std_ReturnType Eth_GetControllerMode(uint8 ctrlIdx, Eth_ModeType *ctrlModePtr) {
  *ctrlModePtr = ethStub[ctrlIdx].Mode;
  return forceGetModeRet;
}

void Eth_GetPhysAddr(uint8 ctrlIdx, uint8 *physAddrPtr) {
  memcpy(physAddrPtr, ethStub[ctrlIdx].PhysAddr, ETH_MAC_ADDR_LENGTH);
}

void Eth_SetPhysAddr(uint8 ctrlIdx, const uint8 *physAddrPtr) {
  memcpy(ethStub[ctrlIdx].PhysAddr, physAddrPtr, ETH_MAC_ADDR_LENGTH);
}

Std_ReturnType Eth_UpdatePhysAddrFilter(uint8 ctrlIdx, const uint8 *physAddrPtr,
                                        Eth_FilterActionType action) {
  (void)ctrlIdx;
  (void)physAddrPtr;
  ethStub[ctrlIdx].FilterAction = action;
  return ethStub[ctrlIdx].FilterRet;
}

BufReq_ReturnType Eth_ProvideTxBuffer(uint8 ctrlIdx, uint8 priority, Eth_BufIdxType *bufIdxPtr,
                                      uint8 **bufPtr, uint16 *lenBytePtr) {
  ethStub[ctrlIdx].Priority = priority;
  *bufIdxPtr = 2u;
  *bufPtr = &txPayload[0];
  ethStub[ctrlIdx].BufIdx = 2u;
  ethStub[ctrlIdx].BufPtr = *bufPtr;
  ethStub[ctrlIdx].LenByte = *lenBytePtr;
  return ethStub[ctrlIdx].BufRet;
}

Std_ReturnType Eth_Transmit(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Eth_FrameType frameType,
                            boolean txConfirmation, uint16 lenByte, const uint8 *physAddrPtr) {
  uint8 i;

  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    ethStub[ctrlIdx].DestMac[i] = physAddrPtr[i];
  }
  ethStub[ctrlIdx].BufIdx = bufIdx;
  ethStub[ctrlIdx].FrameType = frameType;
  ethStub[ctrlIdx].TxConfirmation = txConfirmation;
  ethStub[ctrlIdx].LenByte = lenByte;
  return E_OK;
}

void Eth_Receive(uint8 ctrlIdx, uint8 queueIdx, Eth_RxStatusType *rxStatusPtr) {
  (void)queueIdx;
  (void)rxStatusPtr;
  ethStub[ctrlIdx].RecvCount++;
}

void Eth_TxConfirmation(uint8 ctrlIdx) {
  ethStub[ctrlIdx].TxConfCount++;
}

void Eth_GetVersionInfo(Std_VersionInfoType *versionInfoPtr) {
  (void)versionInfoPtr;
}
}
/* ================================ [ FUNCTIONS ] ============================================== */
class EthIfTest : public ::testing::Test {
protected:
  void SetUp() override {
    ResetStubs();
  }
};

// Spec: SWS_EthIf_00024, SWS_EthIf_00025, SWS_EthIf_00035, SWS_EthIf_00067,
// SWS_EthIf_00085, SWS_EthIf_00088, SWS_EthIf_00091, SWS_EthIf_00097, SWS_EthIf_00100
TEST_F(EthIfTest, InitDetAndReadsControllerModes) {
  uint8 mac[ETH_MAC_ADDR_LENGTH] = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u};
  uint8 src[ETH_MAC_ADDR_LENGTH] = {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u};
  Eth_BufIdxType bufIdx = 0u;
  uint8 *bufPtr = NULL;
  uint16 len = 100u;

  /* ethIfConfig is NULL until the first successful EthIf_Init. */
  EXPECT_EQ(E_NOT_OK, EthIf_SetControllerMode(ETHIF_CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[0].ErrorId);
  EXPECT_EQ(MODULE_ID_ETHIF, detEvents[0].ModuleId);
  EXPECT_EQ(BUFREQ_E_NOT_OK,
            EthIf_ProvideTxBuffer(ETHIF_CH0, ETH_FRAME_TYPE_IPV4, 0u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EthIf_RxIndication(ETH_CH0, ETH_FRAME_TYPE_ARP, FALSE, src, txPayload, 40u);
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EthIf_TxConfirmation(ETH_CH0, 1u, E_OK);
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EthIf_CtrlModeIndication(ETH_CH0, ETH_MODE_ACTIVE);
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EthIf_GetPhysAddr(ETHIF_CH0, mac);
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EthIf_SetPhysAddr(ETHIF_CH0, mac);
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, EthIf_UpdatePhysAddrFilter(ETHIF_CH0, mac, ETH_ADD_TO_FILTER));
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, EthIf_Transmit(ETHIF_CH0, 1u, ETH_FRAME_TYPE_ARP, TRUE, 28u, mac));
  EXPECT_EQ(ETHIF_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  {
    uint8 detBeforeMain = detCount;
    EthIf_MainFunctionRx();
    EthIf_MainFunctionTx();
    EthIf_MainFunctionState();
    EXPECT_EQ(detBeforeMain, detCount); /* no DET from MainFunctions before init */
  }

  EthIf_Init(NULL);
  EXPECT_EQ(ETHIF_SID_INIT, detEvents[detCount - 1u].ApiId);
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);

  ethStub[ETH_CH0].Mode = ETH_MODE_ACTIVE;
  EthIf_Init(&EthIf_Config);
  EXPECT_EQ(0u, ethStub[0].InitCount); /* EthIf_Init does not call Eth_Init */
  EXPECT_EQ(ETH_MODE_ACTIVE, EthIf_Config.CtrlConfigs[ETHIF_CH0].Context->CtrlMode);
  EXPECT_TRUE(EthIf_Config.CtrlConfigs[ETHIF_CH0].Context->LinkUp);
  EXPECT_EQ(ETH_MODE_DOWN, EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->CtrlMode);
  EXPECT_FALSE(EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->LinkUp);

  forceGetModeRet = E_NOT_OK;
  EthIf_Init(&EthIf_Config);
  EXPECT_EQ(ETH_MODE_DOWN, EthIf_Config.CtrlConfigs[ETHIF_CH0].Context->CtrlMode);
}

// Spec: SWS_EthIf_00035, SWS_EthIf_00266
TEST_F(EthIfTest, SetControllerModeMapsWakeupAndDet) {
  Eth_ModeType mode;

  EthIf_Init(&EthIf_Config);
  EXPECT_EQ(E_NOT_OK, EthIf_SetControllerMode(2u, ETH_MODE_ACTIVE));
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, EthIf_SetControllerMode(ETHIF_CH0, (Eth_ModeType)0x77u));
  EXPECT_EQ(ETHIF_E_INV_MODE, detEvents[detCount - 1u].ErrorId);

  EXPECT_EQ(E_OK, EthIf_SetControllerMode(ETHIF_CH1, ETH_MODE_ACTIVE_WITH_WAKEUP_REQUEST));
  EXPECT_EQ(ETH_MODE_ACTIVE, ethStub[ETH_CH1].Mode);
  EXPECT_TRUE(EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->LinkUp);
  EXPECT_EQ(E_OK, EthIf_GetControllerMode(ETHIF_CH1, &mode));
  EXPECT_EQ(ETH_MODE_ACTIVE, mode);

  EXPECT_EQ(E_OK, EthIf_SetControllerMode(ETHIF_CH1, ETH_MODE_DOWN));
  EXPECT_EQ(ETH_MODE_DOWN, ethStub[ETH_CH1].Mode);
  EXPECT_FALSE(EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->LinkUp);
}

// Spec: SWS_EthIf_00040, SWS_EthIf_00041, SWS_EthIf_00042, SWS_EthIf_00043
TEST_F(EthIfTest, GetControllerModeUpdatesContextAndDet) {
  Eth_ModeType mode = ETH_MODE_DOWN;

  EthIf_Init(&EthIf_Config);
  EXPECT_EQ(E_NOT_OK, EthIf_GetControllerMode(ETHIF_CH0, NULL));
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  ethStub[ETH_CH0].Mode = ETH_MODE_ACTIVE;
  EXPECT_EQ(E_OK, EthIf_GetControllerMode(ETHIF_CH0, &mode));
  EXPECT_EQ(ETH_MODE_ACTIVE, mode);
  EXPECT_TRUE(EthIf_Config.CtrlConfigs[ETHIF_CH0].Context->LinkUp);
  ethStub[ETH_CH0].Mode = ETH_MODE_DOWN;
  EXPECT_EQ(E_OK, EthIf_GetControllerMode(ETHIF_CH0, &mode));
  EXPECT_FALSE(EthIf_Config.CtrlConfigs[ETHIF_CH0].Context->LinkUp);
  EXPECT_EQ(E_NOT_OK, EthIf_GetControllerMode(9u, &mode));
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);
}

// Spec: SWS_EthIf_00061, SWS_EthIf_00062, SWS_EthIf_00063, SWS_EthIf_00064, SWS_EthIf_00132
TEST_F(EthIfTest, PhysAddrForwardingAndDet) {
  uint8 mac[ETH_MAC_ADDR_LENGTH] = {0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, 0xFFu};
  uint8 readBack[ETH_MAC_ADDR_LENGTH];

  EthIf_Init(&EthIf_Config);
  memset(ethStub[ETH_CH0].PhysAddr, 0x33u, ETH_MAC_ADDR_LENGTH);
  memset(ethStub[ETH_CH1].PhysAddr, 0x55u, ETH_MAC_ADDR_LENGTH);
  EthIf_GetPhysAddr(ETHIF_CH1, readBack);
  EXPECT_EQ(0, memcmp(readBack, ethStub[ETH_CH1].PhysAddr, ETH_MAC_ADDR_LENGTH));

  EthIf_SetPhysAddr(ETHIF_CH1, mac);
  EXPECT_EQ(0, memcmp(ethStub[ETH_CH1].PhysAddr, mac, ETH_MAC_ADDR_LENGTH));
  EXPECT_EQ(0x33u, ethStub[ETH_CH0].PhysAddr[0]);

  EthIf_GetPhysAddr(ETHIF_CH0, NULL);
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EthIf_SetPhysAddr(ETHIF_CH0, NULL);
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EthIf_GetPhysAddr(9u, readBack);
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);
}

// Spec: SWS_EthIf_00134, SWS_EthIf_00135, SWS_EthIf_00139
TEST_F(EthIfTest, UpdatePhysAddrFilterForwardingAndDet) {
  uint8 mc[ETH_MAC_ADDR_LENGTH] = {0x01u, 0x00u, 0x5Eu, 0x00u, 0x00u, 0x01u};

  EthIf_Init(&EthIf_Config);
  EXPECT_EQ(E_OK, EthIf_UpdatePhysAddrFilter(ETHIF_CH1, mc, ETH_ADD_TO_FILTER));
  EXPECT_EQ(ETH_ADD_TO_FILTER, ethStub[ETH_CH1].FilterAction);
  ethStub[ETH_CH1].FilterRet = E_NOT_OK;
  EXPECT_EQ(E_NOT_OK, EthIf_UpdatePhysAddrFilter(ETHIF_CH1, mc, ETH_REMOVE_FROM_FILTER));
  EXPECT_EQ(ETH_REMOVE_FROM_FILTER, ethStub[ETH_CH1].FilterAction);
  EXPECT_EQ(E_NOT_OK, EthIf_UpdatePhysAddrFilter(ETHIF_CH1, NULL, ETH_ADD_TO_FILTER));
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, EthIf_UpdatePhysAddrFilter(9u, mc, ETH_ADD_TO_FILTER));
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);
}

// Spec: SWS_EthIf_00067
TEST_F(EthIfTest, ProvideTxBufferChecksFrameTypeModeAndForwards) {
  Eth_BufIdxType bufIdx = 0u;
  uint8 *bufPtr = NULL;
  uint16 len = 100u;

  EthIf_Init(&EthIf_Config);

  EXPECT_EQ(BUFREQ_E_NOT_OK,
            EthIf_ProvideTxBuffer(ETHIF_CH0, ETH_FRAME_TYPE_IPV4, 0u, NULL, &bufPtr, &len));
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(BUFREQ_E_NOT_OK, EthIf_ProvideTxBuffer(ETHIF_CH0, 0x1234u, 0u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(ETHIF_E_INV_FRAME_TYPE, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(BUFREQ_E_NOT_OK,
            EthIf_ProvideTxBuffer(ETHIF_CH0, ETH_FRAME_TYPE_IPV4, 0u, &bufIdx, &bufPtr, &len));

  EXPECT_EQ(E_OK, EthIf_SetControllerMode(ETHIF_CH1, ETH_MODE_ACTIVE));
  EXPECT_EQ(BUFREQ_OK,
            EthIf_ProvideTxBuffer(ETHIF_CH1, ETH_FRAME_TYPE_ARP, 4u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(2u, bufIdx);
  EXPECT_EQ(txPayload, bufPtr);
  EXPECT_EQ(4u, ethStub[ETH_CH1].Priority);
  EXPECT_EQ(100u, ethStub[ETH_CH1].LenByte);
  ethStub[ETH_CH1].BufRet = BUFREQ_E_BUSY;
  EXPECT_EQ(BUFREQ_E_BUSY,
            EthIf_ProvideTxBuffer(ETHIF_CH1, ETH_FRAME_TYPE_IPV4, 0u, &bufIdx, &bufPtr, &len));
}

// Spec: SWS_EthIf_00075
TEST_F(EthIfTest, TransmitChecksFrameTypeModeAndForwardsBytes) {
  uint8 dst[ETH_MAC_ADDR_LENGTH] = {0xDEu, 0xADu, 0xBEu, 0xEFu, 0xFEu, 0xEDu};
  uint8 i;

  EthIf_Init(&EthIf_Config);
  EXPECT_EQ(E_NOT_OK, EthIf_Transmit(ETHIF_CH0, 2u, ETH_FRAME_TYPE_ARP, TRUE, 28u, NULL));
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, EthIf_Transmit(ETHIF_CH0, 2u, 0x9999u, TRUE, 28u, dst));
  EXPECT_EQ(ETHIF_E_INV_FRAME_TYPE, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, EthIf_Transmit(ETHIF_CH0, 2u, ETH_FRAME_TYPE_ARP, TRUE, 28u, dst));

  EXPECT_EQ(E_OK, EthIf_SetControllerMode(ETHIF_CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(E_OK, EthIf_Transmit(ETHIF_CH0, 3u, ETH_FRAME_TYPE_IPV4, TRUE, 64u, dst));
  EXPECT_EQ(3u, ethStub[ETH_CH0].BufIdx);
  EXPECT_EQ(ETH_FRAME_TYPE_IPV4, ethStub[ETH_CH0].FrameType);
  EXPECT_EQ(TRUE, ethStub[ETH_CH0].TxConfirmation);
  EXPECT_EQ(64u, ethStub[ETH_CH0].LenByte);
  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    EXPECT_EQ(dst[i], ethStub[ETH_CH0].DestMac[i]);
  }
}

// Spec: SWS_EthIf_00085, SWS_EthIf_00086, SWS_EthIf_00087
TEST_F(EthIfTest, RxIndicationMapsEthIdxAndDispatchesPayload) {
  uint8 src[ETH_MAC_ADDR_LENGTH] = {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x22u};

  EthIf_Init(&EthIf_Config);

  EthIf_RxIndication(BAD_ETH_IDX, ETH_FRAME_TYPE_ARP, FALSE, src, txPayload, 40u);
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);

  EthIf_RxIndication(ETH_CH1, ETH_FRAME_TYPE_IPV4, TRUE, src, txPayload, 40u);
  EXPECT_EQ(1u, rxIndCount);
  EXPECT_EQ(ETHIF_CH1, rxCtrlIdx);
  EXPECT_EQ(ETH_FRAME_TYPE_IPV4, rxFrameType);
  EXPECT_EQ(40u, rxLen);
  EXPECT_EQ(0, memcmp(rxPayload, txPayload, 40u));
}

// Spec: SWS_EthIf_00091, SWS_EthIf_00092, SWS_EthIf_00093, SWS_EthIf_00255
TEST_F(EthIfTest, TxConfirmationMapsEthIdxAndDet) {
  EthIf_Init(&EthIf_Config);

  EthIf_TxConfirmation(BAD_ETH_IDX, 1u, E_OK);
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);

  EthIf_TxConfirmation(ETH_CH1, 3u, E_NOT_OK);
  EXPECT_EQ(1u, txConfCount);
  EXPECT_EQ(ETHIF_CH1, txCtrlIdx);
  EXPECT_EQ(3u, lastTxConfBufIdx);
  EXPECT_EQ(E_NOT_OK, lastTxConfResult);
}

// Spec: SWS_EthIf_00097, SWS_EthIf_00100, SWS_EthIf_00407
TEST_F(EthIfTest, MainFunctionsPollAllControllers) {
  EthIf_Init(&EthIf_Config);
  EthIf_MainFunctionRx();
  EthIf_MainFunctionTx();
  EXPECT_EQ(1u, ethStub[ETH_CH0].RecvCount);
  EXPECT_EQ(1u, ethStub[ETH_CH1].RecvCount);
  EXPECT_EQ(1u, ethStub[ETH_CH0].TxConfCount);
  EXPECT_EQ(1u, ethStub[ETH_CH1].TxConfCount);

  ethStub[ETH_CH0].Mode = ETH_MODE_ACTIVE;
  EthIf_MainFunctionState();
  EXPECT_TRUE(EthIf_Config.CtrlConfigs[ETHIF_CH0].Context->LinkUp);
  EXPECT_FALSE(EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->LinkUp);
  forceGetModeRet = E_NOT_OK;
  EthIf_MainFunctionState();
}

// Spec: SWS_EthIf_00088, SWS_EthIf_00082, SWS_EthIf_00114
TEST_F(EthIfTest, CtrlModeIndicationAndVersionInfo) {
  Std_VersionInfoType info;

  EthIf_Init(&EthIf_Config);
  EthIf_CtrlModeIndication(BAD_ETH_IDX, ETH_MODE_ACTIVE);
  EXPECT_EQ(ETHIF_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);

  EthIf_CtrlModeIndication(ETH_CH1, ETH_MODE_ACTIVE);
  EXPECT_EQ(ETH_MODE_ACTIVE, EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->CtrlMode);
  EXPECT_TRUE(EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->LinkUp);
  EthIf_CtrlModeIndication(ETH_CH1, ETH_MODE_DOWN);
  EXPECT_FALSE(EthIf_Config.CtrlConfigs[ETHIF_CH1].Context->LinkUp);

  EthIf_GetVersionInfo(NULL);
  EXPECT_EQ(ETHIF_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EthIf_GetVersionInfo(&info);
  EXPECT_EQ(STD_VENDOR_ID_AS, info.VendorId);
  EXPECT_EQ(MODULE_ID_ETHIF, info.ModuleId);
  EXPECT_EQ(1u, info.SwMajorVersion);
  EXPECT_EQ(0u, info.SwMinorVersion);
  EXPECT_EQ(0u, info.SwPatchVersion);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
