/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Public API of the Net memory pool. The application-generated NetMem.h
 * additionally exports the generated pool-size macros and mempool.h types.
 */
#ifndef NET_MEM_API_H
#define NET_MEM_API_H
/* ================================ [ INCLUDES  ] ============================================== */
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
#include "Std_Types.h"
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
void Net_MemInit(void);
void *Net_MemAlloc(uint32_t size);
void *Net_MemGet(uint32_t *size);
void Net_MemFree(void *buffer);
#ifdef __cplusplus
}
#endif
#endif /* NET_MEM_API_H */
