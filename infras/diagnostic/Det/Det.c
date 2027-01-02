/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2024 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Default Error Tracer AUTOSAR CP R21-11
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Types.h"
#include "Std_Debug.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_DET 3
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
Std_ReturnType Det_ReportError(uint16_t moduleId, uint8_t instanceId, uint8_t apiId,
                               uint8_t errorId) {
  ASLOG(DET, ("Module %" PRIu16 " Instance %02" PRIx8 "h Api %02" PRIx8 "h Error %02" PRIx8 "h\n",
              moduleId, instanceId, apiId, errorId));
  return E_OK;
}

/* @SWS_Det_01001 */
Std_ReturnType Det_ReportRuntimeError(uint16_t moduleId, uint8_t instanceId, uint8_t apiId,
                                      uint8_t errorId) {
  ASLOG(DET, ("Module %" PRIu16 " Instance %02" PRIx8 "h Api %02" PRIx8 "h RuntimeError %02" PRIx8 "h\n",
              moduleId, instanceId, apiId, errorId));
  return E_OK;
}

/* @SWS_Det_01003 */
Std_ReturnType Det_ReportTransientFault(uint16_t moduleId, uint8_t instanceId, uint8_t faultId) {
  ASLOG(DET, ("Module %" PRIu16 " Instance %02" PRIx8 "h Fault %02" PRIx8 "h\n", moduleId,
              instanceId, faultId));
  return E_OK;
}
