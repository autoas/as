/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Driver AUTOSAR CP R23-11 (Document ID 430)
 */
#ifndef ETH_H
#define ETH_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Types.h"
#include "ComStack_Types.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
#define ETH_MAC_ADDR_LENGTH 6u
#define ETH_HEADER_LENGTH 14u
#define ETH_MAX_FRAME_LENGTH 1514u

/* @SWS_Eth_00016 */
#define ETH_E_INV_CTRL_IDX 0x01u
#define ETH_E_UNINIT 0x02u
#define ETH_E_PARAM_POINTER 0x03u
#define ETH_E_INV_PARAM 0x04u
#define ETH_E_INV_MODE 0x05u
#define ETH_E_INV_CLKUNIT_IDX 0x06u

/* Service IDs */
#define ETH_SID_INIT 0x01u
#define ETH_SID_SET_CONTROLLER_MODE 0x03u
#define ETH_SID_GET_CONTROLLER_MODE 0x04u
#define ETH_SID_GET_PHYS_ADDR 0x08u
#define ETH_SID_PROVIDE_TX_BUFFER 0x09u
#define ETH_SID_TRANSMIT 0x0Au
#define ETH_SID_RECEIVE 0x0Bu
#define ETH_SID_TX_CONFIRMATION 0x0Cu
#define ETH_SID_GET_VERSION_INFO 0x0Du
#define ETH_SID_UPDATE_PHYS_ADDR_FILTER 0x12u
#define ETH_SID_SET_PHYS_ADDR 0x13u
#define ETH_SID_MAIN_FUNCTION 0x20u

/* @SWS_Eth_91011 */
#define ETH_MODE_DOWN ((Eth_ModeType)0x00)
#define ETH_MODE_ACTIVE ((Eth_ModeType)0x01)
#define ETH_MODE_ACTIVE_WITH_WAKEUP_REQUEST ((Eth_ModeType)0x02)
#define ETH_MODE_ACTIVE_TX_OFFLINE ((Eth_ModeType)0x03)

/* @SWS_Eth_00162 */
#define ETH_RECEIVED ((Eth_RxStatusType)0x00)
#define ETH_NOT_RECEIVED ((Eth_RxStatusType)0x01)
#define ETH_RECEIVED_MORE_DATA_AVAILABLE ((Eth_RxStatusType)0x02)

/* @SWS_Eth_00163 */
#define ETH_ADD_TO_FILTER ((Eth_FilterActionType)0x00)
#define ETH_REMOVE_FROM_FILTER ((Eth_FilterActionType)0x01)

#define ETH_FRAME_TYPE_IPV4 0x0800u
#define ETH_FRAME_TYPE_ARP 0x0806u
#define ETH_FRAME_TYPE_VLAN 0x8100u
#define ETH_FRAME_TYPE_IPV6 0x86DDu
/* ================================ [ TYPES     ] ============================================== */
/* @SWS_Eth_91011 */
typedef uint8 Eth_ModeType;

/* @SWS_Eth_00160 */
typedef uint16 Eth_FrameType;

/* @SWS_Eth_00161 */
typedef uint8 Eth_DataType;

/* @SWS_Eth_00160 */
typedef uint8 Eth_BufIdxType;

/* @SWS_Eth_00162 */
typedef uint8 Eth_RxStatusType;

/* @SWS_Eth_00163 */
typedef uint8 Eth_FilterActionType;

typedef struct Eth_Config_s Eth_ConfigType;
typedef struct Eth_CtrlConfig_s Eth_CtrlConfigType;

/* ================================ [ DECLARES  ] ============================================== */
/* Adapter contract (same pattern as Fls_Ac* in Fls.h): every entry point receives the channel
 * const config pointer, so the platform adapter gets AcContext / PhysAddr / CtrlIdx itself. */
void Eth_AcInit(const Eth_CtrlConfigType *configPtr);
void Eth_AcSetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType mode);
void Eth_AcGetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType *modePtr);
void Eth_AcGetPhysAddr(const Eth_CtrlConfigType *configPtr, uint8 *physAddrPtr);
void Eth_AcSetPhysAddr(const Eth_CtrlConfigType *configPtr, const uint8 *physAddrPtr);
Std_ReturnType Eth_AcUpdatePhysAddrFilter(const Eth_CtrlConfigType *configPtr,
                                          const uint8 *physAddrPtr, Eth_FilterActionType action);
BufReq_ReturnType Eth_AcProvideTxBuffer(const Eth_CtrlConfigType *configPtr, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr);
Std_ReturnType Eth_AcTransmit(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType bufIdx,
                              Eth_FrameType frameType, boolean txConfirmation, uint16 lenByte,
                              const uint8 *physAddrPtr);
void Eth_AcReceive(const Eth_CtrlConfigType *configPtr);
Std_ReturnType Eth_AcTxConfirmation(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType *bufIdxPtr,
                                    Std_ReturnType *resultPtr);
Std_ReturnType Eth_AcGetLinkState(const Eth_CtrlConfigType *configPtr, boolean *linkUpPtr);
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_Eth_00027 */
void Eth_Init(const Eth_ConfigType *configPtr);
/* @SWS_Eth_91009 */
Std_ReturnType Eth_SetControllerMode(uint8 ctrlIdx, Eth_ModeType ctrlMode);
/* @SWS_Eth_91010 */
Std_ReturnType Eth_GetControllerMode(uint8 ctrlIdx, Eth_ModeType *ctrlModePtr);
/* @SWS_Eth_00052 */
void Eth_GetPhysAddr(uint8 ctrlIdx, uint8 *physAddrPtr);
/* @SWS_Eth_00151 */
void Eth_SetPhysAddr(uint8 ctrlIdx, const uint8 *physAddrPtr);
/* @SWS_Eth_00152 */
Std_ReturnType Eth_UpdatePhysAddrFilter(uint8 ctrlIdx, const uint8 *physAddrPtr,
                                        Eth_FilterActionType action);
/* @SWS_Eth_00077 */
BufReq_ReturnType Eth_ProvideTxBuffer(uint8 ctrlIdx, uint8 priority, Eth_BufIdxType *bufIdxPtr,
                                      uint8 **bufPtr, uint16 *lenBytePtr);
/* @SWS_Eth_00087 */
Std_ReturnType Eth_Transmit(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Eth_FrameType frameType,
                            boolean txConfirmation, uint16 lenByte, const uint8 *physAddrPtr);
/* @SWS_Eth_00095 */
void Eth_Receive(uint8 ctrlIdx, uint8 queueIdx, Eth_RxStatusType *rxStatusPtr);
/* @SWS_Eth_00100 */
void Eth_TxConfirmation(uint8 ctrlIdx);
/* @SWS_Eth_00106 */
void Eth_GetVersionInfo(Std_VersionInfoType *versionInfoPtr);
void Eth_MainFunction(void);
#ifdef __cplusplus
}
#endif
#endif /* ETH_H */
