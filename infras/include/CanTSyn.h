/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2023 Parai Wang <parai@foxmail.com>
 *
 * ref: https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TimeSyncOverCAN.pdf
 */
#ifndef CANTSYN_H
#define CANTSYN_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Types.h"
/* ================================ [ MACROS    ] ============================================== */
#define CANTSYN_TX_OFF ((CanTSyn_TransmissionModeType)0x00)
#define CANTSYN_TX_ON ((CanTSyn_TransmissionModeType)0x01)

/* @SWS_CanTSyn_00089 */
#define CANTSYN_E_INVALID_PDUID 0x01
#define CANTSYN_E_UNINIT 0x02
#define CANTSYN_E_NULL_POINTER 0x03
#define CANTSYN_E_INIT_FAILED 0x04
#define CANTSYN_E_PARAM 0x05
#define CANTSYN_E_INV_CTRL_IDX 0x06

/* @SWS_CanTSyn_91001 */
#define CANTSYN_E_FRESHNESSFAILURE 0x01
/* ================================ [ TYPES     ] ============================================== */
typedef struct CanTSyn_Config_s CanTSyn_ConfigType;

/* @SWS_CanTSyn_00092 */
typedef uint8_t CanTSyn_TransmissionModeType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_CanTSyn_00093 */
void CanTSyn_Init(const CanTSyn_ConfigType *configPtr);

/* @SWS_CanTSyn_00094 */
void CanTSyn_GetVersionInfo(Std_VersionInfoType *versionInfo);

/* @SWS_CanTSyn_00095 */
void CanTSyn_SetTransmissionMode(uint8_t ctrlIdx, CanTSyn_TransmissionModeType mode);

/* @SWS_CanTSyn_00096 */
void CanTSyn_RxIndication(PduIdType rxPduId, const PduInfoType *pduInfoPtr);

/* @SWS_CanTSyn_00099 */
void CanTSyn_TxConfirmation(PduIdType txPduId, Std_ReturnType result);

/* @SWS_CanTSyn_00102 */
void CanTSyn_MainFunction(void);
#endif /* CANTSYN_H */
