/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Interface AUTOSAR CP R23-11 (Document ID 417)
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "EthIf.h"
#include "TcpIp.h"
#include "EthIf_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_ETHIF 0
#define AS_LOG_ETHIFE 2
#define ETHIF_MAX_RX_FRAMES_PER_CYCLE 16u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static boolean EthIf_ValidateCtrl(uint8 ctrlIdx, uint8 sid);
static uint8 EthIf_FindEthIfCtrlIdx(uint8 ethCtrlIdx);
static boolean EthIf_IsFrameTypeSupported(const EthIf_CtrlConfigType *config,
                                          Eth_FrameType frameType);
/* ================================ [ DATAS     ] ============================================== */
static const EthIf_ConfigType *ethIfConfig = NULL;
/* ================================ [ LOCALS    ] ============================================== */
static boolean EthIf_ValidateCtrl(uint8 ctrlIdx, uint8 sid) {
  boolean valid = FALSE;

  if (NULL == ethIfConfig) {
    DET_VALIDATE(FALSE, sid, ETHIF_E_UNINIT, return FALSE);
  } else if (ctrlIdx >= ethIfConfig->NumOfControllers) {
    DET_VALIDATE(FALSE, sid, ETHIF_E_INV_CTRL_IDX, return FALSE);
  } else {
    valid = TRUE;
  }

  return valid;
}

static uint8 EthIf_FindEthIfCtrlIdx(uint8 ethCtrlIdx) {
  uint8 i;
  uint8 foundIdx = 0xFFu;

  for (i = 0u; i < ethIfConfig->NumOfControllers; i++) {
    if (ethIfConfig->CtrlConfigs[i].EthCtrlIdx == ethCtrlIdx) {
      foundIdx = i;
      break;
    }
  }

  return foundIdx;
}

/* @SWS_EthIf_00067, @SWS_EthIf_00075: accept every configured frame type
 * (default: IPv4, ARP, IPv6, VLAN), not just IPv4/ARP. */
static boolean EthIf_IsFrameTypeSupported(const EthIf_CtrlConfigType *config,
                                          Eth_FrameType frameType) {
  boolean supported = FALSE;
  uint8 i;

  if (NULL != config) {
    for (i = 0u; i < config->NumOfFrameTypes; i++) {
      if (config->FrameTypes[i] == frameType) {
        supported = TRUE;
        break;
      }
    }
  }

  return supported;
}
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_EthIf_00024, @SWS_EthIf_00025 */
void EthIf_Init(const EthIf_ConfigType *configPtr) {
  uint8 i;
  Std_ReturnType ret;
  Eth_ModeType mode = ETH_MODE_DOWN;

  DET_VALIDATE(NULL != configPtr, ETHIF_SID_INIT, ETHIF_E_PARAM_POINTER, return);

  ethIfConfig = configPtr;
  for (i = 0u; i < configPtr->NumOfControllers; i++) {
    configPtr->CtrlConfigs[i].Context->CtrlMode = ETH_MODE_DOWN;
    configPtr->CtrlConfigs[i].Context->LinkUp = FALSE;
    ret = Eth_GetControllerMode(configPtr->CtrlConfigs[i].EthCtrlIdx, &mode);
    if (E_OK == ret) {
      configPtr->CtrlConfigs[i].Context->CtrlMode = mode;
      if (ETH_MODE_ACTIVE == mode) {
        configPtr->CtrlConfigs[i].Context->LinkUp = TRUE;
      }
    }
  }
}

/* @SWS_EthIf_00035, @SWS_EthIf_00266 */
Std_ReturnType EthIf_SetControllerMode(uint8 ctrlIdx, Eth_ModeType ctrlMode) {
  Std_ReturnType ret = E_NOT_OK;
  const EthIf_CtrlConfigType *config = NULL;
  Eth_ModeType mappedMode = ETH_MODE_DOWN;
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, ETHIF_SID_SET_CONTROLLER_MODE);
  if (FALSE == valid) {
    ret = E_NOT_OK;
  } else if ((ETH_MODE_DOWN != ctrlMode) && (ETH_MODE_ACTIVE != ctrlMode) &&
             (ETH_MODE_ACTIVE_WITH_WAKEUP_REQUEST != ctrlMode)) {
    DET_VALIDATE(FALSE, ETHIF_SID_SET_CONTROLLER_MODE, ETHIF_E_INV_MODE, return E_NOT_OK);
  } else {
    config = &ethIfConfig->CtrlConfigs[ctrlIdx];
    if (ETH_MODE_ACTIVE_WITH_WAKEUP_REQUEST == ctrlMode) {
      mappedMode = ETH_MODE_ACTIVE;
    } else {
      mappedMode = ctrlMode;
    }
    ret = Eth_SetControllerMode(config->EthCtrlIdx, mappedMode);
    if (E_OK == ret) {
      config->Context->CtrlMode = mappedMode;
      if (ETH_MODE_ACTIVE == mappedMode) {
        config->Context->LinkUp = TRUE;
      } else {
        config->Context->LinkUp = FALSE;
      }
    }
  }

  return ret;
}

/* @SWS_EthIf_00040, @SWS_EthIf_00041, @SWS_EthIf_00042, @SWS_EthIf_00043 */
Std_ReturnType EthIf_GetControllerMode(uint8 ctrlIdx, Eth_ModeType *ctrlModePtr) {
  Std_ReturnType ret = E_NOT_OK;
  const EthIf_CtrlConfigType *config = NULL;
  Eth_ModeType mode = ETH_MODE_DOWN;
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, 0x04u);
  if (FALSE == valid) {
    ret = E_NOT_OK;
  } else if (NULL == ctrlModePtr) {
    DET_VALIDATE(FALSE, 0x04u, ETHIF_E_PARAM_POINTER, return E_NOT_OK);
  } else {
    config = &ethIfConfig->CtrlConfigs[ctrlIdx];
    ret = Eth_GetControllerMode(config->EthCtrlIdx, &mode);
    if (E_OK == ret) {
      config->Context->CtrlMode = mode;
      *ctrlModePtr = mode;
      if (ETH_MODE_ACTIVE == mode) {
        config->Context->LinkUp = TRUE;
      } else {
        config->Context->LinkUp = FALSE;
      }
    }
  }

  return ret;
}

/* @SWS_EthIf_00061, @SWS_EthIf_00062, @SWS_EthIf_00063, @SWS_EthIf_00064 */
void EthIf_GetPhysAddr(uint8 ctrlIdx, uint8 *physAddrPtr) {
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, ETHIF_SID_GET_PHYS_ADDR);
  if (FALSE == valid) {
    /* DET reported by EthIf_ValidateCtrl */
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETHIF_SID_GET_PHYS_ADDR, ETHIF_E_PARAM_POINTER, return);
  } else {
    Eth_GetPhysAddr(ethIfConfig->CtrlConfigs[ctrlIdx].EthCtrlIdx, physAddrPtr);
  }
}

/* @SWS_EthIf_00132 */
void EthIf_SetPhysAddr(uint8 ctrlIdx, const uint8 *physAddrPtr) {
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, ETHIF_SID_SET_PHYS_ADDR);
  if (FALSE == valid) {
    /* DET reported by EthIf_ValidateCtrl */
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETHIF_SID_SET_PHYS_ADDR, ETHIF_E_PARAM_POINTER, return);
  } else {
    Eth_SetPhysAddr(ethIfConfig->CtrlConfigs[ctrlIdx].EthCtrlIdx, physAddrPtr);
  }
}

/* @SWS_EthIf_00134, @SWS_EthIf_00135, @SWS_EthIf_00139 */
Std_ReturnType EthIf_UpdatePhysAddrFilter(uint8 ctrlIdx, const uint8 *physAddrPtr,
                                          Eth_FilterActionType action) {
  Std_ReturnType ret = E_NOT_OK;
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, ETHIF_SID_UPDATE_PHYS_ADDR_FILTER);
  if (FALSE == valid) {
    ret = E_NOT_OK;
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETHIF_SID_UPDATE_PHYS_ADDR_FILTER, ETHIF_E_PARAM_POINTER, return E_NOT_OK);
  } else {
    ret =
      Eth_UpdatePhysAddrFilter(ethIfConfig->CtrlConfigs[ctrlIdx].EthCtrlIdx, physAddrPtr, action);
  }

  return ret;
}

/* @SWS_EthIf_00067 */
BufReq_ReturnType EthIf_ProvideTxBuffer(uint8 ctrlIdx, Eth_FrameType frameType, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr) {
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;
  const EthIf_CtrlConfigType *config = NULL;
  boolean frameSupported;
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, ETHIF_SID_PROVIDE_TX_BUFFER);
  if (FALSE == valid) {
    ret = BUFREQ_E_NOT_OK;
  } else if ((NULL == bufIdxPtr) || (NULL == bufPtr) || (NULL == lenBytePtr)) {
    DET_VALIDATE(FALSE, ETHIF_SID_PROVIDE_TX_BUFFER, ETHIF_E_PARAM_POINTER, return BUFREQ_E_NOT_OK);
  } else {
    config = &ethIfConfig->CtrlConfigs[ctrlIdx];
    frameSupported = EthIf_IsFrameTypeSupported(config, frameType);
    if (FALSE == frameSupported) {
      DET_VALIDATE(FALSE, ETHIF_SID_PROVIDE_TX_BUFFER, ETHIF_E_INV_FRAME_TYPE,
                   return BUFREQ_E_NOT_OK);
    } else if (ETH_MODE_ACTIVE != config->Context->CtrlMode) {
      ret = BUFREQ_E_NOT_OK;
    } else {
      ret = Eth_ProvideTxBuffer(config->EthCtrlIdx, priority, bufIdxPtr, bufPtr, lenBytePtr);
    }
  }

  return ret;
}

/* @SWS_EthIf_00075 */
Std_ReturnType EthIf_Transmit(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Eth_FrameType frameType,
                              boolean txConfirmation, uint16 lenByte, const uint8 *physAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const EthIf_CtrlConfigType *config = NULL;
  boolean frameSupported;
  boolean valid;

  valid = EthIf_ValidateCtrl(ctrlIdx, ETHIF_SID_TRANSMIT);
  if (FALSE == valid) {
    ret = E_NOT_OK;
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETHIF_SID_TRANSMIT, ETHIF_E_PARAM_POINTER, return E_NOT_OK);
  } else {
    config = &ethIfConfig->CtrlConfigs[ctrlIdx];
    frameSupported = EthIf_IsFrameTypeSupported(config, frameType);
    if (FALSE == frameSupported) {
      DET_VALIDATE(FALSE, ETHIF_SID_TRANSMIT, ETHIF_E_INV_FRAME_TYPE, return E_NOT_OK);
    } else if (ETH_MODE_ACTIVE != config->Context->CtrlMode) {
      ret = E_NOT_OK;
    } else {
      ret =
        Eth_Transmit(config->EthCtrlIdx, bufIdx, frameType, txConfirmation, lenByte, physAddrPtr);
    }
  }

  return ret;
}

/* @SWS_EthIf_00082 */
void EthIf_GetVersionInfo(Std_VersionInfoType *versionInfoPtr) {
  DET_VALIDATE(NULL != versionInfoPtr, ETHIF_SID_GET_VERSION_INFO, ETHIF_E_PARAM_POINTER, return);

  versionInfoPtr->VendorId = STD_VENDOR_ID_AS;
  versionInfoPtr->ModuleId = MODULE_ID_ETHIF;
  versionInfoPtr->SwMajorVersion = 1;
  versionInfoPtr->SwMinorVersion = 0;
  versionInfoPtr->SwPatchVersion = 0;
}

/* @SWS_EthIf_00085, @SWS_EthIf_00086, @SWS_EthIf_00087 */
void EthIf_RxIndication(uint8 ctrlIdx, Eth_FrameType frameType, boolean isBroadcast,
                        const uint8 *physAddrPtr, const Eth_DataType *dataPtr, uint16 lenByte) {
  uint8 ethIfCtrlIdx = 0xFFu;

  if (NULL == ethIfConfig) {
    DET_VALIDATE(FALSE, ETHIF_SID_RX_INDICATION, ETHIF_E_UNINIT, return);
  } else {
    ethIfCtrlIdx = EthIf_FindEthIfCtrlIdx(ctrlIdx);
    if (0xFFu == ethIfCtrlIdx) {
      DET_VALIDATE(FALSE, ETHIF_SID_RX_INDICATION, ETHIF_E_INV_CTRL_IDX, return);
    } else {
      TcpIpV2_RxIndication(ethIfCtrlIdx, frameType, isBroadcast, physAddrPtr, dataPtr, lenByte);
    }
  }
}

/* @SWS_EthIf_00091, @SWS_EthIf_00092, @SWS_EthIf_00093, @SWS_EthIf_00255 */
void EthIf_TxConfirmation(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Std_ReturnType result) {
  uint8 ethIfCtrlIdx = 0xFFu;

  if (NULL == ethIfConfig) {
    DET_VALIDATE(FALSE, ETHIF_SID_TX_CONFIRMATION, ETHIF_E_UNINIT, return);
  } else {
    ethIfCtrlIdx = EthIf_FindEthIfCtrlIdx(ctrlIdx);
    if (0xFFu == ethIfCtrlIdx) {
      DET_VALIDATE(FALSE, ETHIF_SID_TX_CONFIRMATION, ETHIF_E_INV_CTRL_IDX, return);
    } else {
      TcpIpV2_TxConfirmation(ethIfCtrlIdx, bufIdx, result);
    }
  }
}

/* @SWS_EthIf_00097: drain the configured Rx queue and honor Eth_Receive status */
void EthIf_MainFunctionRx(void) {
  const EthIf_CtrlConfigType *config = NULL;
  Eth_RxStatusType rxStatus = ETH_NOT_RECEIVED;
  uint8 i;
  uint8 frames;

  if (NULL != ethIfConfig) {
    for (i = 0u; i < ethIfConfig->NumOfControllers; i++) {
      config = &ethIfConfig->CtrlConfigs[i];
      frames = 0u;
      do {
        rxStatus = ETH_NOT_RECEIVED;
        Eth_Receive(config->EthCtrlIdx, config->RxQueueIdx, &rxStatus);
        frames++;
      } while (((ETH_RECEIVED == rxStatus) ||
                (ETH_RECEIVED_MORE_DATA_AVAILABLE == rxStatus)) &&
               (frames < ETHIF_MAX_RX_FRAMES_PER_CYCLE));
    }
  }
}

/* @SWS_EthIf_00100 */
void EthIf_MainFunctionTx(void) {
  uint8 i;

  if (NULL != ethIfConfig) {
    for (i = 0u; i < ethIfConfig->NumOfControllers; i++) {
      Eth_TxConfirmation(ethIfConfig->CtrlConfigs[i].EthCtrlIdx);
    }
  }
}

/* @SWS_EthIf_00407 */
void EthIf_MainFunctionState(void) {
  uint8 i;
  Eth_ModeType mode = ETH_MODE_DOWN;
  const EthIf_CtrlConfigType *config = NULL;
  Std_ReturnType ret;

  if (NULL != ethIfConfig) {
    for (i = 0u; i < ethIfConfig->NumOfControllers; i++) {
      config = &ethIfConfig->CtrlConfigs[i];
      ret = Eth_GetControllerMode(config->EthCtrlIdx, &mode);
      if (E_OK == ret) {
        config->Context->CtrlMode = mode;
        if (ETH_MODE_ACTIVE == mode) {
          config->Context->LinkUp = TRUE;
        } else {
          config->Context->LinkUp = FALSE;
        }
      }
    }
  }
}

/* @SWS_EthIf_00088 */
void EthIf_CtrlModeIndication(uint8 ctrlIdx, Eth_ModeType ctrlMode) {
  uint8 ethIfCtrlIdx = 0xFFu;

  if (NULL == ethIfConfig) {
    DET_VALIDATE(FALSE, ETHIF_SID_CTRL_MODE_INDICATION, ETHIF_E_UNINIT, return);
  } else {
    ethIfCtrlIdx = EthIf_FindEthIfCtrlIdx(ctrlIdx);
    if (0xFFu == ethIfCtrlIdx) {
      DET_VALIDATE(FALSE, ETHIF_SID_CTRL_MODE_INDICATION, ETHIF_E_INV_CTRL_IDX, return);
    } else {
      ethIfConfig->CtrlConfigs[ethIfCtrlIdx].Context->CtrlMode = ctrlMode;
      if (ETH_MODE_ACTIVE == ctrlMode) {
        ethIfConfig->CtrlConfigs[ethIfCtrlIdx].Context->LinkUp = TRUE;
      } else {
        ethIfConfig->CtrlConfigs[ethIfCtrlIdx].Context->LinkUp = FALSE;
      }
    }
  }
}
