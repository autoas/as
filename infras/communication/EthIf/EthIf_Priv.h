/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Ethernet Interface AUTOSAR CP R23-11 (Document ID 417)
 */
#ifndef ETHIF_PRIV_H
#define ETHIF_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "EthIf.h"
#include "EthIf_Cfg.h"
#include "Modules.h"
/* ================================ [ MACROS    ] ============================================== */
/* Define module ID before including Det.h so DET_VALIDATE is active. */
#define DET_THIS_MODULE_ID MODULE_ID_ETHIF
#include "Det.h"
#define AS_LOG_ETHIF 0
#define AS_LOG_ETHIFE 2
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#endif /* ETHIF_PRIV_H */
