/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Interface AUTOSAR CP R23-11 (Document ID 417)
 */
#ifndef ETHIF_H
#define ETHIF_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* @SWS_EthIf_00114 */
#define ETHIF_E_UNINIT 0x01u
#define ETHIF_E_ALREADY_INITIALIZED 0x10u
#define ETHIF_E_INV_CTRL_IDX 0x02u
#define ETHIF_E_PARAM_POINTER 0x03u
#define ETHIF_E_INV_PARAM 0x04u
#define ETHIF_E_NOT_INITIALIZED 0x05u
#define ETHIF_E_INV_MODE 0x06u
#define ETHIF_E_INV_FRAME_TYPE 0x07u
#define ETHIF_E_INV_PRIORITY 0x08u

/* Service IDs */
#define ETHIF_SID_INIT 0x01u
#define ETHIF_SID_SET_CONTROLLER_MODE 0x03u
#define ETHIF_SID_GET_CONTROLLER_MODE 0x04u
#define ETHIF_SID_MAIN_FUNCTION_STATE 0x05u
#define ETHIF_SID_GET_PHYS_ADDR 0x08u
#define ETHIF_SID_PROVIDE_TX_BUFFER 0x09u
#define ETHIF_SID_TRANSMIT 0x0Au
#define ETHIF_SID_GET_VERSION_INFO 0x0Bu
#define ETHIF_SID_UPDATE_PHYS_ADDR_FILTER 0x0Cu
#define ETHIF_SID_SET_PHYS_ADDR 0x0Du
#define ETHIF_SID_CTRL_MODE_INDICATION 0x0Eu
#define ETHIF_SID_RX_INDICATION 0x10u
#define ETHIF_SID_TX_CONFIRMATION 0x11u
#define ETHIF_SID_MAIN_FUNCTION_RX 0x20u
#define ETHIF_SID_MAIN_FUNCTION_TX 0x21u
/* ================================ [ TYPES     ] ============================================== */
typedef struct EthIf_Config_s EthIf_ConfigType;
typedef struct EthIf_CtrlConfig_s EthIf_CtrlConfigType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_EthIf_00024 */
void EthIf_Init(const EthIf_ConfigType *configPtr);
/* @SWS_EthIf_00035 */
Std_ReturnType EthIf_SetControllerMode(uint8 ctrlIdx, Eth_ModeType ctrlMode);
/* @SWS_EthIf_00040 */
Std_ReturnType EthIf_GetControllerMode(uint8 ctrlIdx, Eth_ModeType *ctrlModePtr);
/* @SWS_EthIf_00061 */
void EthIf_GetPhysAddr(uint8 ctrlIdx, uint8 *physAddrPtr);
/* @SWS_EthIf_00132 */
void EthIf_SetPhysAddr(uint8 ctrlIdx, const uint8 *physAddrPtr);
/* @SWS_EthIf_00134 */
Std_ReturnType EthIf_UpdatePhysAddrFilter(uint8 ctrlIdx, const uint8 *physAddrPtr,
                                          Eth_FilterActionType action);
/* @SWS_EthIf_00067 */
BufReq_ReturnType EthIf_ProvideTxBuffer(uint8 ctrlIdx, Eth_FrameType frameType, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr);
/* @SWS_EthIf_00075 */
Std_ReturnType EthIf_Transmit(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Eth_FrameType frameType,
                              boolean txConfirmation, uint16 lenByte, const uint8 *physAddrPtr);
/* @SWS_EthIf_00082 */
void EthIf_GetVersionInfo(Std_VersionInfoType *versionInfoPtr);
/* @SWS_EthIf_00085 */
void EthIf_RxIndication(uint8 ctrlIdx, Eth_FrameType frameType, boolean isBroadcast,
                        const uint8 *physAddrPtr, const Eth_DataType *dataPtr, uint16 lenByte);
/* @SWS_EthIf_00091 */
void EthIf_TxConfirmation(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Std_ReturnType result);
/* @SWS_EthIf_00097 */
void EthIf_MainFunctionRx(void);
/* @SWS_EthIf_00100 */
void EthIf_MainFunctionTx(void);
/* @SWS_EthIf_00407 */
void EthIf_MainFunctionState(void);
void EthIf_CtrlModeIndication(uint8 ctrlIdx, Eth_ModeType ctrlMode);
#ifdef __cplusplus
}
#endif
#endif /* ETHIF_H */
