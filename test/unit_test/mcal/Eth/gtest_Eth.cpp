/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Unit test for general AUTOSAR Eth driver (R23-11, Document ID 430).
 * Lower layer Eth_Ac* and upper EthIf_* callbacks are stubbed; every test drives
 * only public Eth APIs and asserts the exact arguments passed to Eth_Ac* and
 * EthIf_*. Every TEST_F carries a "Spec:" comment naming the requirement.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstring>

extern "C" {
#include "ComStack_Types.h"
#include "Det.h"
#include "Eth.h"
#include "EthIf.h"
#include "Eth_Config.h"
#include "Modules.h"
#include "Std_Types.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define CH0 0u
#define CH1 1u
#define INVALID_CTRL 2u
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint8 InitCount;
  uint8 Mode;
  uint8 PhysAddr[ETH_MAC_ADDR_LENGTH];
  uint8 FilterAddr[4][ETH_MAC_ADDR_LENGTH];
  uint8 FilterCount;
  uint8 Priority;
  Eth_BufIdxType BufIdx;
  uint8 *BufPtr;
  uint16 LenByte;
  Eth_FrameType FrameType;
  boolean TxConfirmation;
  uint8 DestMac[ETH_MAC_ADDR_LENGTH];
  uint8 Frame[ETH_MAX_FRAME_LENGTH];
  uint16 FrameLen;
  uint8 ReceiveCount;
  uint8 RejectMode;
  uint8 ConfirmPending;
  Std_ReturnType ConfirmResult;
  Eth_BufIdxType ConfirmBufIdx;
} AcStubType;

typedef struct {
  uint16 ModuleId;
  uint8 ApiId;
  uint8 ErrorId;
} DetEventType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static AcStubType acStub[2];
static DetEventType detEvents[16];
static uint8 detCount;
static uint8 rxIndCount;
static uint8 txConfCount;
static Eth_BufIdxType txConfBufIdx;
static Std_ReturnType txConfResult;
static uint8 txConfCtrlIdx;
static uint8 txPayload[64];
/* ================================ [ LOCALS    ] ============================================== */
static uint8 AcChannel(const Eth_CtrlConfigType *configPtr) {
  return (uint8)(uintptr_t)configPtr->AcContext;
}

static void ResetStubs(void) {
  uint8 i;
  uint8 j;

  memset(acStub, 0, sizeof(acStub));
  memset(detEvents, 0, sizeof(detEvents));
  detCount = 0u;
  rxIndCount = 0u;
  txConfCount = 0u;
  txConfBufIdx = 0u;
  txConfResult = E_NOT_OK;
  txConfCtrlIdx = 0xFFu;
  for (i = 0u; i < 2u; i++) {
    acStub[i].Mode = ETH_MODE_DOWN;
    acStub[i].RejectMode = 0xFFu;
    for (j = 0u; j < ETH_MAC_ADDR_LENGTH; j++) {
      acStub[i].PhysAddr[j] = 0u;
      acStub[i].Frame[j] = 0u;
    }
  }
  for (j = 0u; j < sizeof(txPayload); j++) {
    txPayload[j] = (uint8)(j + 1u);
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

void EthIf_RxIndication(uint8 CtrlIdx, Eth_FrameType FrameType, boolean IsBroadcast,
                        const uint8 *PhysAddrPtr, const uint8 *DataPtr, uint16 LenByte) {
  (void)CtrlIdx;
  (void)FrameType;
  (void)IsBroadcast;
  (void)PhysAddrPtr;
  (void)DataPtr;
  (void)LenByte;
  rxIndCount++;
}

void EthIf_TxConfirmation(uint8 CtrlIdx, Eth_BufIdxType BufIdx, Std_ReturnType Result) {
  txConfCtrlIdx = CtrlIdx;
  txConfBufIdx = BufIdx;
  txConfResult = Result;
  txConfCount++;
}

void Eth_AcInit(const Eth_CtrlConfigType *configPtr) {
  uint8 ch = AcChannel(configPtr);
  uint8 i;

  acStub[ch].InitCount++;
  acStub[ch].Mode = ETH_MODE_DOWN;
  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    acStub[ch].PhysAddr[i] = configPtr->PhysAddr[i];
  }
}

void Eth_AcSetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType mode) {
  AcStubType *stub = &acStub[AcChannel(configPtr)];

  if (stub->RejectMode != mode) {
    stub->Mode = mode;
  }
}

void Eth_AcGetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType *modePtr) {
  *modePtr = (Eth_ModeType)acStub[AcChannel(configPtr)].Mode;
}

void Eth_AcGetPhysAddr(const Eth_CtrlConfigType *configPtr, uint8 *physAddrPtr) {
  uint8 ch = AcChannel(configPtr);
  uint8 i;

  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    physAddrPtr[i] = acStub[ch].PhysAddr[i];
  }
}

void Eth_AcSetPhysAddr(const Eth_CtrlConfigType *configPtr, const uint8 *physAddrPtr) {
  uint8 ch = AcChannel(configPtr);
  uint8 i;

  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    acStub[ch].PhysAddr[i] = physAddrPtr[i];
  }
}

Std_ReturnType Eth_AcUpdatePhysAddrFilter(const Eth_CtrlConfigType *configPtr,
                                          const uint8 *physAddrPtr, Eth_FilterActionType action) {
  AcStubType *stub = &acStub[AcChannel(configPtr)];
  Std_ReturnType ret = E_NOT_OK;
  uint8 i;
  uint8 j;

  if (ETH_ADD_TO_FILTER == action) {
    if (stub->FilterCount < 4u) {
      for (j = 0u; j < ETH_MAC_ADDR_LENGTH; j++) {
        stub->FilterAddr[stub->FilterCount][j] = physAddrPtr[j];
      }
      stub->FilterCount++;
      ret = E_OK;
    }
  } else {
    for (i = 0u; i < stub->FilterCount; i++) {
      if (0 == memcmp(stub->FilterAddr[i], physAddrPtr, ETH_MAC_ADDR_LENGTH)) {
        for (j = i; j + 1u < stub->FilterCount; j++) {
          memcpy(stub->FilterAddr[j], stub->FilterAddr[j + 1u], ETH_MAC_ADDR_LENGTH);
        }
        stub->FilterCount--;
        ret = E_OK;
        break;
      }
    }
  }

  return ret;
}

BufReq_ReturnType Eth_AcProvideTxBuffer(const Eth_CtrlConfigType *configPtr, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr) {
  AcStubType *stub = &acStub[AcChannel(configPtr)];
  BufReq_ReturnType ret = BUFREQ_OK;

  stub->Priority = priority;
  stub->BufIdx = 1u;
  stub->BufPtr = &txPayload[0];
  *bufIdxPtr = 1u;
  *bufPtr = &txPayload[0];
  if (*lenBytePtr > (ETH_MAX_FRAME_LENGTH - ETH_HEADER_LENGTH)) {
    *lenBytePtr = ETH_MAX_FRAME_LENGTH - ETH_HEADER_LENGTH;
    ret = BUFREQ_E_OVFL;
  }
  stub->LenByte = *lenBytePtr;

  return ret;
}

Std_ReturnType Eth_AcTransmit(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType bufIdx,
                              Eth_FrameType frameType, boolean txConfirmation, uint16 lenByte,
                              const uint8 *physAddrPtr) {
  AcStubType *stub = &acStub[AcChannel(configPtr)];
  uint8 i;

  /* assemble 14-byte Ethernet header from the arguments given to the adapter */
  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    stub->Frame[i] = physAddrPtr[i];
    stub->Frame[6u + i] = stub->PhysAddr[i];
    stub->DestMac[i] = physAddrPtr[i];
  }
  stub->Frame[12] = (uint8)(frameType >> 8);
  stub->Frame[13] = (uint8)(frameType & 0xFFu);
  if (lenByte > sizeof(txPayload)) {
    lenByte = sizeof(txPayload);
  }
  memcpy(&stub->Frame[ETH_HEADER_LENGTH], txPayload, lenByte);
  stub->FrameLen = ETH_HEADER_LENGTH + lenByte;
  stub->BufIdx = bufIdx;
  stub->FrameType = frameType;
  stub->TxConfirmation = txConfirmation;
  stub->LenByte = lenByte;
  stub->ConfirmPending = (TRUE == txConfirmation) ? 1u : 0u;

  return E_OK;
}

void Eth_AcReceive(const Eth_CtrlConfigType *configPtr) {
  acStub[AcChannel(configPtr)].ReceiveCount++;
}

Std_ReturnType Eth_AcTxConfirmation(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType *bufIdxPtr,
                                    Std_ReturnType *resultPtr) {
  AcStubType *stub = &acStub[AcChannel(configPtr)];
  Std_ReturnType ret = E_NOT_OK;

  if (0u != stub->ConfirmPending) {
    stub->ConfirmPending = 0u;
    *bufIdxPtr = stub->BufIdx;
    *resultPtr = stub->ConfirmResult;
    ret = E_OK;
  }

  return ret;
}

Std_ReturnType Eth_AcGetLinkState(const Eth_CtrlConfigType *configPtr, boolean *linkUpPtr) {
  *linkUpPtr = (ETH_MODE_ACTIVE == acStub[AcChannel(configPtr)].Mode) ? TRUE : FALSE;
  return E_OK;
}
}
/* ================================ [ FUNCTIONS ] ============================================== */
class EthTest : public ::testing::Test {
protected:
  void SetUp() override {
    ResetStubs();
  }
};

// Spec: SWS_Eth_00027, SWS_Eth_00028, SWS_Eth_00280, SWS_Eth_91011, SWS_Eth_00043,
// SWS_Eth_00048, SWS_Eth_00081, SWS_Eth_00090, SWS_Eth_00097, SWS_Eth_00106
TEST_F(EthTest, UninitAndInitDetValidation) {
  Eth_ModeType mode = ETH_MODE_ACTIVE;
  Eth_RxStatusType status = ETH_RECEIVED;
  Std_VersionInfoType info;
  uint8 buf[ETH_MAC_ADDR_LENGTH] = {0};
  uint8 *bufPtr = NULL;
  Eth_BufIdxType bufIdx = 0u;
  uint16 len = 64u;

  /* ethConfig is NULL until the first successful Eth_Init. */
  EXPECT_EQ(E_NOT_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(MODULE_ID_ETH, detEvents[detCount - 1u].ModuleId);
  EXPECT_EQ(ETH_SID_SET_CONTROLLER_MODE, detEvents[detCount - 1u].ApiId);
  EXPECT_EQ(E_NOT_OK, Eth_GetControllerMode(CH0, &mode));
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(ETH_SID_GET_CONTROLLER_MODE, detEvents[detCount - 1u].ApiId);
  Eth_GetPhysAddr(CH0, buf);
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  Eth_SetPhysAddr(CH0, buf);
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, Eth_UpdatePhysAddrFilter(CH0, buf, ETH_ADD_TO_FILTER));
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(BUFREQ_E_NOT_OK, Eth_ProvideTxBuffer(CH0, 0u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, Eth_Transmit(CH0, 0u, ETH_FRAME_TYPE_ARP, TRUE, 28u, buf));
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  Eth_Receive(CH0, 0u, &status);
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  Eth_TxConfirmation(CH0);
  EXPECT_EQ(ETH_E_UNINIT, detEvents[detCount - 1u].ErrorId);
  Eth_GetVersionInfo(&info);

  Eth_Init(NULL);
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(ETH_SID_INIT, detEvents[detCount - 1u].ApiId);

  Eth_Init(&Eth_Config);
  EXPECT_EQ(1u, acStub[CH0].InitCount);
  EXPECT_EQ(1u, acStub[CH1].InitCount);
  EXPECT_EQ(ETH_MODE_DOWN, acStub[CH0].Mode);
  EXPECT_EQ(ETH_MODE_DOWN, acStub[CH1].Mode);
  EXPECT_EQ(0xDEu, acStub[CH0].PhysAddr[0]);
  EXPECT_EQ(0x02u, acStub[CH1].PhysAddr[0]);
}

// Spec: SWS_Eth_91009, SWS_Eth_00276, SWS_Eth_00043, SWS_Eth_00044, SWS_Eth_00045,
// SWS_Eth_00129, SWS_Eth_00301, SWS_Eth_00281
TEST_F(EthTest, SetControllerModePerChannelAndInvalidMode) {
  Eth_Init(&Eth_Config);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(ETH_MODE_ACTIVE, acStub[CH0].Mode);
  EXPECT_EQ(ETH_MODE_DOWN, acStub[CH1].Mode);

  EXPECT_EQ(E_NOT_OK, Eth_SetControllerMode(CH1, (Eth_ModeType)0x77u));
  EXPECT_EQ(ETH_SID_SET_CONTROLLER_MODE, detEvents[detCount - 1u].ApiId);
  EXPECT_EQ(ETH_E_INV_MODE, detEvents[detCount - 1u].ErrorId);

  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH1, ETH_MODE_ACTIVE));
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH1, ETH_MODE_DOWN));
  EXPECT_EQ(ETH_MODE_DOWN, acStub[CH1].Mode);
  EXPECT_EQ(ETH_MODE_ACTIVE, acStub[CH0].Mode);
}

// Spec: SWS_Eth_91010, SWS_Eth_00044, SWS_Eth_00016
TEST_F(EthTest, GetControllerModeDetValidation) {
  Eth_ModeType mode = ETH_MODE_ACTIVE;

  Eth_Init(&Eth_Config);
  EXPECT_EQ(E_NOT_OK, Eth_GetControllerMode(INVALID_CTRL, &mode));
  EXPECT_EQ(ETH_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, Eth_GetControllerMode(CH0, NULL));
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);

  acStub[CH1].Mode = ETH_MODE_ACTIVE;
  EXPECT_EQ(E_OK, Eth_GetControllerMode(CH1, &mode));
  EXPECT_EQ(ETH_MODE_ACTIVE, mode);
}

// Spec: SWS_Eth_00052, SWS_Eth_00053, SWS_Eth_00139, SWS_Eth_00151
TEST_F(EthTest, PhysAddrReadWriteKeepsSinglePerChannelCopy) {
  uint8 mac[ETH_MAC_ADDR_LENGTH] = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u};
  uint8 readBack[ETH_MAC_ADDR_LENGTH];

  Eth_Init(&Eth_Config);
  Eth_GetPhysAddr(CH0, NULL);
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);

  Eth_GetPhysAddr(CH0, readBack);
  EXPECT_EQ(0, memcmp(readBack, Eth_Config.CtrlConfigs[CH0].PhysAddr, ETH_MAC_ADDR_LENGTH));
  Eth_SetPhysAddr(CH0, mac);
  Eth_GetPhysAddr(CH0, readBack);
  EXPECT_EQ(0, memcmp(readBack, mac, ETH_MAC_ADDR_LENGTH));
  EXPECT_EQ(0, memcmp(acStub[CH0].PhysAddr, mac, ETH_MAC_ADDR_LENGTH));
  EXPECT_EQ(0x02u, acStub[CH1].PhysAddr[0]);

  Eth_SetPhysAddr(CH0, NULL);
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
}

// Spec: SWS_Eth_00150, SWS_Eth_00152, SWS_Eth_00245
TEST_F(EthTest, UpdatePhysAddrFilterAddRemoveAndDet) {
  uint8 mc1[ETH_MAC_ADDR_LENGTH] = {0x01u, 0x00u, 0x5Eu, 0x00u, 0x00u, 0x01u};
  uint8 mc2[ETH_MAC_ADDR_LENGTH] = {0x01u, 0x00u, 0x5Eu, 0x00u, 0x00u, 0x02u};

  Eth_Init(&Eth_Config);
  EXPECT_EQ(E_NOT_OK, Eth_UpdatePhysAddrFilter(CH0, NULL, ETH_ADD_TO_FILTER));
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, Eth_UpdatePhysAddrFilter(CH0, mc1, (Eth_FilterActionType)0x99u));
  EXPECT_EQ(ETH_E_INV_PARAM, detEvents[detCount - 1u].ErrorId);

  EXPECT_EQ(E_OK, Eth_UpdatePhysAddrFilter(CH0, mc1, ETH_ADD_TO_FILTER));
  EXPECT_EQ(E_OK, Eth_UpdatePhysAddrFilter(CH0, mc2, ETH_ADD_TO_FILTER));
  EXPECT_EQ(2u, acStub[CH0].FilterCount);
  EXPECT_EQ(0u, acStub[CH1].FilterCount);
  EXPECT_EQ(E_OK, Eth_UpdatePhysAddrFilter(CH0, mc1, ETH_REMOVE_FROM_FILTER));
  EXPECT_EQ(1u, acStub[CH0].FilterCount);
  EXPECT_EQ(0, memcmp(acStub[CH0].FilterAddr[0], mc2, ETH_MAC_ADDR_LENGTH));
  EXPECT_EQ(E_NOT_OK, Eth_UpdatePhysAddrFilter(CH0, mc1, ETH_REMOVE_FROM_FILTER));
}

// Spec: SWS_Eth_00077, SWS_Eth_00078, SWS_Eth_00079, SWS_Eth_00080,
// SWS_Eth_00081, SWS_Eth_00082, SWS_Eth_00083, SWS_Eth_00084, SWS_Eth_00085
TEST_F(EthTest, ProvideTxBufferForwardsLengthPriorityAndDet) {
  BufReq_ReturnType ret;
  Eth_BufIdxType bufIdx = 0u;
  uint8 *bufPtr = NULL;
  uint16 len = 64u;

  Eth_Init(&Eth_Config);
  EXPECT_EQ(BUFREQ_E_NOT_OK, Eth_ProvideTxBuffer(CH0, 0u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(ETH_E_INV_MODE, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH1, ETH_MODE_ACTIVE));
  EXPECT_EQ(BUFREQ_E_NOT_OK, Eth_ProvideTxBuffer(CH0, 0u, NULL, &bufPtr, &len));
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(BUFREQ_E_NOT_OK, Eth_ProvideTxBuffer(INVALID_CTRL, 0u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(ETH_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);

  ret = Eth_ProvideTxBuffer(CH1, 3u, &bufIdx, &bufPtr, &len);
  EXPECT_EQ(BUFREQ_OK, ret);
  EXPECT_EQ(1u, bufIdx);
  EXPECT_EQ(64u, len);
  EXPECT_EQ(txPayload, bufPtr);
  EXPECT_EQ(3u, acStub[CH1].Priority);

  len = 2000u;
  EXPECT_EQ(BUFREQ_E_OVFL, Eth_ProvideTxBuffer(CH0, 0u, &bufIdx, &bufPtr, &len));
  EXPECT_EQ(ETH_MAX_FRAME_LENGTH - ETH_HEADER_LENGTH, len);
}

// Spec: SWS_Eth_00087, SWS_Eth_00088, SWS_Eth_00090, SWS_Eth_00091,
// SWS_Eth_00092, SWS_Eth_00093, SWS_Eth_00129
TEST_F(EthTest, TransmitAssemblesHeaderBytesAndChecksMode) {
  uint8 dst[ETH_MAC_ADDR_LENGTH] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
  uint16 i;

  Eth_Init(&Eth_Config);
  EXPECT_EQ(E_NOT_OK, Eth_Transmit(CH0, 0u, ETH_FRAME_TYPE_ARP, TRUE, 28u, dst));
  EXPECT_EQ(ETH_E_INV_MODE, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));

  EXPECT_EQ(E_NOT_OK, Eth_Transmit(CH0, 0u, ETH_FRAME_TYPE_ARP, TRUE, 28u, NULL));
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_OK, Eth_Transmit(CH0, 1u, ETH_FRAME_TYPE_IPV4, TRUE, 64u, dst));

  EXPECT_EQ(ETH_HEADER_LENGTH + 64u, acStub[CH0].FrameLen);
  EXPECT_EQ(1u, acStub[CH0].BufIdx);
  for (i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    EXPECT_EQ(dst[i], acStub[CH0].Frame[i]);
    EXPECT_EQ(Eth_Config.CtrlConfigs[CH0].PhysAddr[i], acStub[CH0].Frame[6u + i]);
  }
  EXPECT_EQ(0x08u, acStub[CH0].Frame[12]);
  EXPECT_EQ(0x00u, acStub[CH0].Frame[13]);
  EXPECT_EQ(1u, acStub[CH0].TxConfirmation);
  for (i = 0u; i < 64u; i++) {
    EXPECT_EQ(txPayload[i], acStub[CH0].Frame[ETH_HEADER_LENGTH + i]);
  }
  EXPECT_EQ(0u, acStub[CH1].FrameLen);
}

// Spec: SWS_Eth_00095, SWS_Eth_00097, SWS_Eth_00098, SWS_Eth_00132, SWS_Eth_00162
TEST_F(EthTest, ReceiveChecksQueueAndDispatchesToAdapter) {
  Eth_RxStatusType status = ETH_RECEIVED;

  Eth_Init(&Eth_Config);
  Eth_Receive(CH0, 0u, &status); /* DOWN: rejected with ETH_E_INV_MODE */
  EXPECT_EQ(ETH_E_INV_MODE, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(0u, acStub[CH0].ReceiveCount);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));

  Eth_Receive(CH0, 0u, &status);
  EXPECT_EQ(ETH_NOT_RECEIVED, status);
  EXPECT_EQ(1u, acStub[CH0].ReceiveCount);
  EXPECT_EQ(0u, acStub[CH1].ReceiveCount);

  Eth_Receive(CH0, 0u, NULL);
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  Eth_Receive(CH0, 1u, &status); /* CH0 has 1 Rx queue */
  EXPECT_EQ(ETH_E_INV_PARAM, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH1, ETH_MODE_ACTIVE));
  Eth_Receive(CH1, 1u, &status); /* CH1 has 2 Rx queues */
  EXPECT_EQ(1u, acStub[CH1].ReceiveCount);
}

// Spec: SWS_Eth_00100, SWS_Eth_00101, SWS_Eth_00102, SWS_Eth_00103
TEST_F(EthTest, TxConfirmationDrainsPendingBuffers) {
  Eth_Init(&Eth_Config);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(E_OK, Eth_Transmit(CH0, 1u, ETH_FRAME_TYPE_ARP, TRUE, 28u,
                               Eth_Config.CtrlConfigs[CH0].PhysAddr));
  acStub[CH0].ConfirmResult = E_OK;

  Eth_TxConfirmation(CH0);
  EXPECT_EQ(1u, txConfCount);
  EXPECT_EQ(CH0, txConfCtrlIdx);
  EXPECT_EQ(1u, txConfBufIdx);
  EXPECT_EQ(E_OK, txConfResult);
  Eth_TxConfirmation(CH0);
  EXPECT_EQ(1u, txConfCount);

  acStub[CH0].ConfirmResult = E_NOT_OK;
  EXPECT_EQ(E_OK, Eth_Transmit(CH0, 3u, ETH_FRAME_TYPE_IPV4, TRUE, 20u,
                               Eth_Config.CtrlConfigs[CH0].PhysAddr));
  Eth_TxConfirmation(CH0);
  EXPECT_EQ(2u, txConfCount);
  EXPECT_EQ(3u, txConfBufIdx);
  EXPECT_EQ(E_NOT_OK, txConfResult);

  Eth_TxConfirmation(INVALID_CTRL);
  EXPECT_EQ(ETH_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);
}

// Spec: SWS_Eth_00078, SWS_Eth_00084, SWS_Eth_00085, SWS_Eth_00091, SWS_Eth_00276,
// SWS_Eth_00281
TEST_F(EthTest, DetPointerChecksAndModeChangeFailure) {
  uint8 dst[ETH_MAC_ADDR_LENGTH] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
  Eth_BufIdxType bufIdx = 0u;
  uint8 *bufPtr = NULL;
  uint16 len = 64u;

  Eth_Init(&Eth_Config);
  EXPECT_EQ(E_OK, Eth_SetControllerMode(CH0, ETH_MODE_ACTIVE));
  EXPECT_EQ(BUFREQ_E_NOT_OK, Eth_ProvideTxBuffer(CH0, 0u, &bufIdx, NULL, &len));
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(BUFREQ_E_NOT_OK, Eth_ProvideTxBuffer(CH0, 0u, &bufIdx, &bufPtr, NULL));
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, Eth_Transmit(INVALID_CTRL, 1u, ETH_FRAME_TYPE_IPV4, TRUE, 20u, dst));
  EXPECT_EQ(ETH_E_INV_CTRL_IDX, detEvents[detCount - 1u].ErrorId);

  acStub[CH0].RejectMode = ETH_MODE_DOWN;
  EXPECT_EQ(E_NOT_OK, Eth_SetControllerMode(CH0, ETH_MODE_DOWN));
  EXPECT_EQ(ETH_MODE_ACTIVE, acStub[CH0].Mode);
}

// Spec: SWS_Eth_00106, SWS_Eth_91011, SWS_Eth_00160, SWS_Eth_00161, SWS_Eth_00162, SWS_Eth_00163
TEST_F(EthTest, VersionInfoAndTypes) {
  Std_VersionInfoType info;

  Eth_GetVersionInfo(NULL);
  EXPECT_EQ(ETH_E_PARAM_POINTER, detEvents[0].ErrorId);
  Eth_GetVersionInfo(&info);
  EXPECT_EQ(STD_VENDOR_ID_AS, info.VendorId);
  EXPECT_EQ(MODULE_ID_ETH, info.ModuleId);
  EXPECT_EQ(1u, info.SwMajorVersion);
  EXPECT_EQ(0u, info.SwMinorVersion);
  EXPECT_EQ(0u, info.SwPatchVersion);
  EXPECT_EQ(0u, (uint8)ETH_MODE_DOWN);
  EXPECT_EQ(1u, (uint8)ETH_MODE_ACTIVE);
  EXPECT_EQ(2u, (uint8)ETH_MODE_ACTIVE_WITH_WAKEUP_REQUEST);
  EXPECT_EQ(3u, (uint8)ETH_MODE_ACTIVE_TX_OFFLINE);
  EXPECT_EQ(0x0800u, (uint16)ETH_FRAME_TYPE_IPV4);
  EXPECT_EQ(0x0806u, (uint16)ETH_FRAME_TYPE_ARP);
  EXPECT_EQ(0u, (uint8)ETH_ADD_TO_FILTER);
  EXPECT_EQ(1u, (uint8)ETH_REMOVE_FROM_FILTER);
  EXPECT_EQ(0u, (uint8)ETH_RECEIVED);
  EXPECT_EQ(1u, (uint8)ETH_NOT_RECEIVED);
  EXPECT_EQ(2u, (uint8)ETH_RECEIVED_MORE_DATA_AVAILABLE);
  EXPECT_EQ(0x01u, ETH_E_INV_CTRL_IDX);
  EXPECT_EQ(0x02u, ETH_E_UNINIT);
  EXPECT_EQ(0x03u, ETH_E_PARAM_POINTER);
  EXPECT_EQ(0x04u, ETH_E_INV_PARAM);
  EXPECT_EQ(0x05u, ETH_E_INV_MODE);
  EXPECT_EQ(0x06u, ETH_E_INV_CLKUNIT_IDX);
  Eth_MainFunction();
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
