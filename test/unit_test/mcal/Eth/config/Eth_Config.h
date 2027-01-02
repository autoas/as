/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Hand-written 2-channel test config for general Eth driver unit tests.
 */
#ifndef ETH_CONFIG_H
#define ETH_CONFIG_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint8 State; /* Eth_PrivStateType: UNINIT / DOWN / ACTIVE */
} Eth_CtrlContextType;

typedef struct Eth_CtrlConfig_s {
  uint8 CtrlIdx;                /* hardware controller id passed to Eth_Ac* */
  Eth_CtrlContextType *Context; /* general AUTOSAR private context */
  void *AcContext;              /* opaque test adapter channel id */
  const uint8 *PhysAddr;        /* initial MAC in Flash/const */
  uint8 NumOfRxQueues;
} Eth_CtrlConfigType;

struct Eth_Config_s {
  uint8 NumOfControllers;
  const Eth_CtrlConfigType *CtrlConfigs;
};
/* ================================ [ DECLARES  ] ============================================== */
extern const Eth_ConfigType Eth_Config;
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#ifdef __cplusplus
}
#endif
#endif /* ETH_CONFIG_H */
