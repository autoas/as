/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "FlsAcMock.hpp"
#include <cstring>
#include <cassert>
#include "Std_Debug.h"
/* ================================ [ MACROS    ] ============================================== */
#define LOAD_SYMBOL(func_ptr, dll, symbol)                                                         \
  func_ptr = (decltype(func_ptr))PAL_DlSym(dll, symbol);                                           \
  if (func_ptr == nullptr) {                                                                       \
    printf("Error: Failed to get %s symbol\n", symbol);                                            \
  }

#define AS_LOG_FLSMK 0
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static Fls_AcMockCtrlParamType s_MockCtrlParam[FLS_AC_API_NUM];
/* ================================ [ LOCALS    ] ============================================== */
static Fls_AcEraseFncType s_FlsAcEraseFnc = nullptr;
static Fls_AcWriteFncType s_FlsAcWriteFnc = nullptr;
static Fls_AcReadFncType s_FlsAcReadFnc = nullptr;
static Fls_AcCompareFncType s_FlsAcCompareFnc = nullptr;
static Fls_AcBlankCheckFncType s_FlsAcBlankCheckFnc = nullptr;
static Fls_AcInitFncType s_FlsAcInitFnc = nullptr;
static Fls_AcIsIdleFncType s_FlsAcIsIdleFnc = nullptr;
static Fls_AcStopFncType s_FlsAcStopFnc = nullptr;
static uint8_t *s_FlsAcMirror = nullptr;
static MockLibLoader s_MockLibLoader;
/* ================================ [ FUNCTIONS ] ============================================== */
MockLibLoader::MockLibLoader() {
  m_dll = PAL_DlOpen("FlsAcRam.dll");
  if (m_dll == nullptr) {
    printf("Error: Failed to open FlsAcRam.dll\n");
  } else {
    LOAD_SYMBOL(s_FlsAcEraseFnc, m_dll, "Fls_AcErase");
    LOAD_SYMBOL(s_FlsAcWriteFnc, m_dll, "Fls_AcWrite");
    LOAD_SYMBOL(s_FlsAcReadFnc, m_dll, "Fls_AcRead");
    LOAD_SYMBOL(s_FlsAcCompareFnc, m_dll, "Fls_AcCompare");
    LOAD_SYMBOL(s_FlsAcBlankCheckFnc, m_dll, "Fls_AcBlankCheck");
    LOAD_SYMBOL(s_FlsAcInitFnc, m_dll, "Fls_AcInit");
    LOAD_SYMBOL(s_FlsAcIsIdleFnc, m_dll, "Fls_AcIsIdle");
    LOAD_SYMBOL(s_FlsAcStopFnc, m_dll, "FlsAc_Stop");
    s_FlsAcMirror = (uint8_t *)PAL_DlSym(m_dll, "g_FlsAcMirror");
    if (s_FlsAcMirror == nullptr) {
      printf("Error: Failed to get s_FlsAcMirror symbol\n");
    }
  }
}

MockLibLoader::~MockLibLoader() {
  if (s_FlsAcStopFnc != nullptr) {
    s_FlsAcStopFnc();
  }
  PAL_DlClose(m_dll);
}

void Fls_AcMockCtrlParamType::Reset() {
  mockCtrl = FLS_AC_MOCK_CTRL_NONE;
  called = 0;
  masks.clear();
  data.clear();
  history.clear();
  ret = E_OK;
  isIdle = true;
}

bool Fls_AcMockCtrlParamType::IsCtrl() {

  bool bCtrl = false;
  if (mockCtrl != FLS_AC_MOCK_CTRL_NONE) {
    if (0u == masks.size()) {
      bCtrl = true;
    } else if (called < masks.size()) {
      bCtrl = masks[called];
    } else {
      bCtrl = false;
    }
  }

  return bCtrl;
}

void Fls_AcMockCtrlParamType::CtrlEnd(Std_ReturnType ret) {
  if (E_FLS_PENDING != ret) {
    called++;
  }
}

Fls_AcMockCtrlParamType &FlsAc_GetMockCtrlParam(Fls_AcApiType api) {
  return s_MockCtrlParam[api];
}

Std_ReturnType Fls_AcErase(Fls_AddressType address, Fls_LengthType length) {
  Std_ReturnType ret = E_OK;
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_ERASE);
  bool bCtrl = ctrlParam.IsCtrl();

  if (bCtrl) {
    if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_RETURN) {
      ret = ctrlParam.ret;
      ASLOG(FLSMK, ("Erase: ret = %d\n", ret));
      Fls_AcMockHistoryType history = {FLS_AC_ERASE, address, {}, ret};
      ctrlParam.history.push_back(history);
    } else if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_DATA) {
      if (s_FlsAcWriteFnc != nullptr) {
        ret = s_FlsAcWriteFnc(address, ctrlParam.data.data(), ctrlParam.data.size());
        if (E_FLS_PENDING != ret) {
          Fls_AcMockHistoryType history = {FLS_AC_ERASE, address, ctrlParam.data, ret};
          ctrlParam.history.push_back(history);
        }
      } else {
        assert(false);
      }
    }
  } else {
    if (s_FlsAcEraseFnc != nullptr) {
      ret = s_FlsAcEraseFnc(address, length);
      if (E_FLS_PENDING != ret) {
        Fls_AcMockHistoryType history = {FLS_AC_ERASE, address, {}, ret};
        ctrlParam.history.push_back(history);
      }
    } else {
      ret = E_NOT_OK;
    }
  }

  ctrlParam.CtrlEnd(ret);
  return ret;
}

Std_ReturnType Fls_AcWrite(Fls_AddressType address, const uint8_t *data, Fls_LengthType length) {
  Std_ReturnType ret = E_OK;
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_WRITE);
  bool bCtrl = ctrlParam.IsCtrl();

  if (bCtrl) {
    if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_RETURN) {
      ret = ctrlParam.ret;
      ASLOG(FLSMK, ("Write: ret = %d\n", ret));
      Fls_AcMockHistoryType history = {FLS_AC_WRITE, address, {}, ret};
      ctrlParam.history.push_back(history);
    } else if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_DATA) {
      if (s_FlsAcWriteFnc != nullptr) {
        assert(ctrlParam.data.size() >= length);
        ret = s_FlsAcWriteFnc(address, ctrlParam.data.data(), length);
        if (E_FLS_PENDING != ret) {
          std::vector<uint8_t> writeData(ctrlParam.data.data(), ctrlParam.data.data() + length);
          ctrlParam.data.erase(ctrlParam.data.begin(), ctrlParam.data.begin() + length);
          Fls_AcMockHistoryType history = {FLS_AC_WRITE, address, writeData, ret};
          ctrlParam.history.push_back(history);
          ASHEXDUMP(FLSMK, ("Write Mock Data:"), writeData.data(), length);
        }
      } else {
        assert(false);
      }
    }
  } else {
    if (s_FlsAcWriteFnc != nullptr) {
      ret = s_FlsAcWriteFnc(address, data, length);
      if (E_FLS_PENDING != ret) {
        std::vector<uint8_t> writeData(data, data + length);
        Fls_AcMockHistoryType history = {FLS_AC_WRITE, address, writeData, ret};
        ctrlParam.history.push_back(history);
        ASHEXDUMP(FLSMK, ("Write:"), data, length);
      }
    } else {
      ret = E_NOT_OK;
    }
  }

  ctrlParam.CtrlEnd(ret);
  return ret;
}

Std_ReturnType Fls_AcRead(Fls_AddressType address, uint8_t *data, Fls_LengthType length) {
  Std_ReturnType ret = E_OK;
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_READ);
  bool bCtrl = ctrlParam.IsCtrl();

  if (bCtrl) {
    if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_RETURN) {
      ret = ctrlParam.ret;
      ASLOG(FLSMK, ("Read: ret = %d\n", ret));
      Fls_AcMockHistoryType history = {FLS_AC_READ, address, {}, ret};
      ctrlParam.history.push_back(history);
    } else if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_DATA) {
      if (data != nullptr) {
        Fls_LengthType copyLength = std::min(length, (Fls_LengthType)ctrlParam.data.size());
        std::vector<uint8_t> readData(ctrlParam.data.data(), ctrlParam.data.data() + copyLength);
        memcpy(data, readData.data(), copyLength);
        ctrlParam.data.erase(ctrlParam.data.begin(), ctrlParam.data.begin() + copyLength);
        ret = E_OK;
        Fls_AcMockHistoryType history = {FLS_AC_READ, address, readData, ret};
        ctrlParam.history.push_back(history);
      } else {
        ret = E_NOT_OK;
      }
    }
  } else {
    if (s_FlsAcReadFnc != nullptr) {
      ret = s_FlsAcReadFnc(address, data, length);
      if (E_FLS_PENDING != ret) {
        Fls_AcMockHistoryType history = {FLS_AC_READ, address, {}, ret};
        ctrlParam.history.push_back(history);
      }
    } else {
      ret = E_NOT_OK;
    }
  }

  ctrlParam.CtrlEnd(ret);
  return ret;
}

Std_ReturnType Fls_AcCompare(Fls_AddressType address, uint8_t *data, Fls_LengthType length) {
  Std_ReturnType ret = E_OK;
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_COMPARE);
  bool bCtrl = ctrlParam.IsCtrl();

  if (bCtrl) {
    if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_RETURN) {
      ret = ctrlParam.ret;
      Fls_AcMockHistoryType history = {FLS_AC_COMPARE, address, {}, ret};
      ctrlParam.history.push_back(history);
    }
  } else {
    if (s_FlsAcCompareFnc != nullptr) {
      ret = s_FlsAcCompareFnc(address, data, length);
      if (E_FLS_PENDING != ret) {
        std::vector<uint8_t> compareData(data, data + length);
        Fls_AcMockHistoryType history = {FLS_AC_COMPARE, address, compareData, ret};
        ctrlParam.history.push_back(history);
      }
    } else {
      ret = E_NOT_OK;
    }
  }

  ctrlParam.CtrlEnd(ret);
  return ret;
}

Std_ReturnType Fls_AcBlankCheck(Fls_AddressType address, Fls_LengthType length) {
  Std_ReturnType ret = E_OK;
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_BLANK_CHECK);
  bool bCtrl = ctrlParam.IsCtrl();

  if (bCtrl) {
    if (ctrlParam.mockCtrl == FLS_AC_MOCK_CTRL_RETURN) {
      ret = ctrlParam.ret;
      Fls_AcMockHistoryType history = {FLS_AC_BLANK_CHECK, address, {}, ret};
      ctrlParam.history.push_back(history);
    }
  } else {
    if (s_FlsAcBlankCheckFnc != nullptr) {
      ret = s_FlsAcBlankCheckFnc(address, length);
      if (E_FLS_PENDING != ret) {
        Fls_AcMockHistoryType history = {FLS_AC_BLANK_CHECK, address, {}, ret};
        ctrlParam.history.push_back(history);
      }
    } else {
      ret = E_NOT_OK;
    }
  }

  ctrlParam.CtrlEnd(ret);
  return ret;
}

void Fls_AcInit(void) {
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_INIT);
  bool bCtrl = ctrlParam.IsCtrl();

  if (!bCtrl) {
    if (s_FlsAcInitFnc != nullptr) {
      s_FlsAcInitFnc();
    }
  }

  ctrlParam.CtrlEnd(E_OK);
}

boolean Fls_AcIsIdle(void) {
  boolean ret = TRUE;
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_IS_IDLE);
  bool bCtrl = ctrlParam.IsCtrl();

  if (bCtrl) {
    ret = ctrlParam.isIdle;
  } else {
    if (s_FlsAcIsIdleFnc != nullptr) {
      ret = s_FlsAcIsIdleFnc();
    }
  }

  ctrlParam.CtrlEnd(E_OK);
  return ret;
}

void FlsAc_Memset(Fls_AddressType address, uint8_t value, Fls_LengthType length) {
  if (s_FlsAcMirror != nullptr) {
    memset(&s_FlsAcMirror[address], value, length);
  }
}

void FlsAc_MemWrite(Fls_AddressType address, uint8_t *data, Fls_LengthType length) {
  if (s_FlsAcMirror != nullptr && data != nullptr) {
    memcpy(&s_FlsAcMirror[address], data, length);
  }
}

void FlsAc_MemRead(Fls_AddressType address, uint8_t *data, Fls_LengthType length) {
  if (s_FlsAcMirror != nullptr && data != nullptr) {
    memcpy(data, &s_FlsAcMirror[address], length);
  }
}

void Fls_AcMockReset(void) {
  for (int i = 0; i < FLS_AC_API_NUM; i++) {
    FlsAc_GetMockCtrlParam(static_cast<Fls_AcApiType>(i)).Reset();
  }
  if (s_FlsAcMirror != nullptr) {
     memset(s_FlsAcMirror, 0xFF, 1024 * 1024);
  }
}
