/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Socket Adaptor AUTOSAR CP R23-11 (Document ID 416)
 */
#ifndef SCHM_SOAD_H
#define SCHM_SOAD_H
/* ================================ [ INCLUDES  ] ============================================== */
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* The RTE/SchM provides the real exclusive-area hooks on integrated ECUs.
 * On the host simulator and unit tests the macros compile to no-ops. */
#if defined(USE_SCHM_EXCLUSIVE_AREA)
#define SchM_Enter_SoAd_SOAD_DATA() SchM_Enter_SoAd_SOAD_DATA_Impl()
#define SchM_Exit_SoAd_SOAD_DATA() SchM_Exit_SoAd_SOAD_DATA_Impl()
extern void SchM_Enter_SoAd_SOAD_DATA_Impl(void);
extern void SchM_Exit_SoAd_SOAD_DATA_Impl(void);
#else
#define SchM_Enter_SoAd_SOAD_DATA()                                                                \
  do {                                                                                             \
  } while (0)
#define SchM_Exit_SoAd_SOAD_DATA()                                                                 \
  do {                                                                                             \
  } while (0)
#endif
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#ifdef __cplusplus
}
#endif
#endif /* SCHM_SOAD_H */
