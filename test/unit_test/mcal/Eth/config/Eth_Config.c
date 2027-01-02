/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Hand-written 2-channel test config for general Eth driver unit tests.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth_Config.h"
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static const uint8 ethPhysAddr0[ETH_MAC_ADDR_LENGTH] = {0xDEu, 0xADu, 0xBEu, 0xEFu, 0xFEu, 0xEDu};
static const uint8 ethPhysAddr1[ETH_MAC_ADDR_LENGTH] = {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x11u};
static Eth_CtrlContextType ethContext0;
static Eth_CtrlContextType ethContext1;
static const Eth_CtrlConfigType ethCtrlConfigs[] = {
  {0u, &ethContext0, (void *)0u, ethPhysAddr0, 1u},
  {1u, &ethContext1, (void *)1u, ethPhysAddr1, 2u},
};
const Eth_ConfigType Eth_Config = {2u, ethCtrlConfigs};
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
