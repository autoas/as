/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Driver AUTOSAR CP R23-11 (Document ID 430)
 */
#ifndef ETH_PRIV_H
#define ETH_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth.h"
#include "Eth_Config.h"
#include "Modules.h"
/* ================================ [ MACROS    ] ============================================== */
/* Define module ID before including Det.h so DET_VALIDATE is active. */
#define DET_THIS_MODULE_ID MODULE_ID_ETH
#include "Det.h"
#define AS_LOG_ETH 0
#define AS_LOG_ETHE 2
/* ================================ [ TYPES     ] ============================================== */
/* Private internal state: AUTOSAR Eth_ModeType has no UNINIT value (SWS_Eth_91011), so map
 * UNINIT -> ETH_E_UNINIT at the API boundary without storing a separate Initialized flag. */
typedef enum {
  ETH_PRIV_UNINIT = 0x00,
  ETH_PRIV_DOWN = 0x01,
  ETH_PRIV_ACTIVE = 0x02,
} Eth_PrivStateType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#endif /* ETH_PRIV_H */
