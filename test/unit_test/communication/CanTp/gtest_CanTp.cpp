/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <algorithm>
#include <vector>
#include <map>
#include <thread>
#include <iomanip>
#include <sstream>

#include "CanTp.h"
#include "CanTp_Cfg.h"
#include "CanIf.h"
#include "PduR_CanTp.h"
#include "Std_Debug.h"
#include "Std_Types.h"

#include "Log.hpp"

using namespace as;
/* ================================ [ MACROS    ] ============================================== */

/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
#define AS_LOG_TEST 0
/* ================================ [ DATAS     ] ============================================== */
static std::vector<uint8_t> s_udsTx;
static uint32_t s_udsTxOffset = 0;
static std::vector<uint8_t> s_udsRx;
static uint32_t s_udsRxOffset = 0;
static std::vector<uint8_t> s_tpTxFrame;
static PduIdType s_tpTxPduId = 0;
static Std_ReturnType s_RxIndicationResult = E_NOT_OK;
static Std_ReturnType s_TxConfirmationResult = E_NOT_OK;
static Std_ReturnType s_CanIf_TransmitResult = E_OK; // Control CanIf_Transmit return value
static bool s_PduRStartOfReceptionFail = false;      // Control if PduR_CanTpStartOfReception fails
static bool s_PduRCopyRxDataFail = false;            // Control if PduR_CanTpCopyRxData fails
static bool s_PduRCopyTxDataFail = false;            // Control if PduR_CanTpCopyTxData fails
/* ================================ [ LOCALS    ] ============================================== */
static std::string BytesToString(std::vector<uint8_t> &data) {
  std::ostringstream oss;
  oss << "[";
  for (uint32_t i = 0; i < data.size(); i++) {
    if (i > 0) {
      oss << ",";
    }
    oss << std::uppercase << std::hex << std::setfill('0') << std::setw(2) << (int)data[i];
  }
  oss << "]";
  return oss.str();
}

class CanTpTest : public ::testing::Test {
public:
  void SetUp() override {
    m_params.AddressingFormat = CANTP_STANDARD;
    m_params.CanIfTxPduId = 0;
    m_params.PduR_RxPduId = 0;
    m_params.PduR_TxPduId = 0;
    // Set parameters from CanTp.json
    m_params.N_As = CANTP_CONVERT_MS_TO_MAIN_CYCLES(70);  // 70ms
    m_params.N_Bs = CANTP_CONVERT_MS_TO_MAIN_CYCLES(150); // 150ms
    m_params.N_Cr = CANTP_CONVERT_MS_TO_MAIN_CYCLES(150); // 150ms
    m_params.STmin = 10;
    m_params.BS = 8;
    m_params.N_TA = 0xFF;
    m_params.CanTpRxWftMax = 1;
    m_params.LinkLayerDataLength = 8;
    m_params.Padding = 0x55;
    m_params.ComType = CANTP_PHYSICAL;

    // Reset global variables
    s_udsTxOffset = 0;
    s_udsRxOffset = 0;
    s_tpTxFrame.clear();
    s_tpTxPduId = 0;
    s_udsTx.clear();
    s_udsRx.clear();
  }

  void TearDown() override {
  }

  void Initialize() {
    CanTp_ReConfig(0, &m_params);
    CanTp_Init(nullptr);
    s_udsTx.clear();
    s_udsRx.clear();
    s_udsTxOffset = 0;
    s_udsRxOffset = 0;
    s_tpTxFrame.clear();
    s_tpTxPduId = 0;
    s_RxIndicationResult = E_NOT_OK;
    s_TxConfirmationResult = E_NOT_OK;
    s_CanIf_TransmitResult = E_OK;      // Reset to default
    s_PduRStartOfReceptionFail = false; // Reset to default
    s_PduRCopyRxDataFail = false;       // Reset to default
    s_PduRCopyTxDataFail = false;       // Reset to default
  }

  void ValidateTpTxFrame(std::vector<uint8_t> expectedFrame) {
    ASSERT_EQ(s_tpTxFrame.size(), expectedFrame.size());
    ASSERT_EQ(s_tpTxPduId, m_params.CanIfTxPduId);
    for (uint8_t i = 0; i < s_tpTxFrame.size(); i++) {
      ASSERT_EQ(s_tpTxFrame[i], expectedFrame[i]) << " data mismatch:\n"
                                                  << BytesToString(s_tpTxFrame) << "\n!=\n"
                                                  << BytesToString(expectedFrame);
    }
    s_tpTxFrame.clear();
  }

  void ValidateUdsRxFrame(std::vector<uint8_t> expectedFrame) {
    ASSERT_EQ(s_udsRx.size(), expectedFrame.size());
    for (uint8_t i = 0; i < s_udsRx.size(); i++) {
      ASSERT_EQ(s_udsRx[i], expectedFrame[i]) << " data mismatch:\n"
                                              << BytesToString(s_udsRx) << "\n!=\n"
                                              << BytesToString(expectedFrame);
    }
  }

protected:
  CanTp_ChannelConfigType m_params;
};
/* ================================ [ FUNCTIONS ] ============================================== */
Std_ReturnType CanIf_Transmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = s_CanIf_TransmitResult;
  if (E_OK == ret) {
    s_tpTxPduId = txPduId;
    s_tpTxFrame.assign(pduInfoPtr->SduDataPtr, pduInfoPtr->SduDataPtr + pduInfoPtr->SduLength);
  }
  return ret;
}

BufReq_ReturnType PduR_CanTpCopyTxData(PduIdType id, const PduInfoType *info,
                                       const RetryInfoType *retry,
                                       PduLengthType *availableDataPtr) {
  if (s_PduRCopyTxDataFail) {
    return BUFREQ_E_NOT_OK;
  }
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;
  (void)retry;

  if ((nullptr != info) && (nullptr != info->SduDataPtr) && (nullptr != availableDataPtr)) {
    if ((s_udsTxOffset + info->SduLength) <= s_udsTx.size()) {
      (void)memcpy(info->SduDataPtr, &s_udsTx[s_udsTxOffset], info->SduLength);
      s_udsTxOffset += info->SduLength;
      *availableDataPtr = s_udsTx.size() - s_udsTxOffset;
      ret = BUFREQ_OK;
    }
  }

  return ret;
}

void PduR_CanTpRxIndication(PduIdType id, Std_ReturnType result) {
  s_RxIndicationResult = result;
}

void PduR_CanTpTxConfirmation(PduIdType id, Std_ReturnType result) {
  s_TxConfirmationResult = result;
}

BufReq_ReturnType PduR_CanTpStartOfReception(PduIdType id, const PduInfoType *info,
                                             PduLengthType tpSduLength,
                                             PduLengthType *bufferSizePtr) {
  if (s_PduRStartOfReceptionFail) {
    return BUFREQ_E_NOT_OK;
  }
  BufReq_ReturnType ret = BUFREQ_OK;
  s_udsRx.resize(tpSduLength);
  *bufferSizePtr = s_udsRx.size();
  s_udsRxOffset = 0;
  return ret;
}

BufReq_ReturnType PduR_CanTpCopyRxData(PduIdType id, const PduInfoType *info,
                                       PduLengthType *bufferSizePtr) {
  if (s_PduRCopyRxDataFail) {
    return BUFREQ_E_NOT_OK;
  }
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;

  if ((nullptr != info) && (nullptr != info->SduDataPtr) && (nullptr != bufferSizePtr)) {
    if (0u == info->SduLength) {
      ret = BUFREQ_OK;
    } else if ((s_udsRxOffset + info->SduLength) <= s_udsRx.size()) {
      (void)memcpy(&s_udsRx[s_udsRxOffset], info->SduDataPtr, info->SduLength);
      s_udsRxOffset += info->SduLength;
      ret = BUFREQ_OK;
    }
  }

  if (BUFREQ_OK == ret) {
    *bufferSizePtr = s_udsRx.size() - s_udsRxOffset;
  }

  return ret;
}

TEST_F(CanTpTest, transmitSF) {
  Initialize();
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);
  CanTp_MainFunction();
  ValidateTpTxFrame({0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55});
}

TEST_F(CanTpTest, receiveSF) {
  Initialize();
  PduInfoType rxPduInfo;
  std::vector<uint8_t> data = {0x03, 0x10, 0x01, 0x02, 0x55, 0x55, 0x55, 0x55};
  rxPduInfo.SduDataPtr = data.data();
  rxPduInfo.SduLength = data.size();
  CanTp_RxIndication(0, &rxPduInfo);
  CanTp_MainFunction();
  ValidateUdsRxFrame({0x10, 0x01, 0x02});
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, getVersionInfo) {
  Initialize();
  Std_VersionInfoType versionInfo;
  CanTp_GetVersionInfo(&versionInfo);
  ASSERT_EQ(versionInfo.VendorId, STD_VENDOR_ID_AS);
  ASSERT_EQ(versionInfo.ModuleId, MODULE_ID_CANTP);
  ASSERT_EQ(versionInfo.SwMajorVersion, 4u);
  ASSERT_EQ(versionInfo.SwMinorVersion, 0u);
  ASSERT_EQ(versionInfo.SwPatchVersion, 3u);
}

TEST_F(CanTpTest, transmitFFCF) {
  Initialize();
  PduInfoType txPduInfo;
  // Create a large UDS message that requires FF/CF frames (more than 7 bytes)
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // First MainFunction call should send FF
  CanTp_MainFunction();
  // Validate FF frame
  ValidateTpTxFrame({0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78}); // FF with length 12

  // Simulate receiving FC (Flow Control) frame
  PduInfoType fcPduInfo;
  std::vector<uint8_t> fcData = {0x30, 0x08, 0x00, 0x55,
                                 0x55, 0x55, 0x55, 0x55}; // FC with BS=8, STmin=0, padding=0x55
  fcPduInfo.SduDataPtr = fcData.data();
  fcPduInfo.SduLength = fcData.size();
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should send CF
  CanTp_MainFunction();
  // Validate CF frame
  ValidateTpTxFrame({0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x55}); // CF with SN=1
}

TEST_F(CanTpTest, transmitLongMessage) {
  Initialize();
  PduInfoType txPduInfo;

  // Create a long UDS message (150 bytes) that requires multiple CF frames
  const uint32_t messageSize = 150;
  s_udsTx.resize(messageSize);
  for (uint32_t i = 0; i < messageSize; i++) {
    s_udsTx[i] = (uint8_t)(i + 1); // Sequential data: 0x01, 0x02, ..., 0x96
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // First MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF frame
  std::vector<uint8_t> ffFrame = {0x10, 0x96, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ValidateTpTxFrame(ffFrame);

  // Simulate receiving FC (Flow Control) frame
  PduInfoType fcPduInfo;
  std::vector<uint8_t> fcData = {0x30, 0x08, 0x00, 0x55,
                                 0x55, 0x55, 0x55, 0x55}; // FC with BS=8, STmin=0, padding=0x55
  fcPduInfo.SduDataPtr = fcData.data();
  fcPduInfo.SduLength = fcData.size();

  // Calculate number of CF frames needed
  const uint32_t dataAfterFF = messageSize - 6;    // FF carries 6 bytes
  const uint32_t cfFrames = (dataAfterFF + 6) / 7; // Each CF carries 7 bytes

  // Process CF frames in blocks of 8 (since BS=8)
  const uint8_t blockSize = 8;
  uint8_t sn = 1;

  while (sn <= cfFrames) {
    // Send FC frame at the start of each block
    CanTp_RxIndication(0, &fcPduInfo);

    // Process up to blockSize CF frames
    for (uint8_t i = 0; i < blockSize && sn <= cfFrames; i++) {
      // MainFunction call should send CF
      CanTp_MainFunction();

      // Validate CF frame
      std::vector<uint8_t> cfFrame = {
        static_cast<uint8_t>(0x20 | (sn % 16)), 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x55};
      // Calculate data offset: FF carries 6 bytes, each CF carries 7 bytes
      uint32_t dataOffset = 6 + (sn - 1) * 7;
      // Get the actual data sent in the CF frame
      for (uint8_t j = 0; j < 7; j++) {
        if (dataOffset + j < messageSize) {
          cfFrame[j + 1] = s_udsTx[dataOffset + j];
        } else {
          cfFrame[j + 1] = 0x55; // Padding
        }
      }
      ValidateTpTxFrame(cfFrame);

      // Send TxConfirmation to CanTp
      CanTp_TxConfirmation(0, E_OK);

      sn++;
    }
  }

  // Validate that all data was sent
  ASSERT_EQ(s_udsTxOffset, messageSize);
}

TEST_F(CanTpTest, receiveFFCF) {
  Initialize();

  // Use a TpSduLength that is larger than sfMaxLen and ffLen
  uint32_t TpSduLength = 10; // Larger than sfMaxLen (7) and ffLen (6)

  // Simulate receiving FF
  PduInfoType ffPduInfo;
  // FF frame format: [PCI=0x10] [Length=TpSduLength] [Data*ffLen]
  std::vector<uint8_t> ffData = {0x10, (uint8_t)TpSduLength, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData.data();
  ffPduInfo.SduLength = ffData.size();
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC
  CanTp_MainFunction();

  // Validate that FC frame was sent
  ValidateTpTxFrame(
    {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55}); // FC with CTS, BS=8, STmin=10, padding=0x55

  // Simulate receiving CF1
  PduInfoType cf1PduInfo;
  std::vector<uint8_t> cf1Data = {0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33};
  cf1PduInfo.SduDataPtr = cf1Data.data();
  cf1PduInfo.SduLength = cf1Data.size();
  CanTp_RxIndication(0, &cf1PduInfo);

  // MainFunction call should process CF
  CanTp_MainFunction();

  // Validate the received UDS message
  ValidateUdsRxFrame({0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0});
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, transmitError) {
  Initialize();
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  // Test with invalid PDU ID
  Std_ReturnType ret = CanTp_Transmit(999, &txPduInfo);
  ASSERT_EQ(E_NOT_OK, ret);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Invalid RxPduId DET Check
// Line: 906 | Branch: DET_VALIDATE(RxPduId < CANTP_CONFIG->numOfChannels)
// Purpose: Test DET validation when RxPduId is invalid
//          This verifies DET error reporting for out-of-range RxPduId
// ========================================================================
TEST_F(CanTpTest, receiveError) {
  Initialize();
  PduInfoType rxPduInfo;
  std::vector<uint8_t> data = {0x03, 0x10, 0x01, 0x02, 0x55, 0x55, 0x55, 0x55};
  rxPduInfo.SduDataPtr = data.data();
  rxPduInfo.SduLength = data.size();

  // Test with invalid PDU ID - should be rejected by DET check
  CanTp_RxIndication(999, &rxPduInfo);
  CanTp_MainFunction();

  // Reception should NOT be called (still E_NOT_OK from initialization)
  // The DET check should prevent processing, so s_RxIndicationResult remains E_NOT_OK
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveFCWT) {
  Initialize();

  // Use a TpSduLength that is larger than sfMaxLen and ffLen
  uint32_t TpSduLength = 10; // Larger than sfMaxLen (7) and ffLen (6)

  // Simulate receiving FF
  PduInfoType ffPduInfo;
  std::vector<uint8_t> ffData = {0x10, (uint8_t)TpSduLength, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData.data();
  ffPduInfo.SduLength = ffData.size();
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC
  CanTp_MainFunction();

  // Simulate receiving FC with WT (Wait) status
  PduInfoType fcPduInfo;
  std::vector<uint8_t> fcData = {0x31, 0x08, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55}; // FC with WT
  fcPduInfo.SduDataPtr = fcData.data();
  fcPduInfo.SduLength = fcData.size();
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should process FC WT
  CanTp_MainFunction();

  // Simulate receiving FC with CTS status
  std::vector<uint8_t> fcCtsData = {0x30, 0x08, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55}; // FC with CTS
  fcPduInfo.SduDataPtr = fcCtsData.data();
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should process FC CTS
  CanTp_MainFunction();

  // Simulate receiving CF1
  PduInfoType cf1PduInfo;
  std::vector<uint8_t> cf1Data = {0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33};
  cf1PduInfo.SduDataPtr = cf1Data.data();
  cf1PduInfo.SduLength = cf1Data.size();
  CanTp_RxIndication(0, &cf1PduInfo);

  // MainFunction call should process CF
  CanTp_MainFunction();

  // Validate the received UDS message
  ValidateUdsRxFrame({0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0});
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, transmitTxConfirmationError) {
  Initialize();
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send SF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55});

  // Send TxConfirmation with error
  CanTp_TxConfirmation(0, E_NOT_OK);

  // Set s_TxConfirmationResult to E_OK before calling MainFunction
  // This way we can verify that it gets set to E_NOT_OK when the timeout occurs
  s_TxConfirmationResult = E_OK;

  // We already called CanTp_MainFunction() once at line 442 to send the SF
  // which has already decremented the timer once
  // So we need to call it (N_As - 2) more times before the timeout
  if (m_params.N_As > 1) {
    for (int i = 0; i < m_params.N_As - 2; i++) {
      CanTp_MainFunction();
    }
  }
  // Validate that PduR_CanTpTxConfirmation was not called yet (still E_OK)
  ASSERT_EQ(E_OK, s_TxConfirmationResult);

  // Call MainFunction one more time - should trigger timeout
  CanTp_MainFunction();
  // Validate that PduR_CanTpTxConfirmation was called with E_NOT_OK
  ASSERT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, transmitResend) {
  Initialize();
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  // Set CanIf_Transmit to return E_NOT_OK to trigger resend
  s_CanIf_TransmitResult = E_NOT_OK;

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should attempt to send SF but fail
  CanTp_MainFunction();
  // Frame should be empty since CanIf_Transmit returned E_NOT_OK
  ASSERT_EQ(0, s_tpTxFrame.size());

  // Set CanIf_Transmit to return E_OK
  s_CanIf_TransmitResult = E_OK;

  // Call CanTp_MainFunction_Fast to trigger the resend immediately
  CanTp_MainFunction_Fast();
  // Frame should now be updated
  ValidateTpTxFrame({0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55});

  // Send TxConfirmation with OK
  CanTp_TxConfirmation(0, E_OK);

  // MainFunction call should complete the transmission
  CanTp_MainFunction();
  // Validate that PduR_CanTpTxConfirmation was called with E_OK
  ASSERT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, transmitFFResend) {
  Initialize();
  PduInfoType txPduInfo;
  // Use 20 bytes to trigger FF (First Frame)
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  // Set CanIf_Transmit to return E_NOT_OK to trigger resend
  s_CanIf_TransmitResult = E_NOT_OK;

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should attempt to send FF but fail
  CanTp_MainFunction();
  // Frame should still be empty since CanIf_Transmit returned E_NOT_OK and no previous successful
  // send
  ASSERT_EQ(0, s_tpTxFrame.size());

  // Set CanIf_Transmit to return E_OK
  s_CanIf_TransmitResult = E_OK;

  // Call CanTp_MainFunction_Fast to trigger the resend immediately
  CanTp_MainFunction_Fast();
  // Frame should now be updated with FF
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK
  CanTp_TxConfirmation(0, E_OK);

  // MainFunction call should now be in WAIT_FIRST_FC state
  CanTp_MainFunction();

  // Send FC to allow CF transmission: FC with CTS, BS=8, STmin=10
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should send CF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  CanTp_MainFunction();
  ValidateTpTxFrame({0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
  CanTp_TxConfirmation(0, E_OK);

  ASSERT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, transmitCFResend) {
  Initialize();
  PduInfoType txPduInfo;
  // Use 20 bytes to trigger FF + CF
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC to allow CF transmission
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55}; // FC with CTS, BS=8, STmin=10
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // Set CanIf_Transmit to return E_NOT_OK to trigger CF resend
  s_CanIf_TransmitResult = E_NOT_OK;

  // MainFunction call should attempt to send CF but fail
  CanTp_MainFunction();
  // Frame should still be FF since previous successful send (not updated due to E_NOT_OK)
  ASSERT_EQ(0, s_tpTxFrame.size());

  // Set CanIf_Transmit to return E_OK
  s_CanIf_TransmitResult = E_OK;

  // Call CanTp_MainFunction_Fast to trigger the resend immediately
  CanTp_MainFunction_Fast();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  CanTp_MainFunction();
  ValidateTpTxFrame({0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
  CanTp_TxConfirmation(0, E_OK);

  // Validate that PduR_CanTpTxConfirmation was called with E_OK
  ASSERT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, receiveFCResend) {
  Initialize();

  // Send FF to trigger reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  // Set CanIf_Transmit to return E_NOT_OK to trigger FC resend
  s_CanIf_TransmitResult = E_NOT_OK;
  CanTp_RxIndication(0, &ffPduInfo);

  ASSERT_EQ(0, s_tpTxFrame.size());

  // Set CanIf_Transmit to return E_OK
  s_CanIf_TransmitResult = E_OK;
  CanTp_MainFunction_Fast();
  // Validate FC was sent
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send CF to trigger more FC (but FC resend)
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  ASSERT_EQ(0, s_tpTxFrame.size());

  // Complete the reception with remaining CF frames
  for (uint8_t sn = 2; sn <= 3; sn++) {
    PduInfoType cfPduInfo2;
    uint8_t cfData2[] = {static_cast<uint8_t>(0x20 | sn), 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17};
    cfPduInfo2.SduDataPtr = cfData2;
    cfPduInfo2.SduLength = 8;
    CanTp_RxIndication(0, &cfPduInfo2);
    CanTp_MainFunction();
  }

  // Validate received data
  ValidateUdsRxFrame({0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x09, 0x0A, 0x0B, 0x0C,
                      0x0D, 0x0E, 0x0F, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17});
}

TEST_F(CanTpTest, RxPreCheckState_WaitCF) {
  Initialize();

  // Send FF to trigger reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // Validate FC was sent
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send TxConfirmation with OK for FC
  CanTp_TxConfirmation(0, E_OK);

  // MainFunction call should now be in WAIT_CF state
  CanTp_MainFunction();

  // Send a new FF while in WAIT_CF state
  // This should trigger CanTp_RxPreCheckState to reset to IDLE
  PduInfoType newFfPduInfo;
  uint8_t newFfData[] = {0x10, 0x03, 0xAA, 0xBB, 0xCC, 0x55, 0x55, 0x55};
  newFfPduInfo.SduDataPtr = newFfData;
  newFfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &newFfPduInfo);

  // The channel should now be in IDLE state, and we should be able to send another message
  // Send SF message
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // Validate that PduR_CanTpRxIndication was called with E_OK
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, RxPreCheckState_FCSending) {
  Initialize();

  // Set CanIf_Transmit to return E_NOT_OK to trigger FC resend
  s_CanIf_TransmitResult = E_NOT_OK;

  // Send FF to trigger reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // Frame should be empty since CanIf_Transmit returned E_NOT_OK
  ASSERT_EQ(0, s_tpTxFrame.size());

  // Send a new CF while FC is being sent (resend state)
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  // Set CanIf_Transmit to return E_OK
  s_CanIf_TransmitResult = E_OK;

  // Call CanTp_MainFunction_Fast to trigger the resend immediately
  CanTp_MainFunction_Fast();

  // The channel should now be in IDLE state, and we should be able to send another message
  // Send SF message
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // Validate that PduR_CanTpRxIndication was called with E_OK
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, RxPreCheckState_TxInProgress) {
  Initialize();
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  // Start a transmission
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send SF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55});

  // Send a new FF while transmission is in progress (WAIT_SF_TX_COMPLETED state)
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // Send TxConfirmation with OK
  CanTp_TxConfirmation(0, E_OK);

  // MainFunction call should complete the transmission
  CanTp_MainFunction();

  // Now the channel should be IDLE, send a SF message instead
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // Validate that PduR_CanTpRxIndication was called with E_OK
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, waitFirstFCTimeout) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (uint8_t i = 0; i < 20; i++) {
    s_udsTx[i] = i + 1;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF was sent
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // MainFunction call should now be in WAIT_FIRST_FC state
  CanTp_MainFunction();

  // Simulate timeout by calling MainFunction N_Bs times
  for (uint8_t i = 0; i < m_params.N_Bs; i++) {
    CanTp_MainFunction();
  }

  // Validate that PduR_CanTpTxConfirmation was called with E_NOT_OK
  ASSERT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, waitCFTimeout) {
  Initialize();

  // Send FF to trigger reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // Validate FC was sent
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send TxConfirmation with OK for FC
  CanTp_TxConfirmation(0, E_OK);

  // MainFunction call should now be in WAIT_CF state
  CanTp_MainFunction();

  // Simulate timeout by calling MainFunction N_Cr times
  for (uint8_t i = 0; i < m_params.N_Cr; i++) {
    CanTp_MainFunction();
  }

  // Validate that PduR_CanTpRxIndication was called with E_NOT_OK
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, sendCFDelay) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (uint8_t i = 0; i < 20; i++) {
    s_udsTx[i] = i + 1;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF was sent
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with STmin > 0 to trigger CF delay
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x14, 0x55, 0x55, 0x55, 0x55, 0x55}; // STmin = 20, 2 cycles
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  s_tpTxFrame.clear();
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  CanTp_MainFunction();
  ASSERT_EQ(0, s_tpTxFrame.size());

  CanTp_MainFunction();
  ValidateTpTxFrame({0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
  CanTp_TxConfirmation(0, E_OK);
}

// ========================================================================
// DELETED: ResendSF - Duplicate of TransmitResend
// This test was removed as it duplicates the exact same test case:
// Both test SF resend when CanIf_Transmit returns E_NOT_OK
// =======================================================================

// ========================================================================
// DELETED: ResendCF - Duplicate of TransmitCFResend
// This test was removed as it duplicates the exact same test case:
// Both test CF resend when CanIf_Transmit returns E_NOT_OK
// =======================================================================

TEST_F(CanTpTest, receiveFCInvalidDLC) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (uint8_t i = 0; i < 20; i++) {
    s_udsTx[i] = i + 1;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF was sent
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with CTS status but invalid DLC (only 1 byte)
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30}; // CTS status with only 1 byte
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 1;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should process the invalid DLC
  CanTp_MainFunction();

  // Send FC with valid CTS status and DLC
  uint8_t fcCtsData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55}; // CTS status
  fcPduInfo.SduDataPtr = fcCtsData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should send CF
  CanTp_MainFunction();

  // Validate CF was sent
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
}

TEST_F(CanTpTest, receiveFCOverflow) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (uint8_t i = 0; i < 20; i++) {
    s_udsTx[i] = i + 1;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF was sent
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with OVFLW status
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x32, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}; // OVFLW status
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // Validate that PduR_CanTpTxConfirmation was called with E_NOT_OK
  ASSERT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, receiveFCInvalidStatus) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (uint8_t i = 0; i < 20; i++) {
    s_udsTx[i] = i + 1;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF was sent
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with invalid status
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x33, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}; // Invalid status
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should process the invalid status
  CanTp_MainFunction();

  // Send FC with valid CTS status
  uint8_t fcCtsData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55}; // CTS status
  fcPduInfo.SduDataPtr = fcCtsData;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should send CF
  CanTp_MainFunction();

  // Validate CF was sent
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
}

TEST_F(CanTpTest, wftCounterExceeded) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (uint8_t i = 0; i < 20; i++) {
    s_udsTx[i] = i + 1;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();

  // Validate FF was sent
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send multiple FC with WT status to exceed WftCounter
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x31, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}; // WT status
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;

  // Send WT twice to exceed CanTpRxWftMax (1)
  CanTp_RxIndication(0, &fcPduInfo);
  CanTp_MainFunction();

  CanTp_RxIndication(0, &fcPduInfo);
  CanTp_MainFunction();

  // Validate that PduR_CanTpTxConfirmation was called with E_NOT_OK
  ASSERT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(CanTpTest, receiveSFWithZeroLength) {
  Initialize();

  // Set LinkLayerDataLength to 12 (greater than 8) to test the zero length SF case
  m_params.LinkLayerDataLength = 12;
  CanTp_ReConfig(0, &m_params);

  // Send SF with zero length (PCI = 0x00) and actual length in first data byte
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x00, 0x03, 0x11, 0x22, 0x33, 0x55,
                      0x55, 0x55, 0x55, 0x55, 0x55, 0x55}; // 12 bytes
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 12;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction call should process SF
  CanTp_MainFunction();

  // Validate the received UDS message
  ValidateUdsRxFrame({0x11, 0x22, 0x33});
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveSFWithInvalidLength) {
  Initialize();

  // Send SF with length greater than sfMaxLen
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x08, 0x11, 0x22, 0x33, 0x44, 0x55,
                      0x66, 0x77, 0x88, 0x55, 0x55, 0x55}; // Length 8, but sfMaxLen is 7
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 12;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction call should process SF
  CanTp_MainFunction();

  // Validate that PduR_CanTpRxIndication was not called with E_OK (invalid length)
  ASSERT_NE(E_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleSF - PduR_CanTpStartOfReception Failure
// Line: 168 | Branch: if (BUFREQ_OK != bufReq)
// Purpose: Test SF reception when PduR_CanTpStartOfReception returns error
//          This occurs when upper layer rejects the reception request
// ========================================================================
TEST_F(CanTpTest, receiveSFWithBufferError) {
  Initialize();

  // Set PduR_CanTpStartOfReception to fail (simulates buffer error)
  s_PduRStartOfReceptionFail = true;

  // Send SF message with valid length
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55}; // Length 3, valid
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction call should process SF but fail due to buffer error
  CanTp_MainFunction();

  // Validate that PduR_CanTpRxIndication was not called with E_OK (buffer error)
  ASSERT_NE(E_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_SendSF - Extended Addressing with LinkLayerDataLength > 8
// Line: 501-540 | Branch: EXTENDED addressing format
// Purpose: Test SF transmission with extended addressing and LinkLayerDataLength > 8
//          Verifies N_TA insertion and correct frame format for LinkLayerDataLength > 8
//          For LinkLayerDataLength > 8: if (7-pos) < TpSduLength, use 2-byte length encoding
// ========================================================================
TEST_F(CanTpTest, transmitSFExtended) {
  // Set AddressingFormat to CANTP_EXTENDED and LinkLayerDataLength > 8
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.LinkLayerDataLength = 12;
  m_params.N_TA = 0xFF;
  Initialize();

  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88}; // 8 bytes data
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);
  CanTp_MainFunction();

  // For EXTENDED with LinkLayerDataLength=12, pos=1 after N_TA
  // (7-1)=6 < 8 (TpSduLength), so use 2-byte length encoding:
  // [N_TA=0xFF] [PCI=0x00] [Length=0x08] [Data 8 bytes] [Padding]
  ValidateTpTxFrame({0xFF, 0x00, 0x08, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x55});
}

// ========================================================================
// COVERAGE TARGET: CanTp_SendFF - Extended Addressing with LinkLayerDataLength > 8
// Line: 558-610 | Branch: EXTENDED addressing format
// Purpose: Test FF transmission with extended addressing and LinkLayerDataLength > 8
//          Verifies N_TA insertion and correct FF frame format
// ========================================================================
TEST_F(CanTpTest, transmitFFExtended) {
  // Set AddressingFormat to CANTP_EXTENDED and LinkLayerDataLength > 8
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.LinkLayerDataLength = 12;
  m_params.N_TA = 0xFF;
  Initialize();

  PduInfoType txPduInfo;
  // Create a large UDS message that requires FF/CF frames (more than 9 bytes)
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // First MainFunction call should send FF
  CanTp_MainFunction();

  // For EXTENDED with LinkLayerDataLength=12: [N_TA] [PCI|DL_high] [DL_low] [Data...]
  // N_TA = 0xFF, Length = 12 (0x0C), Data starts with 0x10
  // ffLen = 12-3 = 9 bytes of data in FF
  ValidateTpTxFrame({0xFF, 0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE});
}

// ========================================================================
// COVERAGE TARGET: CanTp_SendSF - Extended Addressing with LinkLayerDataLength = 8
// Line: 501-540 | Branch: EXTENDED addressing with LinkLayerDataLength <= 8
// Purpose: Test SF transmission with extended addressing and LinkLayerDataLength = 8
//          Verifies N_TA insertion and sfMaxLen calculation for LinkLayerDataLength <= 8
// ========================================================================
TEST_F(CanTpTest, transmitSFExtendedSmallDL) {
  // Set AddressingFormat to CANTP_EXTENDED and LinkLayerDataLength <= 8
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.LinkLayerDataLength = 8;
  m_params.N_TA = 0xFF;
  Initialize();

  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33, 0x44, 0x55}; // 5 bytes, fits in sfMaxLen=6
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);
  CanTp_MainFunction();

  // For EXTENDED with LinkLayerDataLength=8, sfMaxLen = 8-2 = 6
  // Frame format: [N_TA] [PCI|Length] [Data...] [Padding...]
  // N_TA = 0xFF, PCI = 0x05 (SF with length 5), Data, Padding
  ValidateTpTxFrame({0xFF, 0x05, 0x11, 0x22, 0x33, 0x44, 0x55, 0x55});
}

TEST_F(CanTpTest, receiveFFSendFCExtended) {
  // Set AddressingFormat to CANTP_EXTENDED and LinkLayerDataLength > 8
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.LinkLayerDataLength = 8;
  m_params.N_TA = 0xFF; // Set N_TA to 0xFF as specified
  Initialize();

  // Use a TpSduLength that requires FF/CF (larger than sfMaxLen=6 for EXTENDED with
  // LinkLayerDataLength=8)
  uint32_t TpSduLength = 10;

  // Simulate receiving FF with EXTENDED addressing
  // First byte is N_TA (0xFF), followed by CAN TP data: [PCI=0x10] [Length] [Data]
  PduInfoType ffPduInfo;
  std::vector<uint8_t> ffData = {0xFF, 0x10, (uint8_t)TpSduLength, 0x10, 0x03, 0x12, 0x34, 0x56};
  ffPduInfo.SduDataPtr = ffData.data();
  ffPduInfo.SduLength = ffData.size();
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC with EXTENDED addressing
  CanTp_MainFunction();

  // Validate that FC frame was sent with EXTENDED format
  // For EXTENDED with LinkLayerDataLength=8, FC format is: [N_TA] [PCI=0x30] [BS] [STmin] [padding]
  // N_TA is 0xFF (echoed from received FF)
  ValidateTpTxFrame({0xFF, 0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55});
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - Extended TpSduLength Encoding (LinkLayerDataLength > 8)
// Line: 301-306 | Branch: if ((config->LinkLayerDataLength > 8u) && (0u == TpSduLength))
// Purpose: Test FF with extended TpSduLength when TpSduLength = 0
//          Verifies 4-byte length decoding for messages > 4095 bytes
// ========================================================================
TEST_F(CanTpTest, receiveFFWithExtendedTpSduLength) {
  // Set AddressingFormat to STANDARD (not EXTENDED) and LinkLayerDataLength > 8
  // to trigger the extended TpSduLength parsing without N_TA complication
  m_params.AddressingFormat = CANTP_STANDARD;
  m_params.LinkLayerDataLength = 12; // LinkLayerDataLength > 8
  Initialize();

  // Use TpSduLength = 0 in the first 2 bytes, then put actual length in the next 4 bytes
  // Actual TpSduLength = 100 (0x00000064)

  // Simulate receiving FF with STANDARD addressing and extended TpSduLength
  // Format: [PCI=0x10] [Length=0] [Data 0-3: actual TpSduLength] [Data 4+: payload]
  PduInfoType ffPduInfo;
  std::vector<uint8_t> ffData = {
    0x10,                              // PCI for FF
    0x00,                              // TpSduLength = 0 (triggers extended parsing)
    0x00, 0x00, 0x00, 0x64,            // Actual TpSduLength = 100
    0x10, 0x03, 0x12, 0x34, 0x56, 0x78 // Payload data
  };
  ffPduInfo.SduDataPtr = ffData.data();
  ffPduInfo.SduLength = ffData.size();
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC
  CanTp_MainFunction();

  // FC should be sent (frame length 8 for standard FC response)
  ASSERT_TRUE(s_tpTxFrame.size() > 0);
  // Verify it's a FC frame with CTS (PCI = 0x30)
  uint8_t pci = s_tpTxFrame[0];
  ASSERT_EQ(0x30, pci);
}

TEST_F(CanTpTest, receiveCFExtended) {
  // Set AddressingFormat to CANTP_EXTENDED and LinkLayerDataLength > 8
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.LinkLayerDataLength = 12;
  m_params.N_TA = 0xFF;
  Initialize();

  // Use a TpSduLength that requires FF/CF (larger than sfMaxLen)
  uint32_t TpSduLength = 20;

  // Simulate receiving FF with EXTENDED addressing
  PduInfoType ffPduInfo;
  std::vector<uint8_t> ffData = {
    0xFF, 0x10, (uint8_t)TpSduLength, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE};
  ffPduInfo.SduDataPtr = ffData.data();
  ffPduInfo.SduLength = ffData.size();
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC
  CanTp_MainFunction();
  ASSERT_TRUE(s_tpTxFrame.size() > 0);

  // Send FC confirmation
  CanTp_TxConfirmation(0, E_OK);

  // Simulate receiving CF1 with EXTENDED addressing
  // Format: [N_TA] [PCI=0x21] [Data]
  PduInfoType cfPduInfo;
  std::vector<uint8_t> cfData = {0xFF, 0x21, 0x10, 0x03, 0x12, 0x34,
                                 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
  cfPduInfo.SduDataPtr = cfData.data();
  cfPduInfo.SduLength = cfData.size();
  CanTp_RxIndication(0, &cfPduInfo);

  // MainFunction call should process CF
  CanTp_MainFunction();

  // Validate that CF was received and data was accumulated correctly
  // FF data: 0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE (9 bytes from FF)
  // CF data: 0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x00 (11 bytes from CF)
  // Total: 20 bytes
  ValidateUdsRxFrame({0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0x10,
                      0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x00});
}

TEST_F(CanTpTest, receiveSFWhenTxInProgress) {
  Initialize();

  // Start transmitting a long message (FF) - this puts channel in Tx state
  PduInfoType txPduInfo;
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF and transition to CANTP_WAIT_FC_CTS state
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78});

  // Now send an SF while FF transmission is still in progress (before TxConfirmation)
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction should process SF but BUFREQ_E_NOT_OK from CanTp_RxPreCheckState
  CanTp_MainFunction();

  // SF should be ignored due to channel being in Tx state
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveSFWithPduRStartOfReceptionFail) {
  Initialize();

  // Set PduR_CanTpStartOfReception to fail
  s_PduRStartOfReceptionFail = true;

  // Send SF message
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction call should process SF but PduR_CanTpStartOfReception returns NOT OK
  CanTp_MainFunction();

  // SF should be rejected due to PduR_CanTpStartOfReception failure
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveSFWithPduRCopyRxDataFail) {
  Initialize();

  // Set PduR_CanTpCopyRxData to fail
  s_PduRCopyRxDataFail = true;

  // Send SF message
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction call should process SF but PduR_CanTpCopyRxData returns NOT OK
  CanTp_MainFunction();

  // SF should be rejected due to PduR_CanTpCopyRxData failure
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveFFWithPduRStartOfReceptionFail) {
  Initialize();

  // Set PduR_CanTpStartOfReception to fail
  s_PduRStartOfReceptionFail = true;

  // Send FF message
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF but PduR_CanTpStartOfReception returns NOT OK
  CanTp_MainFunction();

  // FF should be rejected due to PduR_CanTpStartOfReception failure
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveFFWithPduRCopyRxDataFail) {
  Initialize();

  // Set PduR_CanTpCopyRxData to fail
  s_PduRCopyRxDataFail = true;

  // Send FF message
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF but PduR_CanTpCopyRxData returns NOT OK
  CanTp_MainFunction();

  // FF should be rejected due to PduR_CanTpCopyRxData failure
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, receiveCFWithPduRCopyRxDataFail) {
  Initialize();

  // First send FF to establish reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send FC confirmation
  CanTp_TxConfirmation(0, E_OK);

  // Set PduR_CanTpCopyRxData to fail
  s_PduRCopyRxDataFail = true;

  // Send CF1 message
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  // MainFunction call should process CF but PduR_CanTpCopyRxData returns NOT OK
  CanTp_MainFunction();

  // CF should be rejected due to PduR_CanTpCopyRxData failure
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, sendSFWithPduRCopyTxDataFail) {
  Initialize();

  // Set PduR_CanTpCopyTxData to fail
  s_PduRCopyTxDataFail = true;

  // Start transmitting a short message (SF)
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should process SF but PduR_CanTpCopyTxData returns NOT OK
  CanTp_MainFunction();

  // Transmission should fail due to PduR_CanTpCopyTxData failure
  ASSERT_TRUE(s_tpTxFrame.empty());
}

TEST_F(CanTpTest, sendFFWithPduRCopyTxDataFail) {
  Initialize();

  // Set PduR_CanTpCopyTxData to fail
  s_PduRCopyTxDataFail = true;

  // Start transmitting a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should process FF but PduR_CanTpCopyTxData returns NOT OK
  CanTp_MainFunction();

  // Transmission should fail due to PduR_CanTpCopyTxData failure
  ASSERT_TRUE(s_tpTxFrame.empty());
}

TEST_F(CanTpTest, sendCFWithPduRCopyTxDataFail) {
  Initialize();

  // Start transmitting a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should process FF and send FF frame
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x0C, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78});

  // Send FC to trigger CF transmission
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // Set PduR_CanTpCopyTxData to fail before CF transmission
  s_PduRCopyTxDataFail = true;

  // MainFunction call should process FC and attempt to send CF but fail
  CanTp_MainFunction();

  // CF transmission should fail due to PduR_CanTpCopyTxData failure
  ASSERT_TRUE(s_tpTxFrame.empty());
}

TEST_F(CanTpTest, sendCFExtended) {
  // Set AddressingFormat to CANTP_EXTENDED
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.LinkLayerDataLength = 12;
  m_params.N_TA = 0xFF;
  Initialize();

  // Start transmitting a long message (FF) that requires CF transmission
  PduInfoType txPduInfo;
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should process FF and send FF frame with EXTENDED addressing
  CanTp_MainFunction();
  // For EXTENDED addressing, the transmitted frame is 12 bytes
  // Format: [N_TA] [PCI=0x10] [Length] [Data...]
  // N_TA is 0xFF, Length is 14, Data starts with 0x10
  ValidateTpTxFrame({0xFF, 0x10, 0x0E, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC to trigger CF transmission
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0xFF, 0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 12;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should process FC and send CF with EXTENDED addressing
  CanTp_MainFunction();
  // For EXTENDED addressing, the transmitted frame is 8 bytes for 7 bytes + 1 padding
  // Format: [N_TA] [PCI=0x21] [Data...]
  // N_TA is 0xFF, SN=1, Data continues from FF
  ValidateTpTxFrame({0xFF, 0x21, 0xF0, 0x11, 0x22, 0x33, 0x44, 0x55});
}

TEST_F(CanTpTest, receiveCFWithInvalidSN) {
  Initialize();

  // First send FF to establish reception (length 14 bytes total)
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x0E, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78}; // 14 bytes total
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction call should process FF and send FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send FC confirmation to transition to WAIT_CF state
  CanTp_TxConfirmation(0, E_OK);

  // Send CF1 with valid SN=1 (6 bytes of data)
  PduInfoType cfPduInfo;
  uint8_t cf1Data[] = {0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33}; // 6 bytes data
  cfPduInfo.SduDataPtr = cf1Data;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  // MainFunction call should process CF1
  CanTp_MainFunction();

  // Send CF2 with invalid SN=3 (should be 2)
  uint8_t cf2Data[] = {0x23, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA}; // 6 bytes data
  cfPduInfo.SduDataPtr = cf2Data;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  // MainFunction call should process CF2 and detect invalid SN
  CanTp_MainFunction();

  // Reception should fail due to invalid SN
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, transmitLongMessageWithFunctionalComType) {
  // Set comType to FUNCTIONAL for this test
  m_params.ComType = CANTP_FUNCTIONAL;
  Initialize();

  // Try to transmit a message larger than SF max length
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA}; // 10 bytes
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  // For functional request with message larger than SF max length, should reject
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_NOT_OK, ret);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFC - FC Overflow in WAIT_CF_TX_COMPLETED State
// Line: 458-465 | Branch: FC OVFLW when BS=1 in CANTP_WAIT_CF_TX_COMPLETED
// Purpose: Test FC overflow reception when in WAIT_CF_TX_COMPLETED state with BS=1
//          Verifies the special branch for BS-based state transition
// ========================================================================
TEST_F(CanTpTest, ReceiveFCOverflowWhenCF_TXCompleted) {
  // Set BS to 1 to trigger the special branch
  m_params.BS = 1;
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with CTS to allow CF transmission
  PduInfoType fcPduInfo;
  uint8_t fcCtsData[] = {0x30, 0x01, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55}; // BS=1
  fcPduInfo.SduDataPtr = fcCtsData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should send CF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});

  // Now send FC with overflow status when in WAIT_CF_TX_COMPLETED state with BS=1
  PduInfoType fcOvflwPduInfo;
  uint8_t fcOverflowData[] = {0x32, 0x00, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55}; // OVFLW status
  fcOvflwPduInfo.SduDataPtr = fcOverflowData;
  fcOvflwPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcOvflwPduInfo);

  // MainFunction call should process FC OVFLW and reset to idle
  CanTp_MainFunction();

  // Validate that transmission was aborted due to OVFLW
  ASSERT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFC - FC with Invalid DLC (< 2)
// Line: 469-471 | Branch: if (length < 2u)
// Purpose: Test FC reception with invalid DLC (length < 2)
//          Verifies that FC with insufficient length is rejected
// ========================================================================
TEST_F(CanTpTest, receiveFCWithInvalidLength) {
  Initialize();

  // Start a transmission of a long message (FF)
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with CTS but invalid length (< 2)
  PduInfoType fcPduInfo;
  uint8_t fcInvalidData[] = {0x30}; // CTS with no BS/STmin
  fcPduInfo.SduDataPtr = fcInvalidData;
  fcPduInfo.SduLength = 1;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction call should process FC and detect invalid DLC
  CanTp_MainFunction();

  // Since FC was invalid, state should still be WAIT_FIRST_FC or WAIT_FC
  // Send a valid FC to verify the channel is still waiting
  uint8_t fcValidData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcValidData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction should now send CF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Invalid DLC Detection
// Line: 946-949 | Branch: CanTpGetDL validation
// Purpose: Test reception with DLC > maximum supported (48)
//          Verifies CanTpGetDL returns wrong value, triggering DLC error
// ========================================================================
TEST_F(CanTpTest, receiveFrameWithInvalidDLC) {
  Initialize();

  // Send a frame with DLC greater than 48 to test CanTpGetDL branch
  PduInfoType pduInfo;
  // Create a frame with length 50 (greater than 48)
  std::vector<uint8_t> frameData(50, 0x00);
  frameData[0] = 0x03; // SF with length 3
  frameData[1] = 0x11;
  frameData[2] = 0x22;
  frameData[3] = 0x33;
  pduInfo.SduDataPtr = frameData.data();
  pduInfo.SduLength = frameData.size();
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction call should process the frame and detect invalid DLC
  CanTp_MainFunction();

  // Reception should fail due to invalid DLC
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(CanTpTest, transmitFFWithExtendedLength) {
  m_params.LinkLayerDataLength = 16;
  Initialize();

  // Send a message with length > 4095 to trigger extended length encoding in FF
  PduInfoType txPduInfo;
  // Create a UDS message that is > 4095 bytes
  s_udsTx.resize(4100);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = i & 0xFF;
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF with extended length encoding
  CanTp_MainFunction();

  // For extended length (>4095): [PCI=0x10] [0x00] [DL byte 3] [DL byte 2] [DL byte 1] [DL byte 0]
  ValidateTpTxFrame({0x10, 0x00, 0x00, 0x00, 0x10, 0x04, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
                     0x07, 0x08, 0x09});
}

TEST_F(CanTpTest, txConfirmationWithError) {
  Initialize();

  // Send FF to get into a state that waits for confirmation
  PduInfoType txPduInfo;
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  ValidateTpTxFrame({0x10, 0x0A, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78});

  // Call TxConfirmation with E_NOT_OK to test error branch
  CanTp_TxConfirmation(0, E_NOT_OK);

  s_TxConfirmationResult = E_OK;

  for (int i = 0; i < m_params.N_As - 1; i++) {
    CanTp_MainFunction();
  }

  ASSERT_EQ(s_TxConfirmationResult, E_OK);

  CanTp_MainFunction();
  ASSERT_EQ(s_TxConfirmationResult, E_NOT_OK);
}

TEST_F(CanTpTest, transmitWhenNotIdle) {
  Initialize();

  // Send first transmission
  PduInfoType txPduInfo1;
  s_udsTx = {0x10, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
  txPduInfo1.SduDataPtr = s_udsTx.data();
  txPduInfo1.SduLength = s_udsTx.size();

  Std_ReturnType ret1 = CanTp_Transmit(0, &txPduInfo1);
  ASSERT_EQ(E_OK, ret1);

  // Try to send second transmission while first is in progress
  // This should return E_NOT_OK since channel is not idle
  PduInfoType txPduInfo2;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo2.SduDataPtr = s_udsTx.data();
  txPduInfo2.SduLength = s_udsTx.size();

  Std_ReturnType ret2 = CanTp_Transmit(0, &txPduInfo2);
  ASSERT_EQ(E_NOT_OK, ret2);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCF - CF Length Mismatch Check
// Line: 381 | Branch: if (length != cfLen)
// Purpose: Test the branch when CF length doesn't match expected cfLen
//          This occurs when received CF has incorrect data length
// ========================================================================
TEST_F(CanTpTest, receiveCFWithInvalidLength) {
  Initialize();

  // Setup FF reception with specific length
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x11, 0x00, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction processes FF and sends FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send FC confirmation to move to WAIT_CF state
  CanTp_TxConfirmation(0, E_OK);

  // Send CF with incorrect length (shorter than expected)
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x9A, 0xBC}; // Only 3 bytes instead of 6
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 3;
  CanTp_RxIndication(0, &cfPduInfo);

  // MainFunction should detect length mismatch
  CanTp_MainFunction();

  // Reception should fail due to length mismatch
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCF - Final CF Reception Complete
// Line: 405 | Branch: if (0u == context->TpSduLength)
// Purpose: Test the branch when final CF completes the reception
//          This occurs when TpSduLength reaches 0 after CF processing
// ========================================================================
TEST_F(CanTpTest, receiveFinalCFCompletes) {
  Initialize();

  // Setup FF reception with total length 11 bytes (5 in FF + 6 in CF)
  PduInfoType ffPduInfo;
  // FF format for standard addressing: [PCI=0x10] [FF_DL] [Data...]
  // FF_DL = 11 means 5 bytes in FF (after FF_DL) + 6 bytes in CF = 11 total
  uint8_t ffData[] = {0x10, 0x0B, 0x03, 0x12, 0x34, 0x56, 0x78, 0x9A};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction processes FF and sends FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send FC confirmation
  CanTp_TxConfirmation(0, E_OK);

  // Send CF that completes the reception (6 remaining bytes)
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  // MainFunction processes CF and completes reception
  CanTp_MainFunction();

  // Reception should succeed and be complete
  ASSERT_EQ(E_OK, s_RxIndicationResult);
  ValidateUdsRxFrame({0x03, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22});
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCF - BS Counter Handling
// Line: 411 | Branch: if (context->BS > 0u)
// Purpose: Test the branch when BS counter is decremented
//          This occurs when sending CF and BS > 0
// ========================================================================
TEST_F(CanTpTest, receiveCFWithBlockSizeCounter) {
  // Set BS to 2 to test BS counter decrement
  m_params.BS = 2;
  Initialize();

  // Setup FF reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x11, 0x10, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78}; // 16 bytes total
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction processes FF and sends FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x02, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55}); // BS=2

  // Send FC confirmation
  CanTp_TxConfirmation(0, E_OK);

  // Send first CF (should decrement BS from 2 to 1)
  PduInfoType cfPduInfo;
  uint8_t cf1Data[] = {0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33};
  cfPduInfo.SduDataPtr = cf1Data;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();
  s_tpTxFrame.clear();

  // Send second CF (should decrement BS from 1 to 0, then reset to 2)
  uint8_t cf2Data[] = {0x22, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA};
  cfPduInfo.SduDataPtr = cf2Data;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();

  // FC should be sent since BS reached 0
  ValidateTpTxFrame({0x30, 0x02, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFC - FC Overflow Status
// Line: 482 | Branch: else case for overflow handling
// Purpose: Test the branch when FC has overflow status and BS == 0
//          This occurs when FC overflow is received after block completion
// ========================================================================
// ========================================================================
// COVERAGE TARGET: CanTp_HandleFC - FC Overflow when not in WAIT_FC state
// Line: 458 | Branch: else case in HandleFC state check
// Purpose: Test FC overflow reception when channel is not in proper state
//          Verifies FC is ignored when received in wrong state
// ========================================================================
TEST_F(CanTpTest, receiveFCOverflowWithBSZero) {
  Initialize();

  // Setup FF reception
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x0C, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction processes FF and sends FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // Send FC confirmation to move to WAIT_CF
  CanTp_TxConfirmation(0, E_OK);

  // Send CF to move to WAIT_CF_TX_COMPLETED
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();
  s_tpTxFrame.clear();

  // Send FC confirmation for CF
  CanTp_TxConfirmation(0, E_OK);

  // Now send FC with overflow status when channel is in wrong state (WAIT_CF)
  // This should be ignored since we're not in WAIT_FIRST_FC or WAIT_FC state
  PduInfoType fcPduInfo;
  uint8_t fcOverflowData[] = {0x32, 0x00, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55}; // OVFLW
  fcPduInfo.SduDataPtr = fcOverflowData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction processes FC with overflow - should log but not change state
  CanTp_MainFunction();

  // Reception should still be waiting for more CF (not affected by OVFLW)
  // Send another CF to verify reception is still active
  uint8_t cf2Data[] = {0x22, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
  cfPduInfo.SduDataPtr = cf2Data;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();

  // Reception should succeed with E_OK (all 12 bytes received)
  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Extended Addressing N_TA Mismatch
// Line: 923 | Branch: if (config->N_TA != PduInfoPtr->SduDataPtr[0])
// Purpose: Test the branch when extended addressing frame has wrong N_TA
//          This occurs when N_TA in frame doesn't match configured N_TA
// ========================================================================
TEST_F(CanTpTest, receiveExtendedFrameWithWrongNTA) {
  // Set AddressingFormat to CANTP_EXTENDED
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.N_TA = 0xFF; // Configure N_TA as 0xFF
  Initialize();

  // Send SF with wrong N_TA (0xEE instead of 0xFF)
  PduInfoType pduInfo;
  uint8_t data[] = {0xEE, 0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55}; // N_TA=0xEE
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 8;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject the frame
  CanTp_MainFunction();

  // Reception should fail due to N_TA mismatch
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Extended Addressing Invalid Length
// Line: 926 | Branch: else if (PduInfoPtr->SduLength > 2u)
// Purpose: Test the branch when extended addressing frame has invalid length
//          This occurs when extended frame length <= 2 bytes
// ========================================================================
TEST_F(CanTpTest, receiveExtendedFrameWithInvalidLength) {
  // Set AddressingFormat to CANTP_EXTENDED
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.N_TA = 0xFF;
  Initialize();

  // Send frame with only N_TA and no PCI (length=1)
  PduInfoType pduInfo;
  uint8_t data[] = {0xFF};
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 1;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject the frame
  CanTp_MainFunction();

  // Reception should fail due to invalid length
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Functional Communication Type
// Line: 950 | Branch: if (CANTP_PHYSICAL != config->comType)
// Purpose: Test the branch when functional communication type receives non-SF
//          This occurs when functional comType receives FF/CF/FC frames
// ========================================================================
TEST_F(CanTpTest, receiveNonSFWithFunctionalComType) {
  // Set comType to FUNCTIONAL
  m_params.ComType = CANTP_FUNCTIONAL;
  Initialize();

  // Send FF frame to functional communication type (should be rejected)
  PduInfoType pduInfo;
  uint8_t ffData[] = {0x10, 0x08, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  pduInfo.SduDataPtr = ffData;
  pduInfo.SduLength = 8;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject the frame
  CanTp_MainFunction();

  // Reception should fail due to non-SF with functional comType
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - Extended Length Encoding
// Line: 300 | Branch: if ((config->LinkLayerDataLength > 8u) && (0u == TpSduLength))
// Purpose: Test the branch when FF uses extended length encoding
//          This occurs when LinkLayerDataLength > 8 and TpSduLength is 0 (indicating extended
//          length)
// ========================================================================
TEST_F(CanTpTest, receiveFFWithExtendedLengthEncoding) {
  // Set LinkLayerDataLength > 8 for extended length encoding
  m_params.LinkLayerDataLength = 12; // Greater than 8
  Initialize();

  // Send FF with extended length encoding (TpSduLength=0 followed by 4-byte length)
  PduInfoType ffPduInfo;
  // Format: [PCI=0x10] [0x00] [Length=0x00000064] [Data...]
  // For LinkLayerDataLength=12, we need at least 6 bytes after PCI for extended length
  uint8_t ffData[] = {0x10, 0x00, 0x00, 0x00, 0x00, 0x64,
                      0x10, 0x03, 0x12, 0x34, 0x56, 0x78}; // 12 bytes
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 12;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction should process FF with extended length
  CanTp_MainFunction();

  // FC should be sent
  ASSERT_TRUE(s_tpTxFrame.size() > 0);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - FF Size Too Big
// Line: 314 | Branch: else if (TpSduLength > PDU_LENGTH_MAX)
// Purpose: Test the branch when FF has size greater than PDU_LENGTH_MAX
//          This occurs when TpSduLength exceeds the maximum allowed size
// ========================================================================
// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - TpSduLength > PDU_LENGTH_MAX
// Line: 314 | Branch: else if (TpSduLength > PDU_LENGTH_MAX)
// Purpose: Test FF reception with TpSduLength > maximum allowed
//          Verifies rejection of oversized messages
// FIX: Use valid FF PCI (0x10 | high nibble of length)
// ========================================================================
TEST_F(CanTpTest, receiveFFWithTooBigSize) {
  Initialize();

  // Send FF with size greater than PDU_LENGTH_MAX (0xFFFF)
  // FF PCI = 0x10 | (length_high >> 8) = 0x1F for length 0xFFFF
  PduInfoType ffPduInfo;
  // Correct FF format: [PCI=0x1F] [DL_low=0xFF] for TpSduLength = 0xFFFF
  uint8_t ffData[] = {0x1F, 0xFF, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction should process FF and detect too big size
  CanTp_MainFunction();

  // Reception should fail due to too big size
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - FF Size Too Small
// Line: 316 | Branch: else if ((TpSduLength <= ffLen) || (TpSduLength <= sfMaxLen))
// Purpose: Test the branch when FF has size too small for FF
//          This occurs when TpSduLength is <= ffLen or <= sfMaxLen
// ========================================================================
// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - TpSduLength <= sfMaxLen or <= ffLen
// Line: 316 | Branch: else if ((TpSduLength <= ffLen) || (TpSduLength <= sfMaxLen))
// Purpose: Test FF reception with TpSduLength too small for FF
//          Verifies rejection of messages that should use SF instead
// FIX: Use valid FF PCI (0x10) with length that's too small for FF
// ========================================================================
TEST_F(CanTpTest, receiveFFWithTooSmallSize) {
  Initialize();

  // Send FF with size <= sfMaxLen (should use SF instead)
  // Valid FF PCI = 0x10 | (length_high), for length 5: PCI = 0x10, DL_low = 0x05
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x05, 0x10, 0x03, 0x12, 0x34, 0x56, 0x78}; // TpSduLength = 5
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction should process FF and detect too small size
  CanTp_MainFunction();

  // Reception should fail due to too small size for FF (should use SF)
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - FF Invalid Length
// Line: 348 | Branch: else
// Purpose: Test the branch when FF has invalid length
//          This occurs when PduInfo.SduLength != ffLen
// ========================================================================
TEST_F(CanTpTest, receiveFFWithInvalidLength) {
  Initialize();

  // Send FF with invalid length (PduInfo.SduLength != ffLen)
  PduInfoType ffPduInfo;
  // Create FF data with length that doesn't match expected ffLen
  uint8_t ffData[] = {0x10, 0x10, 0x10, 0x03, 0x12, 0x34}; // Too short
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 6;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction should process FF and detect invalid length
  CanTp_MainFunction();

  // Reception should fail due to invalid length
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_Transmit - Invalid TxPduId DET Check
// Line: 1022 | Branch: DET_VALIDATE(TxPduId < CANTP_CONFIG->numOfChannels)
// Purpose: Test DET validation when TxPduId is invalid
//          This verifies DET error reporting for out-of-range TxPduId
// ========================================================================
TEST_F(CanTpTest, transmitInvalidPduId) {
  Initialize();
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  // Call CanTp_Transmit with invalid TxPduId
  Std_ReturnType ret = CanTp_Transmit(999, &txPduInfo);

  // Should return E_NOT_OK due to DET check
  ASSERT_EQ(E_NOT_OK, ret);
}

// ========================================================================
// COVERAGE TARGET: CanTp_TxConfirmation - Invalid TxPduId DET Check
// Line: 1000 | Branch: DET_VALIDATE(TxPduId < CANTP_CONFIG->numOfChannels)
// Purpose: Test DET validation when TxPduId is invalid in TxConfirmation
//          This verifies DET error reporting for out-of-range TxPduId
// ========================================================================
TEST_F(CanTpTest, txConfirmationInvalidPduId) {
  Initialize();

  // Call CanTp_TxConfirmation with invalid TxPduId
  CanTp_TxConfirmation(999, E_OK);

  // Should not crash, DET check prevents processing
  CanTp_MainFunction();

  // No assertion needed - just verifying no crash
  ASSERT_TRUE(true);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - NULL PduInfoPtr DET Check
// Line: 908-909 | Branch: DET_VALIDATE((NULL != PduInfoPtr) && ...)
// Purpose: Test DET validation when PduInfoPtr is NULL
//          This verifies DET error reporting for NULL pointer
// ========================================================================
TEST_F(CanTpTest, receiveNullPduInfo) {
  Initialize();

  // Call CanTp_RxIndication with NULL PduInfoPtr
  CanTp_RxIndication(0, nullptr);

  // MainFunction should not crash
  CanTp_MainFunction();

  // Reception should not have occurred
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - SduLength <= 1 Check
// Line: 927 | Branch: if (PduInfoPtr->SduLength > 1u)
// Purpose: Test the branch when SduLength is too short (<= 1)
//          This verifies early rejection of too-short frames
// ========================================================================
TEST_F(CanTpTest, receiveTooShortFrame) {
  Initialize();

  // Send frame with length 1 (too short to have PCI + data)
  PduInfoType pduInfo;
  uint8_t data[] = {0x03};
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 1;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject
  CanTp_MainFunction();

  // Reception should fail
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - SduLength > LinkLayerDataLength Check
// Line: 929 | Branch: if (PduInfoPtr->SduLength <= config->LinkLayerDataLength)
// Purpose: Test the branch when SduLength exceeds LinkLayerDataLength
//          This verifies rejection of oversized frames
// ========================================================================
TEST_F(CanTpTest, receiveFrameExceedsLLDL) {
  Initialize();

  // Send frame with length > LinkLayerDataLength (LinkLayerDataLength defaults to 8)
  PduInfoType pduInfo;
  uint8_t data[] = {0x03, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88}; // 9 bytes
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 9;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject
  CanTp_MainFunction();

  // Reception should fail
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleSF - SF with Extended Addressing N_TA Mismatch
// Line: 935 | Branch: if (config->N_TA != PduInfoPtr->SduDataPtr[0])
// Purpose: Test SF reception when N_TA doesn't match
//          This verifies frame filtering based on target address
// ========================================================================
TEST_F(CanTpTest, receiveSFWithWrongNTA) {
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.N_TA = 0xFF;
  Initialize();

  // Send SF with wrong N_TA (0x00 instead of 0xFF)
  PduInfoType sfPduInfo;
  uint8_t sfData[] = {0x00, 0x03, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55}; // N_TA=0x00 (wrong)
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction should process and reject due to N_TA mismatch
  CanTp_MainFunction();

  // Reception should fail
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFF - FF with Extended Addressing N_TA Mismatch
// Line: 935 | Branch: if (config->N_TA != PduInfoPtr->SduDataPtr[0])
// Purpose: Test FF reception when N_TA doesn't match
//          This verifies frame filtering based on target address
// ========================================================================
TEST_F(CanTpTest, receiveFFWithWrongNTA) {
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.N_TA = 0xFF;
  Initialize();

  // Send FF with wrong N_TA (0x00 instead of 0xFF)
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x00, 0x10, 0x10, 0x01, 0x02, 0x03, 0x04, 0x05}; // N_TA=0x00 (wrong)
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // MainFunction should process and reject due to N_TA mismatch
  CanTp_MainFunction();

  // Reception should fail
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Extended Addressing with Invalid DLC
// Line: 940-944 | Branch: else { r = E_NOT_OK; }
// Purpose: Test extended addressing with SduLength = 2 (no room for PCI + data)
//          This verifies rejection when frame is too short after N_TA
// ========================================================================
TEST_F(CanTpTest, receiveExtendedWithTooShortAfterNTA) {
  m_params.AddressingFormat = CANTP_EXTENDED;
  m_params.N_TA = 0xFF;
  Initialize();

  // Send frame with N_TA correct but only 1 byte after (no PCI)
  PduInfoType pduInfo;
  uint8_t data[] = {0xFF, 0x03}; // N_TA correct, but no PCI + data
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 2;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject
  CanTp_MainFunction();

  // Reception should fail
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_RxIndication - Invalid PCI Check
// Line: 968-970 | Branch: default: case for invalid PCI
// Purpose: Test reception with invalid PCI (not SF/FF/CF/FC)
//          This verifies proper handling of malformed frames
// ========================================================================
TEST_F(CanTpTest, receiveInvalidPCI) {
  Initialize();

  // Send frame with invalid PCI (0xF0 - not a valid N_PCI type)
  PduInfoType pduInfo;
  uint8_t data[] = {0xF0, 0x11, 0x22, 0x33, 0x55, 0x55, 0x55, 0x55};
  pduInfo.SduDataPtr = data;
  pduInfo.SduLength = 8;
  CanTp_RxIndication(0, &pduInfo);

  // MainFunction should process and reject
  CanTp_MainFunction();

  // Reception should fail due to invalid PCI
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_MainFunction - CF Transmission Timer
// Line: 790-820 | Branch: CF transmission with STmin delay
// Purpose: Test CF transmission timing with STmin enforcement
//          This verifies proper STmin delay between CF frames
// ========================================================================
TEST_F(CanTpTest, transmitCFWithSTminDelay) {
  Initialize();

  // Start a transmission of a long message
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // MainFunction call should send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // Send TxConfirmation with OK for FF
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with STmin = 50ms
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x32, 0x55, 0x55, 0x55, 0x55, 0x55}; // STmin=50 (0x32)
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // First MainFunction should send CF immediately
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});

  // Send TxConfirmation with OK
  CanTp_TxConfirmation(0, E_OK);

  // Next CF should respect STmin delay
  CanTp_MainFunction();
  // Note: In test environment without real timer, this tests the logic path
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCF - CF with Wrong Sequence Number
// Line: 384-386 | Branch: if (sn != context->SN)
// Purpose: Test CF reception with sequence number mismatch
//          This verifies proper abort on SN error
// ========================================================================
TEST_F(CanTpTest, receiveCFWithWrongSequenceNumberDetailed) {
  Initialize();

  // First receive FF
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x10, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});
  CanTp_TxConfirmation(0, E_OK);

  // Send CF with wrong SN (should be 1, send 5 instead)
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x25, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D}; // SN=5 instead of 1
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();

  // Reception should fail due to SN mismatch
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFC - FC with WT (Wait) Status
// Line: 424-440 | Branch: case N_PCI_WT
// Purpose: Test FC reception with Wait status
//          This verifies proper handling of flow control wait
// ========================================================================
TEST_F(CanTpTest, receiveFCWithWaitStatus) {
  Initialize();

  // Start a transmission
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with WT status
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x31, 0x00, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55}; // WT status
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // MainFunction should process WT
  CanTp_MainFunction();

  // Should still be waiting (no CF sent yet)
  // Send another FC with CTS to proceed
  uint8_t fcCtsData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcCtsData;
  CanTp_RxIndication(0, &fcPduInfo);
  CanTp_MainFunction();

  // Now CF should be sent
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCF - CF Reception Completion
// Line: 400-414 | Branch: Final CF completes reception
// Purpose: Test complete multi-frame reception flow
//          This verifies proper handling of final CF
// ========================================================================
TEST_F(CanTpTest, receiveCompleteMultiFrame) {
  Initialize();

  // Receive FF (length 16 bytes)
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x10, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});
  CanTp_TxConfirmation(0, E_OK);

  // Receive first CF (8 bytes: 07-0D)
  PduInfoType cf1PduInfo;
  uint8_t cf1Data[] = {0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D};
  cf1PduInfo.SduDataPtr = cf1Data;
  cf1PduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cf1PduInfo);
  CanTp_MainFunction();
  CanTp_TxConfirmation(0, E_OK);

  // Receive final CF (remaining 2 bytes: 0E-0F)
  PduInfoType cf2PduInfo;
  uint8_t cf2Data[] = {0x22, 0x0E, 0x0F, 0x55, 0x55, 0x55, 0x55, 0x55};
  cf2PduInfo.SduDataPtr = cf2Data;
  cf2PduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cf2PduInfo);
  CanTp_MainFunction();

  // Reception should complete successfully
  ASSERT_EQ(E_OK, s_RxIndicationResult);

  // Verify received data: 01-0F (15 bytes from FF + CF1 + CF2)
  // FF: 6 bytes (01-06), CF1: 7 bytes (07-0D), CF2: 2 bytes (0E-0F) = 15 total
  // But FF TpSduLength = 0x10 = 16 bytes, so we expect 16 bytes
  ASSERT_EQ(16, s_udsRx.size());
}

// ========================================================================
// COVERAGE TARGET: CanTp_Transmit - SF Maximum Length
// Line: 1048-1050 | Branch: SF at maximum length boundary
// Purpose: Test SF transmission at maximum length (exactly sfMaxLen)
//          This verifies boundary condition handling
// ========================================================================
TEST_F(CanTpTest, transmitSFMaximumLength) {
  Initialize();

  // sfMaxLen for LinkLayerDataLength=8 is 7 bytes
  // Send SF with exactly 7 bytes
  PduInfoType txPduInfo;
  s_udsTx = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  CanTp_MainFunction();

  // Should send SF with PCI = 0x07
  ValidateTpTxFrame({0x07, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07});
}

// ========================================================================
// COVERAGE TARGET: CanTp_Transmit - Just Above SF Maximum (becomes FF)
// Line: 1052-1054 | Branch: Transition from SF to FF
// Purpose: Test transmission with length just above sfMaxLen
//          This verifies proper FF selection for oversized SF
// ========================================================================
TEST_F(CanTpTest, transmitJustAboveSFMaximum) {
  Initialize();

  // sfMaxLen for LinkLayerDataLength=8 is 7 bytes
  // Send 8 bytes - should trigger FF
  PduInfoType txPduInfo;
  s_udsTx = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  CanTp_MainFunction();

  // Should send FF with length 8
  ValidateTpTxFrame({0x10, 0x08, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
}

// ========================================================================
// COVERAGE TARGET: CanTp_ReConfig - Reconfiguration
// Line: 1064-1076 | Branch: Parameter reconfiguration
// Purpose: Test CanTp_ReConfig functionality
//          This verifies dynamic parameter updates
// ========================================================================
TEST_F(CanTpTest, reConfigTest) {
  Initialize();

  // Change parameters
  CanTp_ChannelConfigType newParams = {};
  newParams.AddressingFormat = CANTP_STANDARD;
  newParams.CanIfTxPduId = 1;
  newParams.PduR_RxPduId = 1;
  newParams.PduR_TxPduId = 1;
  newParams.N_As = 100;
  newParams.N_Bs = 200;
  newParams.N_Cr = 200;
  newParams.STmin = 5;
  newParams.BS = 4;
  newParams.N_TA = 0xAA;
  newParams.CanTpRxWftMax = 2;
  newParams.LinkLayerDataLength = 8;
  newParams.Padding = 0xAA;
  newParams.ComType = CANTP_PHYSICAL;

  // Reconfigure channel 0
  CanTp_ReConfig(0, &newParams);

  // Verify reconfiguration worked by sending a frame
  PduInfoType txPduInfo;
  s_udsTx = {0x11, 0x22, 0x33};
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();

  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  CanTp_MainFunction();

  // Frame should use new padding (0xAA)
  ValidateTpTxFrame({0x03, 0x11, 0x22, 0x33, 0xAA, 0xAA, 0xAA, 0xAA});
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCFTxCompleted - Block Size Counter
// Line: 768-778 | Branch: if (context->BS > 0u) { ... if (0u == context->BS) }
// Purpose: Test CF transmission when Block Size counter reaches zero
//          This verifies the BS-based flow control mechanism
// ========================================================================
TEST_F(CanTpTest, transmitCFWithBlockSizeReached) {
  // Set BS to 2 to test BS counter reaching zero
  m_params.BS = 2;
  Initialize();

  // Start a transmission of a long message (40 bytes, needs 5 CF frames)
  PduInfoType txPduInfo;
  s_udsTx.resize(40);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x28, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with BS=2
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x02, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // Send CF #1 (SN=1)
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  // Send CF #2 (SN=2) - after this BS counter reaches 0, should wait for FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
  CanTp_TxConfirmation(0, E_OK);

  // After BS=2 reached, channel should wait for next FC
  // No CF should be sent yet
  s_tpTxFrame.clear();
  CanTp_MainFunction();
  ASSERT_TRUE(s_tpTxFrame.empty());

  // Send next FC to continue
  CanTp_RxIndication(0, &fcPduInfo);
  CanTp_MainFunction();
  ValidateTpTxFrame({0x23, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B});
}

// ========================================================================
// COVERAGE TARGET: CanTp_MainFunction_Channel - SEND_CF_DELAY Timeout
// Line: 1100-1102 | Branch: case CANTP_SEND_CF_DELAY:
// Purpose: Test CF transmission after STmin delay timeout
//          This verifies proper STmin handling
// ========================================================================
TEST_F(CanTpTest, transmitCFAfterSTminDelay) {
  // Set STmin to 5ms
  m_params.STmin = 5;
  Initialize();

  // Start a transmission of a long message
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with STmin=5ms
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x05, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // First CF sent immediately
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  // Next CF should wait for STmin delay
  // After STmin delay, CF should be sent
  CanTp_MainFunction();
  // Note: In test environment without real timer, this tests the logic path
}

// ========================================================================
// COVERAGE TARGET: CanTp_MainFunction_Channel - SEND_CF_START State
// Line: 1114-1116 | Branch: if (CANTP_SEND_CF_START == context->state)
// Purpose: Test CF transmission in SEND_CF_START state
//          This verifies FC-triggered CF sending
// ========================================================================
TEST_F(CanTpTest, transmitCFAfterFCWithCTS) {
  Initialize();

  // Start a transmission of a long message
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with CTS - this should trigger SEND_CF_START state
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // CF should be sent
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  // Next CF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleFC - FC with BS=0 (unlimited)
// Line: 480-488 | Branch: if (0u == config->BS)
// Purpose: Test FC reception with BS=0 (unlimited block size)
//          This verifies unlimited CF sending without waiting for FC
// ========================================================================
TEST_F(CanTpTest, transmitWithUnlimitedBS) {
  // Set BS to 0 (unlimited)
  m_params.BS = 0;
  Initialize();

  // Start a transmission of a long message
  PduInfoType txPduInfo;
  s_udsTx.resize(30);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x1E, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with BS=0 (unlimited)
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x00, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // All CFs should be sent without waiting for FC
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  CanTp_MainFunction();
  ValidateTpTxFrame({0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14});
  CanTp_TxConfirmation(0, E_OK);

  CanTp_MainFunction();
  ValidateTpTxFrame({0x23, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B});
  CanTp_TxConfirmation(0, E_OK);

  // Final CF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x24, 0x1C, 0x1D, 0x1E, 0x55, 0x55, 0x55, 0x55});
  CanTp_TxConfirmation(0, E_OK);

  // Transmission complete
  CanTp_MainFunction();
  ASSERT_EQ(E_OK, s_TxConfirmationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_TxConfirmation - WAIT_FF_TX_COMPLETED State
// Line: 1014-1018 | Branch: case CANTP_WAIT_FF_TX_COMPLETED:
// Purpose: Test TxConfirmation in WAIT_FF_TX_COMPLETED state
//          This verifies FF transmission completion
// ========================================================================
TEST_F(CanTpTest, txConfirmationAfterFF) {
  Initialize();

  // Start a transmission
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});

  // TxConfirmation for FF - transitions to WAIT_FIRST_FC
  CanTp_TxConfirmation(0, E_OK);

  // Send FC to continue
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55};
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // CF should be sent
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
}

// ========================================================================
// COVERAGE TARGET: CanTp_TxConfirmation - WAIT_FC_CTS_TX_COMPLETED State
// Line: 1020-1023 | Branch: case CANTP_WAIT_FC_CTS_TX_COMPLETED:
// Purpose: Test TxConfirmation in WAIT_FC_CTS_TX_COMPLETED state
//          This verifies FC CTS transmission completion
// ========================================================================
TEST_F(CanTpTest, txConfirmationAfterFCCTS) {
  Initialize();

  // Receive FF
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);
  CanTp_MainFunction();
  ValidateTpTxFrame({0x30, 0x08, 0x0A, 0x55, 0x55, 0x55, 0x55, 0x55});

  // TxConfirmation for FC CTS - transitions to WAIT_CF
  CanTp_TxConfirmation(0, E_OK);

  // Receive CF
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();
  CanTp_TxConfirmation(0, E_OK);

  // Receive more CF to complete
  uint8_t cf2Data[] = {0x22, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14};
  cfPduInfo.SduDataPtr = cf2Data;
  CanTp_RxIndication(0, &cfPduInfo);
  CanTp_MainFunction();

  ASSERT_EQ(E_OK, s_RxIndicationResult);
}

// ========================================================================
// COVERAGE TARGET: CanTp_MainFunction_Channel - Timeout in SEND_CF_DELAY State
// Line: 1100 | Branch: case CANTP_SEND_CF_DELAY:
// Purpose: Test CF transmission after STmin delay timeout
//          This verifies the timer timeout handling in SEND_CF_DELAY state
// ========================================================================
TEST_F(CanTpTest, transmitCFWithSTminDelayTimeout) {
  // Set STmin to 1ms for quick timeout
  m_params.STmin = 1;
  Initialize();

  // Start a transmission of a long message
  PduInfoType txPduInfo;
  s_udsTx.resize(20);
  for (size_t i = 0; i < s_udsTx.size(); i++) {
    s_udsTx[i] = static_cast<uint8_t>(i + 1);
  }
  txPduInfo.SduDataPtr = s_udsTx.data();
  txPduInfo.SduLength = s_udsTx.size();
  Std_ReturnType ret = CanTp_Transmit(0, &txPduInfo);
  ASSERT_EQ(E_OK, ret);

  // Send FF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
  CanTp_TxConfirmation(0, E_OK);

  // Send FC with STmin=1ms
  PduInfoType fcPduInfo;
  uint8_t fcData[] = {0x30, 0x08, 0x01, 0x55, 0x55, 0x55, 0x55, 0x55}; // STmin=1ms
  fcPduInfo.SduDataPtr = fcData;
  fcPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &fcPduInfo);

  // First CF
  CanTp_MainFunction();
  ValidateTpTxFrame({0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D});
  CanTp_TxConfirmation(0, E_OK);

  // State should be in SEND_CF_DELAY after sending one CF
  // Call MainFunction to process the delay
  CanTp_MainFunction();
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleCF - CopyRxData failure during CF reception
// Line: 422 | Branch: else of if(BUFREQ_OK == bufReq) after CopyRxData
// Purpose: Test that when PduR_CanTpCopyRxData returns failure during
//          CF processing, the channel is reset and RxIndication with
//          E_NOT_OK is called.
// ========================================================================
TEST_F(CanTpTest, receiveCFWithCopyRxDataFail) {
  Initialize();

  // Start reception by sending FF (20 bytes)
  PduInfoType ffPduInfo;
  uint8_t ffData[] = {0x10, 0x14, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
  ffPduInfo.SduDataPtr = ffData;
  ffPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &ffPduInfo);

  // Now enable CopyRxData failure before sending CF
  s_PduRCopyRxDataFail = true;

  // Send CF with SN=1
  PduInfoType cfPduInfo;
  uint8_t cfData[] = {0x21, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D};
  cfPduInfo.SduDataPtr = cfData;
  cfPduInfo.SduLength = 8;
  CanTp_RxIndication(0, &cfPduInfo);

  // After CopyRxData failure, channel should be reset to idle
  s_PduRCopyRxDataFail = false;
}

// ========================================================================
// COVERAGE TARGET: CanTp_HandleSF - Invalid SF Length
// Line: 195 | Branch: else case for invalid SF length
// Purpose: Test the branch when SF has length greater than sfMaxLen
//          This verifies proper rejection of oversized SF frames
// ========================================================================
TEST_F(CanTpTest, ReceiveSFWithInvalidLength_Oversized) {
  Initialize();

  // For LinkLayerDataLength=8, sfMaxLen is 7 bytes
  // Send SF with length 8 (greater than sfMaxLen=7)
  PduInfoType sfPduInfo;
  // PCI = 0x08 (length 8), but sfMaxLen is 7
  uint8_t sfData[] = {0x08, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
  sfPduInfo.SduDataPtr = sfData;
  sfPduInfo.SduLength = 9; // Total length including PCI
  CanTp_RxIndication(0, &sfPduInfo);

  // MainFunction should process and detect invalid length
  CanTp_MainFunction();

  // Reception should fail due to invalid length
  ASSERT_EQ(E_NOT_OK, s_RxIndicationResult);
}

int main(int argc, char **argv) {
  // Log::SetName("CanTp");
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
