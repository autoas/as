/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Module XCP AUTOSAR CP R23-11
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Xcp.h"
#include "Xcp_Priv.h"
#include "Std_Debug.h"
#include <string.h>
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_XCP 0

/* Use the same address mapping method as FEE_ADDRESS() in
 * infras/memory/Fee/Fee.c: on a 64-bit host (linux/_WIN32) a 32-bit MTA
 * address cannot be cast to a pointer, so map it onto g_FlsAcMirror, the
 * simulated memory that is provided by the simulator platform
 * (app/platform/simulator/src/FlsAc.cpp) or by the unit test
 * (test/unit_test/communication/Xcp/gtest_Xcp.cpp). On the target the MTA
 * address is the real memory address. */
#if defined(_WIN32) || defined(linux)
#define XCP_MTA_ADDRESS(v) ((void *)(&g_FlsAcMirror[(v)]))
#else
#define XCP_MTA_ADDRESS(v) ((void *)(v))
#endif
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
#if defined(_WIN32) || defined(linux)
/* defined by FlsAc.cpp for simulator applications and by gtest_Xcp.cpp for
 * the Xcp unit test; Fls.h declares the same symbol for C/C++ host builds. */
extern uint8_t g_FlsAcMirror[];
#endif
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
Std_ReturnType Xcp_MtaRead(uint8_t extension, uint32_t address, uint8_t *data, Xcp_MsgLenType len,
                           Xcp_NegativeResponseCodeType *nrc) {
  Std_ReturnType ret = E_OK;

  ASLOG(XCP, ("MTA Read(%d, %x, %d)\n", extension, (unsigned int)address, len));
  switch (extension) {
  case XCP_MTA_EXT_MEMORY:
  case XCP_MTA_EXT_FLASH:
    memcpy(data, XCP_MTA_ADDRESS(address), len);
    break;
  default:
    ret = E_NOT_OK;
    *nrc = XCP_E_OUT_OF_RANGE;
    break;
  }
  return ret;
}

Std_ReturnType Xcp_MtaWrite(uint8_t extension, uint32_t address, uint8_t *data, Xcp_MsgLenType len,
                            Xcp_NegativeResponseCodeType *nrc) {
  Std_ReturnType ret = E_OK;

  ASLOG(XCP, ("MTA Write(%d, %x, %d)\n", extension, (unsigned int)address, len));
  switch (extension) {
  case XCP_MTA_EXT_MEMORY:
    memcpy(XCP_MTA_ADDRESS(address), data, len);
    break;
  default:
    ret = E_NOT_OK;
    *nrc = XCP_E_OUT_OF_RANGE;
    break;
  }
  return ret;
}
