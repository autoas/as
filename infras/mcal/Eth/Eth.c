/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Driver AUTOSAR CP R23-11 (Document ID 430)
 */
#ifndef USE_ETH
#define USE_ETH
#endif
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth.h"
#include "EthIf.h"
#include "Eth_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_ETH 0
#define AS_LOG_ETHE 2
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static boolean Eth_ValidateCtrl(uint8 ctrlIdx, uint8 sid);
static boolean Eth_ValidateCtrlActive(uint8 ctrlIdx, uint8 sid, uint8 modeErrorId);
/* ================================ [ DATAS     ] ============================================== */
static const Eth_ConfigType *ethConfig = NULL;
/* ================================ [ LOCALS    ] ============================================== */
static boolean Eth_ValidateCtrl(uint8 ctrlIdx, uint8 sid) {
  boolean valid = FALSE;

  if (NULL == ethConfig) {
    DET_VALIDATE(FALSE, sid, ETH_E_UNINIT, return FALSE);
  } else if (ctrlIdx >= ethConfig->NumOfControllers) {
    DET_VALIDATE(FALSE, sid, ETH_E_INV_CTRL_IDX, return FALSE);
  } else {
    valid = TRUE;
  }

  return valid;
}

static boolean Eth_ValidateCtrlActive(uint8 ctrlIdx, uint8 sid, uint8 modeErrorId) {
  boolean valid = FALSE;
  const Eth_CtrlConfigType *config = NULL;

  if (FALSE == Eth_ValidateCtrl(ctrlIdx, sid)) {
    valid = FALSE;
  } else {
    config = &ethConfig->CtrlConfigs[ctrlIdx];
    if (ETH_PRIV_ACTIVE != config->Context->State) {
      DET_VALIDATE(FALSE, sid, modeErrorId, return FALSE);
    } else {
      valid = TRUE;
    }
  }

  return valid;
}
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_Eth_00027, @SWS_Eth_00028, @SWS_Eth_00280 */
void Eth_Init(const Eth_ConfigType *configPtr) {
  uint8 i;

  DET_VALIDATE(NULL != configPtr, ETH_SID_INIT, ETH_E_PARAM_POINTER, return);

  ethConfig = configPtr;
  for (i = 0u; i < configPtr->NumOfControllers; i++) {
    configPtr->CtrlConfigs[i].Context->State = ETH_PRIV_DOWN;
    Eth_AcInit(&configPtr->CtrlConfigs[i]);
  }
}

/* @SWS_Eth_91009, @SWS_Eth_00276, @SWS_Eth_00043, @SWS_Eth_00129, @SWS_Eth_00301,
 * @SWS_Eth_00281, @SWS_Eth_00045 */
Std_ReturnType Eth_SetControllerMode(uint8 ctrlIdx, Eth_ModeType ctrlMode) {
  Std_ReturnType ret = E_NOT_OK;
  const Eth_CtrlConfigType *config = NULL;
  Eth_ModeType acceptedMode = ETH_MODE_DOWN;

  if (FALSE == Eth_ValidateCtrl(ctrlIdx, ETH_SID_SET_CONTROLLER_MODE)) {
    ret = E_NOT_OK;
  } else if ((ETH_MODE_DOWN != ctrlMode) && (ETH_MODE_ACTIVE != ctrlMode)) {
    DET_VALIDATE(FALSE, ETH_SID_SET_CONTROLLER_MODE, ETH_E_INV_MODE, return E_NOT_OK);
  } else {
    config = &ethConfig->CtrlConfigs[ctrlIdx];
    Eth_AcSetControllerMode(config, ctrlMode);
    Eth_AcGetControllerMode(config, &acceptedMode);
    if (ctrlMode == acceptedMode) {
      if (ETH_MODE_ACTIVE == acceptedMode) {
        config->Context->State = ETH_PRIV_ACTIVE;
      } else {
        config->Context->State = ETH_PRIV_DOWN;
      }
      ret = E_OK;
    } else {
      config->Context->State = ETH_PRIV_DOWN;
      ret = E_NOT_OK;
    }
  }

  return ret;
}

/* @SWS_Eth_91010, @SWS_Eth_00044 */
Std_ReturnType Eth_GetControllerMode(uint8 ctrlIdx, Eth_ModeType *ctrlModePtr) {
  Std_ReturnType ret = E_NOT_OK;
  const Eth_CtrlConfigType *config = NULL;

  if (FALSE == Eth_ValidateCtrl(ctrlIdx, ETH_SID_GET_CONTROLLER_MODE)) {
    ret = E_NOT_OK;
  } else if (NULL == ctrlModePtr) {
    DET_VALIDATE(FALSE, ETH_SID_GET_CONTROLLER_MODE, ETH_E_PARAM_POINTER, return E_NOT_OK);
  } else {
    config = &ethConfig->CtrlConfigs[ctrlIdx];
    Eth_AcGetControllerMode(config, ctrlModePtr);
    ret = E_OK;
  }

  return ret;
}

/* @SWS_Eth_00052, @SWS_Eth_00053 */
void Eth_GetPhysAddr(uint8 ctrlIdx, uint8 *physAddrPtr) {
  if (FALSE == Eth_ValidateCtrl(ctrlIdx, ETH_SID_GET_PHYS_ADDR)) {
    /* DET reported by Eth_ValidateCtrl */
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETH_SID_GET_PHYS_ADDR, ETH_E_PARAM_POINTER, return);
  } else {
    Eth_AcGetPhysAddr(&ethConfig->CtrlConfigs[ctrlIdx], physAddrPtr);
  }
}

/* @SWS_Eth_00151, @SWS_Eth_00139 */
void Eth_SetPhysAddr(uint8 ctrlIdx, const uint8 *physAddrPtr) {
  if (FALSE == Eth_ValidateCtrl(ctrlIdx, ETH_SID_SET_PHYS_ADDR)) {
    /* DET reported by Eth_ValidateCtrl */
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETH_SID_SET_PHYS_ADDR, ETH_E_PARAM_POINTER, return);
  } else {
    Eth_AcSetPhysAddr(&ethConfig->CtrlConfigs[ctrlIdx], physAddrPtr);
  }
}

/* @SWS_Eth_00152, @SWS_Eth_00150, @SWS_Eth_00245 */
Std_ReturnType Eth_UpdatePhysAddrFilter(uint8 ctrlIdx, const uint8 *physAddrPtr,
                                        Eth_FilterActionType action) {
  Std_ReturnType ret = E_NOT_OK;

  if (FALSE == Eth_ValidateCtrl(ctrlIdx, ETH_SID_UPDATE_PHYS_ADDR_FILTER)) {
    ret = E_NOT_OK;
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETH_SID_UPDATE_PHYS_ADDR_FILTER, ETH_E_PARAM_POINTER, return E_NOT_OK);
  } else if ((ETH_ADD_TO_FILTER != action) && (ETH_REMOVE_FROM_FILTER != action)) {
    DET_VALIDATE(FALSE, ETH_SID_UPDATE_PHYS_ADDR_FILTER, ETH_E_INV_PARAM, return E_NOT_OK);
  } else {
    ret = Eth_AcUpdatePhysAddrFilter(&ethConfig->CtrlConfigs[ctrlIdx], physAddrPtr, action);
  }

  return ret;
}

/* @SWS_Eth_00077, @SWS_Eth_00078, @SWS_Eth_00079, @SWS_Eth_00080,
 * @SWS_Eth_00081, @SWS_Eth_00082, @SWS_Eth_00083, @SWS_Eth_00084, @SWS_Eth_00085 */
BufReq_ReturnType Eth_ProvideTxBuffer(uint8 ctrlIdx, uint8 priority, Eth_BufIdxType *bufIdxPtr,
                                      uint8 **bufPtr, uint16 *lenBytePtr) {
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;

  if (FALSE == Eth_ValidateCtrlActive(ctrlIdx, ETH_SID_PROVIDE_TX_BUFFER, ETH_E_INV_MODE)) {
    ret = BUFREQ_E_NOT_OK;
  } else if ((NULL == bufIdxPtr) || (NULL == bufPtr) || (NULL == lenBytePtr)) {
    DET_VALIDATE(FALSE, ETH_SID_PROVIDE_TX_BUFFER, ETH_E_PARAM_POINTER, return BUFREQ_E_NOT_OK);
  } else {
    ret = Eth_AcProvideTxBuffer(&ethConfig->CtrlConfigs[ctrlIdx], priority, bufIdxPtr, bufPtr,
                                lenBytePtr);
  }

  return ret;
}

/* @SWS_Eth_00087, @SWS_Eth_00088, @SWS_Eth_00090, @SWS_Eth_00091,
 * @SWS_Eth_00092, @SWS_Eth_00093, @SWS_Eth_00129 */
Std_ReturnType Eth_Transmit(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Eth_FrameType frameType,
                            boolean txConfirmation, uint16 lenByte, const uint8 *physAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;

  if (FALSE == Eth_ValidateCtrlActive(ctrlIdx, ETH_SID_TRANSMIT, ETH_E_INV_MODE)) {
    ret = E_NOT_OK;
  } else if (NULL == physAddrPtr) {
    DET_VALIDATE(FALSE, ETH_SID_TRANSMIT, ETH_E_PARAM_POINTER, return E_NOT_OK);
  } else {
    ret = Eth_AcTransmit(&ethConfig->CtrlConfigs[ctrlIdx], bufIdx, frameType, txConfirmation,
                         lenByte, physAddrPtr);
  }

  return ret;
}

/* @SWS_Eth_00095, @SWS_Eth_00097, @SWS_Eth_00098, @SWS_Eth_00132 */
void Eth_Receive(uint8 ctrlIdx, uint8 queueIdx, Eth_RxStatusType *rxStatusPtr) {
  const Eth_CtrlConfigType *config = NULL;

  if (FALSE == Eth_ValidateCtrlActive(ctrlIdx, ETH_SID_RECEIVE, ETH_E_INV_MODE)) {
    /* DET reported by Eth_ValidateCtrlActive */
  } else if (NULL == rxStatusPtr) {
    DET_VALIDATE(FALSE, ETH_SID_RECEIVE, ETH_E_PARAM_POINTER, return);
  } else {
    config = &ethConfig->CtrlConfigs[ctrlIdx];
    if (queueIdx >= config->NumOfRxQueues) {
      DET_VALIDATE(FALSE, ETH_SID_RECEIVE, ETH_E_INV_PARAM, return);
    } else {
      *rxStatusPtr = ETH_NOT_RECEIVED;
      Eth_AcReceive(config);
    }
  }
}

/* @SWS_Eth_00100, @SWS_Eth_00101, @SWS_Eth_00102, @SWS_Eth_00103 */
void Eth_TxConfirmation(uint8 ctrlIdx) {
  Std_ReturnType result = E_NOT_OK;
  Eth_BufIdxType bufIdx = 0u;
  const Eth_CtrlConfigType *config = NULL;

  if (FALSE == Eth_ValidateCtrl(ctrlIdx, ETH_SID_TX_CONFIRMATION)) {
    /* DET reported by Eth_ValidateCtrl */
  } else {
    config = &ethConfig->CtrlConfigs[ctrlIdx];
    while (E_OK == Eth_AcTxConfirmation(config, &bufIdx, &result)) {
      EthIf_TxConfirmation(ctrlIdx, bufIdx, result);
    }
  }
}

/* @SWS_Eth_00106 */
void Eth_GetVersionInfo(Std_VersionInfoType *versionInfoPtr) {
  DET_VALIDATE(NULL != versionInfoPtr, ETH_SID_GET_VERSION_INFO, ETH_E_PARAM_POINTER, return);

  versionInfoPtr->VendorId = STD_VENDOR_ID_AS;
  versionInfoPtr->ModuleId = MODULE_ID_ETH;
  versionInfoPtr->SwMajorVersion = 1;
  versionInfoPtr->SwMinorVersion = 0;
  versionInfoPtr->SwPatchVersion = 0;
}

void Eth_MainFunction(void) {
  /* Polled adapter has no deferred work; EthIf drives Receive and TxConfirmation. */
}
