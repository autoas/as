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
/* on the host (linux/_WIN32) builds, the MTA memory access is skipped by
 * default: a host application normally has no valid target addresses. The
 * unit test (gtest_Xcp) defines XCP_MTA_HOST_ACCESS to enable the memory
 * access below so that UPLOAD/DOWNLOAD and the extension validation branches
 * become reachable. On a 64-bit host a 32-bit MTA address cannot be cast to a
 * pointer safely, so the host build maps the address onto a simulated memory
 * buffer (the test reads/writes it through Xcp_MtaGetHostMem()). */
#if defined(linux) || defined(_WIN32)
#if !defined(XCP_MTA_HOST_ACCESS)
#define XCP_MTA_SKIP_ACCESS
#endif
#endif

#ifdef XCP_MTA_HOST_ACCESS
#define XCP_MTA_HOST_MEM_SIZE 0x10000u
#endif
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
#ifdef XCP_MTA_HOST_ACCESS
static uint8_t Xcp_MtaHostMem[XCP_MTA_HOST_MEM_SIZE];
#endif
/* ================================ [ LOCALS    ] ============================================== */
#ifdef XCP_MTA_HOST_ACCESS
static uint8_t *Xcp_MtaHostPtr(uint32_t address) {
  return &Xcp_MtaHostMem[address & (XCP_MTA_HOST_MEM_SIZE - 1u)];
}
#endif
/* ================================ [ FUNCTIONS ] ============================================== */
#ifdef XCP_MTA_HOST_ACCESS
uint8_t *Xcp_MtaGetHostMem(uint32_t address) {
  return Xcp_MtaHostPtr(address);
}
#endif

Std_ReturnType Xcp_MtaRead(uint8_t extension, uint32_t address, uint8_t *data, Xcp_MsgLenType len,
                           Xcp_NegativeResponseCodeType *nrc) {
  Std_ReturnType ret = E_OK;

  ASLOG(XCP, ("MTA Read(%d, %x, %d)\n", extension, (unsigned int)address, len));
#ifndef XCP_MTA_SKIP_ACCESS
  switch (extension) {
  case XCP_MTA_EXT_MEMORY:
  case XCP_MTA_EXT_FLASH:
#ifdef XCP_MTA_HOST_ACCESS
    memcpy(data, Xcp_MtaHostPtr(address), len);
#else
    memcpy(data, (void *)address, len);
#endif
    break;
  default:
    ret = E_NOT_OK;
    *nrc = XCP_E_OUT_OF_RANGE;
    break;
  }
#endif
  return ret;
}

Std_ReturnType Xcp_MtaWrite(uint8_t extension, uint32_t address, uint8_t *data, Xcp_MsgLenType len,
                            Xcp_NegativeResponseCodeType *nrc) {
  Std_ReturnType ret = E_OK;

  ASLOG(XCP, ("MTA Write(%d, %x, %d)\n", extension, (unsigned int)address, len));
#ifndef XCP_MTA_SKIP_ACCESS
  switch (extension) {
  case XCP_MTA_EXT_MEMORY:
#ifdef XCP_MTA_HOST_ACCESS
    memcpy(Xcp_MtaHostPtr(address), data, len);
#else
    memcpy((void *)address, data, len);
#endif
    break;
  default:
    ret = E_NOT_OK;
    *nrc = XCP_E_OUT_OF_RANGE;
    break;
  }
#endif
  return ret;
}
