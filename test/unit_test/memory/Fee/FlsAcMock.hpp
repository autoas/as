/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 */
#ifndef FLS_AC_MOCK_HPP_H
#define FLS_AC_MOCK_HPP_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Fls.h"
#include "PAL.h"
#include <vector>
/* ================================ [ MACROS    ] ============================================== */

/* ================================ [ TYPES     ] ============================================== */
typedef enum {
  FLS_AC_ERASE,
  FLS_AC_READ,
  FLS_AC_WRITE,
  FLS_AC_COMPARE,
  FLS_AC_BLANK_CHECK,
  FLS_AC_INIT,
  FLS_AC_IS_IDLE,
  FLS_AC_API_NUM
} Fls_AcApiType;

typedef enum {
  FLS_AC_MOCK_CTRL_NONE,
  FLS_AC_MOCK_CTRL_RETURN,
  FLS_AC_MOCK_CTRL_DATA,
} Fls_AcMockCtrlType;

typedef struct {
  Fls_AcApiType api;
  uint32_t address;
  std::vector<uint8_t> data;
  Std_ReturnType ret;
} Fls_AcMockHistoryType;

typedef struct Fls_AcMockCtrlParam_s {
  Fls_AcMockCtrlType mockCtrl;
  std::vector<bool> masks;
  Std_ReturnType ret;
  bool isIdle;
  std::vector<uint8_t> data;
  std::vector<Fls_AcMockHistoryType> history;

  uint32_t called = 0;
  void Reset();
  bool IsCtrl();
  void CtrlEnd(Std_ReturnType ret);

  Fls_AcMockCtrlParam_s() {
    Reset();
  }
} Fls_AcMockCtrlParamType;

typedef Std_ReturnType (*Fls_AcEraseFncType)(Fls_AddressType address, Fls_LengthType length);
typedef Std_ReturnType (*Fls_AcWriteFncType)(Fls_AddressType address, const uint8_t *data,
                                             Fls_LengthType length);
typedef Std_ReturnType (*Fls_AcReadFncType)(Fls_AddressType address, uint8_t *data,
                                            Fls_LengthType length);
typedef Std_ReturnType (*Fls_AcCompareFncType)(Fls_AddressType address, uint8_t *data,
                                               Fls_LengthType length);
typedef Std_ReturnType (*Fls_AcBlankCheckFncType)(Fls_AddressType address, Fls_LengthType length);
typedef void (*Fls_AcInitFncType)(void);
typedef boolean (*Fls_AcIsIdleFncType)(void);
typedef void (*Fls_AcStopFncType)(void);

class MockLibLoader {
public:
  MockLibLoader();
  ~MockLibLoader();

private:
  void *m_dll = nullptr;
};
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
Fls_AcMockCtrlParamType &FlsAc_GetMockCtrlParam(Fls_AcApiType api);

void FlsAc_Memset(Fls_AddressType address, uint8_t value, Fls_LengthType length);
void FlsAc_MemWrite(Fls_AddressType address, uint8_t *data, Fls_LengthType length);
void FlsAc_MemRead(Fls_AddressType address, uint8_t *data, Fls_LengthType length);
void Fls_AcMockReset(void);

#endif /* FLS_AC_MOCK_HPP_H */