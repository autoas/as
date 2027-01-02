/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617)
 */
#ifndef SCHM_TCPIP_H
#define SCHM_TCPIP_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Critical.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* By default the TCPIP_DATA exclusive area maps to Std_Critical (interrupt
 * mask on MCU, recursive mutex on host simulator/unit tests), so TcpIp/TcpIpV2
 * shared data is protected even without an RTE/SchM. Define
 * USE_SCHM_EXCLUSIVE_AREA and provide *_Impl() hooks (e.g. an OS mutex) on
 * integrated ECUs to override the protection mechanism. */
#if defined(USE_SCHM_EXCLUSIVE_AREA)
#define SchM_Enter_TcpIp_TCPIP_DATA() SchM_Enter_TcpIp_TCPIP_DATA_Impl()
#define SchM_Exit_TcpIp_TCPIP_DATA() SchM_Exit_TcpIp_TCPIP_DATA_Impl()
extern void SchM_Enter_TcpIp_TCPIP_DATA_Impl(void);
extern void SchM_Exit_TcpIp_TCPIP_DATA_Impl(void);
#else
#define SchM_Enter_TcpIp_TCPIP_DATA() EnterCritical()
#define SchM_Exit_TcpIp_TCPIP_DATA() ExitCritical()
#endif
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#ifdef __cplusplus
}
#endif
#endif /* SCHM_TCPIP_H */
