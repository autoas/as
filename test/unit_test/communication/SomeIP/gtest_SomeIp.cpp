/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021-2026 Parai Wang <parai@foxmail.com>
 *
 * GTest harness for SOME/IP C proxy/skeleton template verification.
 *
 * Architecture:
 *   - The SomeIpTestServer runs as a background subprocess.
 *   - The client logic is embedded directly in this gtest app:
 *     * A background thread runs the SOME/IP main function loop (10 ms).
 *     * Each TEST_F calls the proxy API and waits for the callback result
 *       via as::MessageQueue (condition-variable backed).
 *     * Callbacks push typed result structs into per-method queues.
 *     * gtest ASSERT/EXPECT validates every individual field.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstring>
#include <thread>
#include <atomic>
#include <memory>

#include "MessageQueue.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/types.h>
#include <signal.h>
#endif

/* C SOME/IP stack headers */
#include "TcpIp.h"
#include "SoAd.h"
#include "Sd.h"
#include "SomeIp.h"
#include "SomeIpXf.h"
#include "E2E.h"
#ifdef USE_TCPIPV2
#include "Eth.h"
#include "Eth_Config.h"
#include "EthIf.h"
#include "EthIf_Cfg.h"
#include "TcpIpV2_Cfg.h"
#include "SoAd_Cfg.h"
#endif

#include "Sd_Cfg.h"
#include "TestServiceProxy.h"
#include "TcpServiceProxy.h"
#include "SomeIp_Cfg.h"
#include "SomeIpXf_Cfg.h"

#include "Std_Timer.h"

/* ================================ [ MACROS    ] ============================================== */
#ifndef TEST_BIN_DIR
#define TEST_BIN_DIR "build/nt/GCC"
#endif
#define MQ_TIMEOUT_MS 5000
#define AVAIL_TIMEOUT_MS 15000
#define TEST_LOOP 5
/* ================================ [ TYPES     ] ============================================== */
/* ---- Result structs for each callback ---- */
struct AddResult {
  Std_ReturnType ercd;
  uint32_t value;
};
struct GetVersionResult {
  Std_ReturnType ercd;
  uint32_t value;
};
struct NotifyBusyResult {
  Std_ReturnType ercd;
  uint32_t value;
};
struct EchoResult {
  Std_ReturnType ercd;
  Blob_Type blob;
};
struct ProcessMetricResult {
  Std_ReturnType ercd;
  uint8_t value;
};
struct SwapMultiTypeResult {
  Std_ReturnType ercd;
  MultiType_Type mt;
};
struct ForwardPacketResult {
  Std_ReturnType ercd;
  Packet_Type pkt;
};
struct ProcessOptionalResult {
  Std_ReturnType ercd;
  OptionalStruct_Type opt;
};
struct ProcessPointListResult {
  Std_ReturnType ercd;
  PointList_Type pl;
};
struct ProcessPointListVarResult {
  Std_ReturnType ercd;
  PointListVar_Type plv;
};
struct ProcessOptionalAllResult {
  Std_ReturnType ercd;
  OptionalAll_Type oa;
};
struct ProcessVariableArraysResult {
  Std_ReturnType ercd;
  VariableArrays_Type va;
};
struct ProcessComplexResult {
  Std_ReturnType ercd;
  ComplexStruct_Type cs;
};
/* Lightweight result for BigData (struct is ~1M, only validate key fields) */
struct ProcessBigDataResult {
  Std_ReturnType ercd;
  uint8_t smallArrLen;
  uint16_t midArrLen;
  uint32_t bigArrLen;
  /* full smallArr content (max 200 bytes) for thorough uint8 branch validation */
  uint8_t smallArr[200];
  /* sample positions for midArr (uint16 branch) and bigArr (uint32 branch) */
  uint8_t midArrFirst, midArrQ1, midArrMid, midArrQ3, midArrLast;
  uint8_t bigArrFirst, bigArrQ1, bigArrMid, bigArrQ3, bigArrLast;
};
/* Result for large SOME/IP-TP over TCP (up to 8192 bytes, full payload checked) */
struct TcpBigDataResult {
  Std_ReturnType ercd;
  uint32_t dataLen;
  uint8_t data[8192];
};
/* Lightweight result for TaggedBigData (struct is ~67K, validate key fields) */
struct ProcessTaggedBigDataResult {
  Std_ReturnType ercd;
  uint32_t base;
  boolean has_optMidArr;
  boolean has_optBigArr;
  uint16_t optMidArrLen;
  uint32_t optBigArrLen;
  uint8_t optMidArr[100];
  uint8_t optBigArr[100];
};
struct ProcessWrongVersionResult {
  Std_ReturnType ercd;
  boolean has_arr;
  uint8_t arr[4];
  uint8_t arrLen;
};
struct GetShortResult {
  Std_ReturnType ercd;
  uint16_t value;
};
struct GetLongLongResult {
  Std_ReturnType ercd;
  uint64_t value;
};
struct GetCounterResult {
  Std_ReturnType ercd;
  uint32_t value;
};
struct SetModeResult {
  Std_ReturnType ercd;
};
struct GetConfigResult {
  Std_ReturnType ercd;
  uint32_t value;
};
struct SetConfigResult {
  Std_ReturnType ercd;
};
struct GetStatusResult {
  Std_ReturnType ercd;
  MultiType_Type field;
};
struct SetStatusResult {
  Std_ReturnType ercd;
};
struct TickEvent {
  uint32_t value;
};
struct DataNotifyEvent {
  uint16_t dataLen;
};
struct MetricNotifyEvent {
  uint8_t id;
  uint64_t value;
};
struct AvailEvent {
  bool available;
};
struct SubAckEvent {
  bool subscribed;
};
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ---- MessageQueues for synchronization ---- */
static std::shared_ptr<as::MessageQueue<AddResult>> g_AddQ;
static std::shared_ptr<as::MessageQueue<GetVersionResult>> g_GetVersionQ;
static std::shared_ptr<as::MessageQueue<NotifyBusyResult>> g_NotifyBusyQ;
static std::shared_ptr<as::MessageQueue<EchoResult>> g_EchoQ;
static std::shared_ptr<as::MessageQueue<ProcessMetricResult>> g_ProcessMetricQ;
static std::shared_ptr<as::MessageQueue<SwapMultiTypeResult>> g_SwapMultiTypeQ;
static std::shared_ptr<as::MessageQueue<ForwardPacketResult>> g_ForwardPacketQ;
static std::shared_ptr<as::MessageQueue<ProcessOptionalResult>> g_ProcessOptionalQ;
static std::shared_ptr<as::MessageQueue<ProcessPointListResult>> g_ProcessPointListQ;
static std::shared_ptr<as::MessageQueue<ProcessPointListVarResult>> g_ProcessPointListVarQ;
static std::shared_ptr<as::MessageQueue<ProcessOptionalAllResult>> g_ProcessOptionalAllQ;
static std::shared_ptr<as::MessageQueue<ProcessVariableArraysResult>> g_ProcessVariableArraysQ;
static std::shared_ptr<as::MessageQueue<ProcessComplexResult>> g_ProcessComplexQ;
static std::shared_ptr<as::MessageQueue<ProcessBigDataResult>> g_ProcessBigDataQ;
static std::shared_ptr<as::MessageQueue<ProcessTaggedBigDataResult>> g_ProcessTaggedBigDataQ;
static std::shared_ptr<as::MessageQueue<ProcessWrongVersionResult>> g_ProcessWrongVersionQ;
static std::shared_ptr<as::MessageQueue<GetShortResult>> g_GetShortQ;
static std::shared_ptr<as::MessageQueue<GetLongLongResult>> g_GetLongLongQ;
static std::shared_ptr<as::MessageQueue<GetCounterResult>> g_GetCounterQ;
static std::shared_ptr<as::MessageQueue<SetModeResult>> g_SetModeQ;
static std::shared_ptr<as::MessageQueue<GetConfigResult>> g_GetConfigQ;
static std::shared_ptr<as::MessageQueue<SetConfigResult>> g_SetConfigQ;
static std::shared_ptr<as::MessageQueue<GetStatusResult>> g_GetStatusQ;
static std::shared_ptr<as::MessageQueue<SetStatusResult>> g_SetStatusQ;
static std::shared_ptr<as::MessageQueue<TickEvent>> g_TickQ;
static std::shared_ptr<as::MessageQueue<DataNotifyEvent>> g_DataNotifyQ;
static std::shared_ptr<as::MessageQueue<MetricNotifyEvent>> g_MetricNotifyQ;
static std::shared_ptr<as::MessageQueue<AvailEvent>> g_AvailQ;
static std::shared_ptr<as::MessageQueue<AvailEvent>> g_TcpAvailQ;
static std::shared_ptr<as::MessageQueue<TcpBigDataResult>> g_TcpBigDataQ;
static std::shared_ptr<as::MessageQueue<SubAckEvent>> g_TickSubQ;
static std::shared_ptr<as::MessageQueue<SubAckEvent>> g_DataSubQ;
static std::shared_ptr<as::MessageQueue<SubAckEvent>> g_MetricSubQ;
static std::shared_ptr<as::MessageQueue<SubAckEvent>> g_BigSubQ;

/* ---- Background main-function thread ---- */
static std::atomic<bool> g_Running(false);
static std::thread g_MainThread;

/* ---- Server subprocess handle ---- */
#ifdef _WIN32
static HANDLE g_ServerProcess = NULL;
#else
static pid_t g_ServerPid = -1;
#endif

static bool g_SetUpDone = false;
/* ================================ [ LOCALS    ] ============================================== */
/* ---- Server process management ---- */
static std::string GetExePath(const char *appDir, const char *exeName) {
  std::string path = std::string(TEST_BIN_DIR) + "/" + appDir + "/" + exeName;
#ifdef _WIN32
  path += ".exe";
  for (auto &c : path) {
    if (c == '/')
      c = '\\';
  }
#endif
  return path;
}

static void SetupEnvironment(void) {
  const char *localIp = getenv("AS_LOCAL_IP");
  if (NULL == localIp) {
    localIp = "127.0.0.1";
  }
#ifdef _WIN32
  /* _putenv_s updates the C runtime environment (getenv), SetEnvironmentVariableA does not */
  _putenv_s("AS_LOCAL_IP", localIp);
#else
  setenv("AS_LOCAL_IP", localIp, 1);
#endif
}

static void StartServer(const std::string &path) {
  SetupEnvironment();
#ifdef USE_TCPIPV2
#ifdef _WIN32
  _putenv_s("V2_ETH_ROLE", "1");
#else
  setenv("V2_ETH_ROLE", "1", 1);
#endif
#endif
#ifdef _WIN32
  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  SECURITY_ATTRIBUTES sa;
  sa.nLength = sizeof(sa);
  sa.lpSecurityDescriptor = NULL;
  sa.bInheritHandle = TRUE;
  HANDLE hFile = CreateFileA("server_out.log", GENERIC_WRITE, FILE_SHARE_READ, &sa,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (hFile != INVALID_HANDLE_VALUE) {
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = hFile;
    si.hStdError = hFile;
  }
  ZeroMemory(&pi, sizeof(pi));
  BOOL ok = CreateProcessA(NULL, (LPSTR)path.c_str(), NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL,
                           NULL, &si, &pi);
  if (ok) {
    g_ServerProcess = pi.hProcess;
    CloseHandle(pi.hThread);
  }
  if (hFile != INVALID_HANDLE_VALUE) {
    CloseHandle(hFile);
  }
#ifdef USE_TCPIPV2
  _putenv_s("V2_ETH_ROLE", "0");
#endif
#else
  std::string cmd = path + " > server_out.log 2>&1 &";
  system(cmd.c_str());
#ifdef USE_TCPIPV2
  unsetenv("V2_ETH_ROLE");
#endif
#endif
}

static void StopServer(void) {
#ifdef _WIN32
  if (g_ServerProcess != NULL) {
    TerminateProcess(g_ServerProcess, 0);
    WaitForSingleObject(g_ServerProcess, 3000);
    CloseHandle(g_ServerProcess);
    g_ServerProcess = NULL;
  }
#else
  if (g_ServerPid > 0) {
    kill(g_ServerPid, SIGTERM);
    g_ServerPid = -1;
  }
#endif
}

/* ---- Background main-function loop ---- */
static void MainFunctionLoop(void) {
  Std_TimerType timer10ms;
  Std_TimerStart(&timer10ms);
  while (g_Running.load()) {
    if (Std_GetTimerElapsedTime(&timer10ms) >= 10000) {
      Std_TimerStart(&timer10ms);
#ifdef USE_TCPIPV2
      EthIf_MainFunctionRx();
      EthIf_MainFunctionTx();
      EthIf_MainFunctionState();
      TcpIpV2_MainFunction();
#else
      TcpIp_MainFunction();
#endif
      SoAd_MainFunction();
      Sd_MainFunction();
      SomeIp_MainFunction();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}
/* ================================ [ FUNCTIONS ] ============================================== */
/* ---- C callback implementations (called by generated proxy code) ---- */
extern "C" {

void SomeIp_TestService_OnAvailability(boolean isAvailable) {
  AvailEvent ev{(isAvailable != FALSE)};
  g_AvailQ->Put(ev);
}

void SomeIp_TcpService_OnAvailability(boolean isAvailable) {
  AvailEvent ev{(isAvailable != FALSE)};
  g_TcpAvailQ->Put(ev);
}

void TcpService_Add_Return(Std_ReturnType ercd, const uint32_t value) {
  AddResult r{ercd, value};
  g_AddQ->Put(r);
}

void TcpService_Echo_Return(Std_ReturnType ercd, const Blob_Type *blob) {
  EchoResult r;
  r.ercd = ercd;
  if (ercd == E_OK && blob) {
    memcpy(&r.blob, blob, sizeof(Blob_Type));
  } else {
    memset(&r.blob, 0, sizeof(Blob_Type));
  }
  g_EchoQ->Put(r);
}

void TcpService_SendLargeTp_Return(Std_ReturnType ercd, const BigData_Type *bd) {
  TcpBigDataResult r;
  memset(&r, 0, sizeof(r));
  r.ercd = ercd;
  if (ercd == E_OK && bd) {
    uint32_t n = bd->bigArrLen;
    if (n > sizeof(r.data)) {
      n = sizeof(r.data);
    }
    r.dataLen = n;
    memcpy(r.data, bd->bigArr, n);
  }
  g_TcpBigDataQ->Put(r);
}

void TestService_SubscribeTickAck(boolean isSubscribe) {
  SubAckEvent ev{(isSubscribe != FALSE)};
  g_TickSubQ->Put(ev);
}

void TestService_SubscribeDataNotifyAck(boolean isSubscribe) {
  SubAckEvent ev{(isSubscribe != FALSE)};
  g_DataSubQ->Put(ev);
}

void TestService_SubscribeMetricNotifyAck(boolean isSubscribe) {
  SubAckEvent ev{(isSubscribe != FALSE)};
  g_MetricSubQ->Put(ev);
}

void TestService_SubscribeBigNotifyAck(boolean isSubscribe) {
  SubAckEvent ev{(isSubscribe != FALSE)};
  g_BigSubQ->Put(ev);
}

void TestService_Tick(const uint32_t sample) {
  TickEvent ev{sample};
  g_TickQ->Put(ev);
}

void TestService_DataNotify(const Blob_Type *sample) {
  DataNotifyEvent ev{static_cast<uint16_t>(sample ? sample->dataLen : 0)};
  g_DataNotifyQ->Put(ev);
}

void TestService_MetricNotify(const Metric_Type *sample) {
  MetricNotifyEvent ev{static_cast<uint8_t>(sample ? sample->id : 0), sample ? sample->value : 0};
  g_MetricNotifyQ->Put(ev);
}

/* BigNotify event payload is only used to drive the server-side TP TX busy path;
 * the busy result is reported through the NotifyBusy method, so the received
 * event itself does not need to be validated. */
void TestService_BigNotify(const BigNotify_Type *sample) {
  (void)sample;
}

void TestService_Add_Return(Std_ReturnType ercd, const uint32_t value) {
  AddResult r{ercd, value};
  g_AddQ->Put(r);
}

void TestService_GetVersion_Return(Std_ReturnType ercd, const uint32_t value) {
  GetVersionResult r{ercd, value};
  g_GetVersionQ->Put(r);
}

void TestService_NotifyBusy_Return(Std_ReturnType ercd, const uint32_t value) {
  NotifyBusyResult r{ercd, value};
  g_NotifyBusyQ->Put(r);
}

void TestService_Echo_Return(Std_ReturnType ercd, const Blob_Type *blob) {
  EchoResult r;
  r.ercd = ercd;
  if (ercd == E_OK && blob) {
    memcpy(&r.blob, blob, sizeof(Blob_Type));
  } else {
    memset(&r.blob, 0, sizeof(Blob_Type));
  }
  g_EchoQ->Put(r);
}

void TestService_ProcessMetric_Return(Std_ReturnType ercd, const uint8_t value) {
  ProcessMetricResult r{ercd, value};
  g_ProcessMetricQ->Put(r);
}

void TestService_SwapMultiType_Return(Std_ReturnType ercd, const MultiType_Type *mt) {
  SwapMultiTypeResult r;
  r.ercd = ercd;
  if (ercd == E_OK && mt) {
    memcpy(&r.mt, mt, sizeof(MultiType_Type));
  } else {
    memset(&r.mt, 0, sizeof(MultiType_Type));
  }
  g_SwapMultiTypeQ->Put(r);
}

void TestService_ForwardPacket_Return(Std_ReturnType ercd, const Packet_Type *pkt) {
  ForwardPacketResult r;
  r.ercd = ercd;
  if (ercd == E_OK && pkt) {
    memcpy(&r.pkt, pkt, sizeof(Packet_Type));
  } else {
    memset(&r.pkt, 0, sizeof(Packet_Type));
  }
  g_ForwardPacketQ->Put(r);
}

void TestService_ProcessOptional_Return(Std_ReturnType ercd, const OptionalStruct_Type *opt) {
  ProcessOptionalResult r;
  r.ercd = ercd;
  if (ercd == E_OK && opt) {
    memcpy(&r.opt, opt, sizeof(OptionalStruct_Type));
  } else {
    memset(&r.opt, 0, sizeof(OptionalStruct_Type));
  }
  g_ProcessOptionalQ->Put(r);
}

void TestService_ProcessPointList_Return(Std_ReturnType ercd, const PointList_Type *pl) {
  ProcessPointListResult r;
  r.ercd = ercd;
  if (ercd == E_OK && pl) {
    memcpy(&r.pl, pl, sizeof(PointList_Type));
  } else {
    memset(&r.pl, 0, sizeof(PointList_Type));
  }
  g_ProcessPointListQ->Put(r);
}

void TestService_ProcessPointListVar_Return(Std_ReturnType ercd, const PointListVar_Type *plv) {
  ProcessPointListVarResult r;
  r.ercd = ercd;
  if (ercd == E_OK && plv) {
    memcpy(&r.plv, plv, sizeof(PointListVar_Type));
  } else {
    memset(&r.plv, 0, sizeof(PointListVar_Type));
  }
  g_ProcessPointListVarQ->Put(r);
}

void TestService_ProcessOptionalAll_Return(Std_ReturnType ercd, const OptionalAll_Type *oa) {
  ProcessOptionalAllResult r;
  r.ercd = ercd;
  if (ercd == E_OK && oa) {
    memcpy(&r.oa, oa, sizeof(OptionalAll_Type));
  } else {
    memset(&r.oa, 0, sizeof(OptionalAll_Type));
  }
  g_ProcessOptionalAllQ->Put(r);
}

void TestService_ProcessVariableArrays_Return(Std_ReturnType ercd, const VariableArrays_Type *va) {
  ProcessVariableArraysResult r;
  r.ercd = ercd;
  if (ercd == E_OK && va) {
    memcpy(&r.va, va, sizeof(VariableArrays_Type));
  } else {
    memset(&r.va, 0, sizeof(VariableArrays_Type));
  }
  g_ProcessVariableArraysQ->Put(r);
}

void TestService_ProcessComplex_Return(Std_ReturnType ercd, const ComplexStruct_Type *cs) {
  ProcessComplexResult r;
  r.ercd = ercd;
  if (ercd == E_OK && cs) {
    memcpy(&r.cs, cs, sizeof(ComplexStruct_Type));
  } else {
    memset(&r.cs, 0, sizeof(ComplexStruct_Type));
  }
  g_ProcessComplexQ->Put(r);
}

void TestService_ProcessBigData_Return(Std_ReturnType ercd, const BigData_Type *bd) {
  ProcessBigDataResult r;
  r.ercd = ercd;
  if (ercd == E_OK && bd) {
    r.smallArrLen = bd->smallArrLen;
    r.midArrLen = bd->midArrLen;
    r.bigArrLen = bd->bigArrLen;
    /* full copy of smallArr (max 200) */
    if (bd->smallArrLen > 0) {
      memcpy(r.smallArr, bd->smallArr, bd->smallArrLen);
    }
    /* sample positions for midArr */
    r.midArrFirst = (bd->midArrLen > 0) ? bd->midArr[0] : 0;
    r.midArrLast = (bd->midArrLen > 0) ? bd->midArr[bd->midArrLen - 1] : 0;
    r.midArrQ1 = (bd->midArrLen > 0) ? bd->midArr[bd->midArrLen / 4] : 0;
    r.midArrMid = (bd->midArrLen > 0) ? bd->midArr[bd->midArrLen / 2] : 0;
    r.midArrQ3 = (bd->midArrLen > 0) ? bd->midArr[bd->midArrLen * 3 / 4] : 0;
    /* sample positions for bigArr */
    r.bigArrFirst = (bd->bigArrLen > 0) ? bd->bigArr[0] : 0;
    r.bigArrLast = (bd->bigArrLen > 0) ? bd->bigArr[bd->bigArrLen - 1] : 0;
    r.bigArrQ1 = (bd->bigArrLen > 0) ? bd->bigArr[bd->bigArrLen / 4] : 0;
    r.bigArrMid = (bd->bigArrLen > 0) ? bd->bigArr[bd->bigArrLen / 2] : 0;
    r.bigArrQ3 = (bd->bigArrLen > 0) ? bd->bigArr[bd->bigArrLen * 3 / 4] : 0;
  } else {
    memset(&r, 0, sizeof(r));
  }
  g_ProcessBigDataQ->Put(r);
}

void TestService_ProcessTaggedBigData_Return(Std_ReturnType ercd, const TaggedBigData_Type *tbd) {
  ProcessTaggedBigDataResult r;
  r.ercd = ercd;
  if (ercd == E_OK && tbd) {
    r.base = tbd->base;
    r.has_optMidArr = tbd->has_optMidArr;
    r.has_optBigArr = tbd->has_optBigArr;
    r.optMidArrLen = tbd->optMidArrLen;
    r.optBigArrLen = tbd->optBigArrLen;
    if (tbd->has_optMidArr && tbd->optMidArrLen <= 100) {
      memcpy(r.optMidArr, tbd->optMidArr, tbd->optMidArrLen);
    }
    if (tbd->has_optBigArr && tbd->optBigArrLen <= 100) {
      memcpy(r.optBigArr, tbd->optBigArr, tbd->optBigArrLen);
    }
  } else {
    memset(&r, 0, sizeof(r));
  }
  g_ProcessTaggedBigDataQ->Put(r);
}

void TestService_ProcessWrongVersion_Return(Std_ReturnType ercd, const WrongVersionBlob_Type *wvb) {
  ProcessWrongVersionResult r;
  r.ercd = ercd;
  if (ercd == E_OK && wvb) {
    r.has_arr = wvb->has_arr;
    r.arrLen = (wvb->arrLen <= 4) ? (uint8_t)wvb->arrLen : 4;
    if (wvb->has_arr) {
      memcpy(r.arr, wvb->arr, r.arrLen);
    }
  } else {
    r.has_arr = FALSE;
    r.arrLen = 0;
    memset(r.arr, 0, sizeof(r.arr));
  }
  g_ProcessWrongVersionQ->Put(r);
}

void TestService_GetShort_Return(Std_ReturnType ercd, const uint16_t value) {
  GetShortResult r{ercd, value};
  g_GetShortQ->Put(r);
}

void TestService_GetLongLong_Return(Std_ReturnType ercd, const uint64_t value) {
  GetLongLongResult r{ercd, value};
  g_GetLongLongQ->Put(r);
}

void TestService_GetCounter_Return(Std_ReturnType ercd, uint32_t field) {
  GetCounterResult r{ercd, field};
  g_GetCounterQ->Put(r);
}

void TestService_SetMode_Return(Std_ReturnType ercd, const uint32_t value) {
  SetModeResult r{ercd};
  g_SetModeQ->Put(r);
}

void TestService_GetConfig_Return(Std_ReturnType ercd, uint32_t field) {
  GetConfigResult r{ercd, field};
  g_GetConfigQ->Put(r);
}

void TestService_SetConfig_Return(Std_ReturnType ercd, const uint32_t value) {
  SetConfigResult r{ercd};
  g_SetConfigQ->Put(r);
}

void TestService_GetStatus_Return(Std_ReturnType ercd, MultiType_Type *field) {
  GetStatusResult r;
  r.ercd = ercd;
  if (ercd == E_OK && field) {
    memcpy(&r.field, field, sizeof(MultiType_Type));
  } else {
    memset(&r.field, 0, sizeof(MultiType_Type));
  }
  g_GetStatusQ->Put(r);
}

void TestService_SetStatus_Return(Std_ReturnType ercd, const MultiType_Type *value) {
  SetStatusResult r{ercd};
  g_SetStatusQ->Put(r);
}

} /* extern "C" */

/* ---- Test fixture ---- */
class SomeIpTest : public ::testing::Test {
protected:
  static void SetUpTestSuite() {
    if (g_SetUpDone)
      return;
    g_SetUpDone = true;

    /* Create all message queues */
    g_AddQ = as::MessageQueue<AddResult>::Add("Add");
    g_GetVersionQ = as::MessageQueue<GetVersionResult>::Add("GetVersion");
    g_NotifyBusyQ = as::MessageQueue<NotifyBusyResult>::Add("NotifyBusy");
    g_EchoQ = as::MessageQueue<EchoResult>::Add("Echo");
    g_ProcessMetricQ = as::MessageQueue<ProcessMetricResult>::Add("ProcessMetric");
    g_SwapMultiTypeQ = as::MessageQueue<SwapMultiTypeResult>::Add("SwapMultiType");
    g_ForwardPacketQ = as::MessageQueue<ForwardPacketResult>::Add("ForwardPacket");
    g_ProcessOptionalQ = as::MessageQueue<ProcessOptionalResult>::Add("ProcessOptional");
    g_ProcessPointListQ = as::MessageQueue<ProcessPointListResult>::Add("ProcessPointList");
    g_ProcessPointListVarQ = as::MessageQueue<ProcessPointListVarResult>::Add("ProcessPointListVar");
    g_ProcessOptionalAllQ = as::MessageQueue<ProcessOptionalAllResult>::Add("ProcessOptionalAll");
    g_ProcessVariableArraysQ = as::MessageQueue<ProcessVariableArraysResult>::Add("ProcessVariableArrays");
    g_ProcessComplexQ = as::MessageQueue<ProcessComplexResult>::Add("ProcessComplex");
    g_ProcessBigDataQ = as::MessageQueue<ProcessBigDataResult>::Add("ProcessBigData");
    g_ProcessTaggedBigDataQ = as::MessageQueue<ProcessTaggedBigDataResult>::Add("ProcessTaggedBigData");
    g_ProcessWrongVersionQ = as::MessageQueue<ProcessWrongVersionResult>::Add("ProcessWrongVersion");
    g_GetShortQ = as::MessageQueue<GetShortResult>::Add("GetShort");
    g_GetLongLongQ = as::MessageQueue<GetLongLongResult>::Add("GetLongLong");
    g_GetCounterQ = as::MessageQueue<GetCounterResult>::Add("GetCounter");
    g_SetModeQ = as::MessageQueue<SetModeResult>::Add("SetMode");
    g_GetConfigQ = as::MessageQueue<GetConfigResult>::Add("GetConfig");
    g_SetConfigQ = as::MessageQueue<SetConfigResult>::Add("SetConfig");
    g_GetStatusQ = as::MessageQueue<GetStatusResult>::Add("GetStatus");
    g_SetStatusQ = as::MessageQueue<SetStatusResult>::Add("SetStatus");
    g_TickQ = as::MessageQueue<TickEvent>::Add("Tick");
    g_DataNotifyQ = as::MessageQueue<DataNotifyEvent>::Add("DataNotify");
    g_MetricNotifyQ = as::MessageQueue<MetricNotifyEvent>::Add("MetricNotify");
    g_AvailQ = as::MessageQueue<AvailEvent>::Add("Availability");
    g_TcpAvailQ = as::MessageQueue<AvailEvent>::Add("TcpAvailability");
    g_TcpBigDataQ = as::MessageQueue<TcpBigDataResult>::Add("TcpBigData");
    g_TickSubQ = as::MessageQueue<SubAckEvent>::Add("TickSub");
    g_DataSubQ = as::MessageQueue<SubAckEvent>::Add("DataSub");
    g_MetricSubQ = as::MessageQueue<SubAckEvent>::Add("MetricSub");
    g_BigSubQ = as::MessageQueue<SubAckEvent>::Add("BigSub");

    /* Start server subprocess */
    std::string serverExe = GetExePath("SomeIpTestServer", "SomeIpTestServer");
    StartServer(serverExe);
    std::this_thread::sleep_for(std::chrono::seconds(1));

    /* Initialize SOME/IP client stack */
    SetupEnvironment();
#ifdef USE_TCPIPV2
    Eth_Init(&Eth_Config);
    EthIf_Init(&EthIf_Config);
    Eth_SetControllerMode(0u, ETH_MODE_ACTIVE);
    EthIf_SetControllerMode(0u, ETH_MODE_ACTIVE);
    TcpIpV2_Init(&TcpIpV2_Config);
    SoAd_Init(&SoAd_Config);
#else
    TcpIp_Init(NULL);
    SoAd_Init(NULL);
#endif
    Sd_Init(NULL);
    SomeIp_Init(NULL);
    E2E_Init(NULL);

    /* Start background main-function thread */
    g_Running.store(true);
    g_MainThread = std::thread(MainFunctionLoop);

    /* Find services and wait for availability (UDP + TCP) */
    TestService_FindService();
    AvailEvent avail;
    ASSERT_TRUE(g_AvailQ->Get(avail, true, AVAIL_TIMEOUT_MS));
    ASSERT_TRUE(avail.available);

    EXPECT_EQ(E_OK, TcpService_FindService());
    ASSERT_TRUE(g_TcpAvailQ->Get(avail, true, AVAIL_TIMEOUT_MS));
    ASSERT_TRUE(avail.available);

    /* Subscribe to events */
    EXPECT_EQ(E_OK, TestService_SubscribeTick());
    SubAckEvent tickAck;
    ASSERT_TRUE(g_TickSubQ->Get(tickAck, true, MQ_TIMEOUT_MS));
    ASSERT_TRUE(tickAck.subscribed);

    EXPECT_EQ(E_OK, TestService_SubscribeDataNotify());
    SubAckEvent dataAck;
    ASSERT_TRUE(g_DataSubQ->Get(dataAck, true, MQ_TIMEOUT_MS));
    ASSERT_TRUE(dataAck.subscribed);

    EXPECT_EQ(E_OK, TestService_SubscribeMetricNotify());
    SubAckEvent metricAck;
    ASSERT_TRUE(g_MetricSubQ->Get(metricAck, true, MQ_TIMEOUT_MS));
    ASSERT_TRUE(metricAck.subscribed);

    EXPECT_EQ(E_OK, TestService_SubscribeBigNotify());
    SubAckEvent bigAck;
    ASSERT_TRUE(g_BigSubQ->Get(bigAck, true, MQ_TIMEOUT_MS));
    ASSERT_TRUE(bigAck.subscribed);
  }

  static void TearDownTestSuite() {
    g_Running.store(false);
    if (g_MainThread.joinable()) {
      g_MainThread.join();
    }
    StopServer();
  }
};

/* ---- Method tests: each calls API, waits on queue, asserts every field ---- */

/* Add: uint32 args, uint32 return, no E2E, no TP */
TEST_F(SomeIpTest, MethodAdd_NoE2E_NoTp) {
  g_AddQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TestService_Add(i + 1, i + 2));
    AddResult r;
    ASSERT_TRUE(g_AddQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(2 * i + 3, r.value);
  }
}

/* SOME/IP service over TCP: SoAd HeaderLen framed TP RX via TpCopyRxData */
TEST_F(SomeIpTest, ServiceOverTcp_AddAndEcho) {
  g_AddQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TcpService_Add(i + 1, i + 2));
    AddResult r;
    ASSERT_TRUE(g_AddQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(2 * i + 3, r.value);
  }

  /* 1400-byte payload spans multiple SoAd TCP chunks (> SOAD_TCP_CHUNK_SIZE) */
  g_EchoQ->Clear();
  Blob_Type blob;
  memset(&blob, 0, sizeof(blob));
  blob.dataLen = 1400u;
  for (uint16_t i = 0u; i < 1400u; i++) {
    blob.data[i] = (uint8_t)(i & 0xFFu);
  }
  EXPECT_EQ(E_OK, TcpService_Echo(&blob));
  EchoResult r;
  ASSERT_TRUE(g_EchoQ->Get(r, true, MQ_TIMEOUT_MS));
  ASSERT_EQ(E_OK, r.ercd);
  ASSERT_EQ(1400u, r.blob.dataLen);
  EXPECT_EQ(0, memcmp(blob.data, r.blob.data, 1400u));
}

/* Large SOME/IP-TP message over TCP: segmented at SOMEIP_TP_MAX, each TP
 * segment framed by SoAd HeaderLen and split across multiple TCP segments. */
TEST_F(SomeIpTest, ServiceOverTcp_LargeTp) {
  const uint32_t lengths[] = {1500u, 8192u};
  for (uint32_t k = 0u; k < (sizeof(lengths) / sizeof(lengths[0])); k++) {
    uint32_t len = lengths[k];
    g_TcpBigDataQ->Clear();
    /* BigData_Type is ~1M => heap allocation to avoid stack overflow */
    auto bd = std::make_unique<BigData_Type>();
    memset(bd.get(), 0, sizeof(BigData_Type));
    bd->bigArrLen = len;
    for (uint32_t i = 0u; i < len; i++) {
      bd->bigArr[i] = (uint8_t)((i * 7u + k) & 0xFFu);
    }
    EXPECT_EQ(E_OK, TcpService_SendLargeTp(bd.get()));
    TcpBigDataResult r;
    ASSERT_TRUE(g_TcpBigDataQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    ASSERT_EQ(len, r.dataLen);
    for (uint32_t i = 0u; i < len; i++) {
      ASSERT_EQ((uint8_t)(bd->bigArr[len - 1u - i] + 1u), r.data[i])
          << "byte " << i << " mismatch for len " << len;
    }
  }
}

/* GetVersion: no args, uint32 return */
TEST_F(SomeIpTest, MethodGetVersion_NoArgs) {
  g_GetVersionQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TestService_GetVersion());
    GetVersionResult r;
    ASSERT_TRUE(g_GetVersionQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(42u, r.value);
  }
}

/* Echo: Blob struct (variable array), E2E + TP */
TEST_F(SomeIpTest, MethodEcho_E2E_Tp_StructWithVariableArray) {
  g_EchoQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    Blob_Type input;
    input.dataLen = (uint16_t)(10 * (i + 1));
    memset(input.data, (int)(0xA0 + i), input.dataLen);
    EXPECT_EQ(E_OK, TestService_Echo(&input));
    EchoResult r;
    ASSERT_TRUE(g_EchoQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(input.dataLen, r.blob.dataLen);
    EXPECT_EQ((uint8_t)(0xA0 + i), r.blob.data[0]);
    EXPECT_EQ((uint8_t)(0xA0 + i), r.blob.data[input.dataLen - 1]);
  }
}

/* ProcessMetric: Metric struct (uint8+uint64+uint16[4]), uint8 return */
TEST_F(SomeIpTest, MethodProcessMetric_StructUint8Uint64Array) {
  g_ProcessMetricQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    Metric_Type m;
    m.id = (uint8_t)(i + 1);
    m.value = (uint64_t)(i + 1) * 1000ULL;
    m.flags[0] = (uint16_t)(i + 1);
    m.flags[1] = (uint16_t)(i + 2);
    m.flags[2] = (uint16_t)(i + 3);
    m.flags[3] = (uint16_t)(i + 4);
    EXPECT_EQ(E_OK, TestService_ProcessMetric(&m));
    ProcessMetricResult r;
    ASSERT_TRUE(g_ProcessMetricQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ((uint8_t)(i + 2), r.value);
  }
}

/* SwapMultiType: all primitives + fixed arrays */
TEST_F(SomeIpTest, MethodSwapMultiType_AllPrimitivesAndArrays) {
  g_SwapMultiTypeQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    MultiType_Type mt;
    mt.b = (uint8_t)(i + 1);
    mt.s = (uint16_t)(i + 2);
    mt.l = (uint32_t)(i + 3);
    mt.ll = (uint64_t)(i + 4);
    mt.sarr[0] = (uint16_t)(i + 5);
    mt.sarr[1] = (uint16_t)(i + 6);
    mt.sarr[2] = (uint16_t)(i + 7);
    mt.larr[0] = (uint32_t)(i + 8);
    mt.larr[1] = (uint32_t)(i + 9);
    mt.llarr[0] = (uint64_t)(i + 10);
    mt.llarr[1] = (uint64_t)(i + 11);
    EXPECT_EQ(E_OK, TestService_SwapMultiType(&mt));
    SwapMultiTypeResult r;
    ASSERT_TRUE(g_SwapMultiTypeQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ((uint8_t)(i + 2), r.mt.b);
    EXPECT_EQ((uint16_t)(i + 3), r.mt.s);
    EXPECT_EQ((uint32_t)(i + 4), r.mt.l);
    EXPECT_EQ((uint64_t)(i + 5), r.mt.ll);
    EXPECT_EQ((uint16_t)(i + 6), r.mt.sarr[0]);
    EXPECT_EQ((uint16_t)(i + 7), r.mt.sarr[1]);
    EXPECT_EQ((uint16_t)(i + 8), r.mt.sarr[2]);
    EXPECT_EQ((uint32_t)(i + 9), r.mt.larr[0]);
    EXPECT_EQ((uint32_t)(i + 10), r.mt.larr[1]);
    EXPECT_EQ((uint64_t)(i + 11), r.mt.llarr[0]);
    EXPECT_EQ((uint64_t)(i + 12), r.mt.llarr[1]);
  }
}

/* ForwardPacket: nested struct (Header + variable array payload) */
TEST_F(SomeIpTest, MethodForwardPacket_NestedStructWithVariableArray) {
  g_ForwardPacketQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    Packet_Type pkt;
    pkt.hdr.seq = 100 + i;
    pkt.hdr.ts = (uint64_t)(9999 + i);
    pkt.hdr.src = (uint8_t)(7 + i);
    pkt.payloadLen = (uint16_t)(16 + i * 4);
    memset(pkt.payload, (int)(0xC0 + i), pkt.payloadLen);
    EXPECT_EQ(E_OK, TestService_ForwardPacket(&pkt));
    ForwardPacketResult r;
    ASSERT_TRUE(g_ForwardPacketQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(101u + i, r.pkt.hdr.seq);
    EXPECT_EQ((uint64_t)(9999 + i), r.pkt.hdr.ts);
    EXPECT_EQ((uint8_t)(7 + i), r.pkt.hdr.src);
    EXPECT_EQ(pkt.payloadLen, r.pkt.payloadLen);
    EXPECT_EQ((uint8_t)(0xC0 + i), r.pkt.payload[0]);
    EXPECT_EQ((uint8_t)(0xC0 + i), r.pkt.payload[pkt.payloadLen - 1]);
  }
}

/* ProcessOptional: struct with optional field */
TEST_F(SomeIpTest, MethodProcessOptional_OptionalField) {
  g_ProcessOptionalQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    OptionalStruct_Type opt;
    opt.mandatory = 50 + i;
    opt.has_extra = (i % 2 == 0) ? TRUE : FALSE;
    opt.extra = (uint64_t)(500 + i);
    EXPECT_EQ(E_OK, TestService_ProcessOptional(&opt));
    ProcessOptionalResult r;
    ASSERT_TRUE(g_ProcessOptionalQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(51u + i, r.opt.mandatory);
    if (i % 2 == 0) {
      EXPECT_TRUE(r.opt.has_extra);
      EXPECT_EQ((uint64_t)(501 + i), r.opt.extra);
    } else {
      EXPECT_FALSE(r.opt.has_extra);
    }
  }
}

/* ProcessPointList: struct with struct array */
TEST_F(SomeIpTest, MethodProcessPointList_StructArray) {
  g_ProcessPointListQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    PointList_Type pl;
    pl.count = (uint8_t)((i % 3) + 1);
    for (uint8_t j = 0; j < pl.count; j++) {
      pl.points[j].x = (uint16_t)(10 * (i + 1) + j);
      pl.points[j].y = (uint16_t)(20 * (i + 1) + j);
    }
    EXPECT_EQ(E_OK, TestService_ProcessPointList(&pl));
    ProcessPointListResult r;
    ASSERT_TRUE(g_ProcessPointListQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(pl.count, r.pl.count);
    for (uint8_t j = 0; j < pl.count; j++) {
      EXPECT_EQ((uint16_t)(10 * (i + 1) + j + 1), r.pl.points[j].x);
      EXPECT_EQ((uint16_t)(20 * (i + 1) + j + 1), r.pl.points[j].y);
    }
  }
}

/* ProcessPointListVar: variable struct array => STRUCT_ARRAY with dataLenOffset != 0
 * Covers SomeIpXf_SetLenghtIfhave STRUCT_ARRAY branch */
TEST_F(SomeIpTest, MethodProcessPointListVar_VariableStructArray) {
  g_ProcessPointListVarQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    PointListVar_Type plv;
    memset(&plv, 0, sizeof(plv));
    plv.pointsLen = (uint8_t)((i % 4) + 1); /* vary length 1..4 */
    for (uint8_t j = 0; j < plv.pointsLen; j++) {
      plv.points[j].x = (uint16_t)(100 * (i + 1) + j);
      plv.points[j].y = (uint16_t)(200 * (i + 1) + j);
    }
    EXPECT_EQ(E_OK, TestService_ProcessPointListVar(&plv));
    ProcessPointListVarResult r;
    ASSERT_TRUE(g_ProcessPointListVarQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(plv.pointsLen, r.plv.pointsLen);
    for (uint8_t j = 0; j < plv.pointsLen; j++) {
      EXPECT_EQ((uint16_t)(plv.points[j].x + 1), r.plv.points[j].x);
      EXPECT_EQ((uint16_t)(plv.points[j].y + 1), r.plv.points[j].y);
    }
  }
}

/* GetShort: no args, uint16 return */
TEST_F(SomeIpTest, MethodGetShort_Uint16Return) {
  g_GetShortQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TestService_GetShort());
    GetShortResult r;
    ASSERT_TRUE(g_GetShortQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(0xBEEFu, r.value);
  }
}

/* GetLongLong: no args, uint64 return */
TEST_F(SomeIpTest, MethodGetLongLong_Uint64Return) {
  g_GetLongLongQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TestService_GetLongLong());
    GetLongLongResult r;
    ASSERT_TRUE(g_GetLongLongQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(0x0123456789ABCDEFULL, r.value);
  }
}

/* ProcessOptionalAll: multiple optional primitives (uint8/uint16/uint32/uint64) */
TEST_F(SomeIpTest, MethodProcessOptionalAll_MultipleOptionals) {
  g_ProcessOptionalAllQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    OptionalAll_Type oa;
    oa.base = 100 + i;
    /* enable different combinations of optionals per iteration */
    oa.has_optByte = (i % 2 == 0) ? TRUE : FALSE;
    oa.has_optShort = (i % 2 == 1) ? TRUE : FALSE;
    oa.has_optLong = (i % 3 != 0) ? TRUE : FALSE;
    oa.has_optLongLong = (i % 3 != 1) ? TRUE : FALSE;
    oa.optByte = (uint8_t)(10 + i);
    oa.optShort = (uint16_t)(20 + i);
    oa.optLong = 30 + i;
    oa.optLongLong = (uint64_t)(40 + i);
    EXPECT_EQ(E_OK, TestService_ProcessOptionalAll(&oa));
    ProcessOptionalAllResult r;
    ASSERT_TRUE(g_ProcessOptionalAllQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ(101u + i, r.oa.base);
    if (i % 2 == 0) {
      EXPECT_TRUE(r.oa.has_optByte);
      EXPECT_EQ((uint8_t)(11 + i), r.oa.optByte);
    } else {
      EXPECT_FALSE(r.oa.has_optByte);
    }
    if (i % 2 == 1) {
      EXPECT_TRUE(r.oa.has_optShort);
      EXPECT_EQ((uint16_t)(21 + i), r.oa.optShort);
    } else {
      EXPECT_FALSE(r.oa.has_optShort);
    }
    if (i % 3 != 0) {
      EXPECT_TRUE(r.oa.has_optLong);
      EXPECT_EQ(31u + i, r.oa.optLong);
    } else {
      EXPECT_FALSE(r.oa.has_optLong);
    }
    if (i % 3 != 1) {
      EXPECT_TRUE(r.oa.has_optLongLong);
      EXPECT_EQ((uint64_t)(41 + i), r.oa.optLongLong);
    } else {
      EXPECT_FALSE(r.oa.has_optLongLong);
    }
  }
}

/* ProcessVariableArrays: multiple variable arrays (uint8/uint16/uint32/uint64) */
TEST_F(SomeIpTest, MethodProcessVariableArrays_AllVariableArrays) {
  g_ProcessVariableArraysQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    VariableArrays_Type va;
    /* byteArr: length varies per iteration */
    va.byteArrLen = (uint8_t)(3 + i);
    for (uint8_t j = 0; j < va.byteArrLen; j++) {
      va.byteArr[j] = (uint8_t)(0x10 + i + j);
    }
    /* shortArr */
    va.shortArrLen = (uint8_t)(2 + i);
    for (uint8_t j = 0; j < va.shortArrLen; j++) {
      va.shortArr[j] = (uint16_t)(0x100 + i + j);
    }
    /* longArr */
    va.longArrLen = (uint8_t)(1 + i);
    for (uint8_t j = 0; j < va.longArrLen; j++) {
      va.longArr[j] = (uint32_t)(0x1000 + i + j);
    }
    /* llArr */
    va.llArrLen = (uint8_t)(1 + (i % 3));
    for (uint8_t j = 0; j < va.llArrLen; j++) {
      va.llArr[j] = (uint64_t)(0x10000 + i + j);
    }
    EXPECT_EQ(E_OK, TestService_ProcessVariableArrays(&va));
    ProcessVariableArraysResult r;
    ASSERT_TRUE(g_ProcessVariableArraysQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    /* server reverses each array and adds 1 */
    EXPECT_EQ(va.byteArrLen, r.va.byteArrLen);
    for (uint8_t j = 0; j < va.byteArrLen; j++) {
      EXPECT_EQ((uint8_t)(va.byteArr[va.byteArrLen - 1 - j] + 1), r.va.byteArr[j]);
    }
    EXPECT_EQ(va.shortArrLen, r.va.shortArrLen);
    for (uint8_t j = 0; j < va.shortArrLen; j++) {
      EXPECT_EQ((uint16_t)(va.shortArr[va.shortArrLen - 1 - j] + 1), r.va.shortArr[j]);
    }
    EXPECT_EQ(va.longArrLen, r.va.longArrLen);
    for (uint8_t j = 0; j < va.longArrLen; j++) {
      EXPECT_EQ((uint32_t)(va.longArr[va.longArrLen - 1 - j] + 1), r.va.longArr[j]);
    }
    EXPECT_EQ(va.llArrLen, r.va.llArrLen);
    for (uint8_t j = 0; j < va.llArrLen; j++) {
      EXPECT_EQ((uint64_t)(va.llArr[va.llArrLen - 1 - j] + 1), r.va.llArr[j]);
    }
  }
}

/* ProcessComplex: variable array + multiple optional primitives */
TEST_F(SomeIpTest, MethodProcessComplex_OptionalAndVariableArray) {
  g_ProcessComplexQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    ComplexStruct_Type cs;
    cs.id = (uint16_t)(500 + i);
    cs.nameLen = (uint8_t)(4 + i);
    memset(cs.name, (int)(0x41 + i), cs.nameLen);
    cs.has_optValue = (i % 2 == 0) ? TRUE : FALSE;
    cs.optValue = 700 + i;
    cs.has_optCount = (i % 3 != 0) ? TRUE : FALSE;
    cs.optCount = (uint16_t)(300 + i);
    cs.has_optFlag = (i % 3 != 1) ? TRUE : FALSE;
    cs.optFlag = (uint8_t)(0xF0 + i);
    EXPECT_EQ(E_OK, TestService_ProcessComplex(&cs));
    ProcessComplexResult r;
    ASSERT_TRUE(g_ProcessComplexQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_EQ((uint16_t)(501 + i), r.cs.id);
    EXPECT_EQ(cs.nameLen, r.cs.nameLen);
    for (uint8_t j = 0; j < cs.nameLen; j++) {
      EXPECT_EQ((uint8_t)(cs.name[j] + 1), r.cs.name[j]);
    }
    if (i % 2 == 0) {
      EXPECT_TRUE(r.cs.has_optValue);
      EXPECT_EQ(701u + i, r.cs.optValue);
    } else {
      EXPECT_FALSE(r.cs.has_optValue);
    }
    if (i % 3 != 0) {
      EXPECT_TRUE(r.cs.has_optCount);
      EXPECT_EQ((uint16_t)(301 + i), r.cs.optCount);
    } else {
      EXPECT_FALSE(r.cs.has_optCount);
    }
    if (i % 3 != 1) {
      EXPECT_TRUE(r.cs.has_optFlag);
      EXPECT_EQ((uint8_t)(0xF1 + i), r.cs.optFlag);
    } else {
      EXPECT_FALSE(r.cs.has_optFlag);
    }
  }
}

/* ProcessBigData: test SomeIpXf_GetDataLength uint8/uint16/uint32 branches
 *   smallArr (maxSize=200 < 256)   => GetDataLength reads dataLen as uint8
 *   midArr   (maxSize=2000 < 65536) => GetDataLength reads dataLen as uint16
 *   bigArr   (maxSize=1M >= 65536)   => GetDataLength reads dataLen as uint32
 * dataLen values: <256, 1999, 70000 (>uint16_max)
 * Server reverses each array and adds 1 to each byte. Validates full smallArr
 * content and sample positions (first, Q1, mid, Q3, last) for midArr/bigArr. */
TEST_F(SomeIpTest, MethodProcessBigData_GetDataLengthBranches) {
  g_ProcessBigDataQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    /* BigData_Type is ~1M => heap allocation to avoid stack overflow */
    auto bd = std::make_unique<BigData_Type>();
    memset(bd.get(), 0, sizeof(BigData_Type));

    /* smallArr: uint8 dataLen branch, dataLen < 256 */
    uint8_t sLen = (uint8_t)(100 + i);
    bd->smallArrLen = sLen;
    for (uint8_t j = 0; j < sLen; j++) {
      bd->smallArr[j] = (uint8_t)(0x10 + (j & 0xFF));
    }

    /* midArr: uint16 dataLen branch, dataLen = 1999 */
    uint16_t mLen = (uint16_t)(1999 - i);
    bd->midArrLen = mLen;
    for (uint16_t j = 0; j < mLen; j++) {
      bd->midArr[j] = (uint8_t)(0x20 + (j & 0xFF));
    }

    /* bigArr: uint32 dataLen branch, dataLen = 70000 > uint16_max */
    uint32_t bLen = 70000 + i;
    bd->bigArrLen = bLen;
    for (uint32_t j = 0; j < bLen; j++) {
      bd->bigArr[j] = (uint8_t)(0x30 + (j & 0xFF));
    }

    EXPECT_EQ(E_OK, TestService_ProcessBigData(bd.get()));
    ProcessBigDataResult r;
    ASSERT_TRUE(g_ProcessBigDataQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);

    /* validate smallArr: server reverses + adds 1 => r.smallArr[k] = bd->smallArr[sLen-1-k] + 1 */
    EXPECT_EQ(sLen, r.smallArrLen);
    for (uint8_t k = 0; k < sLen; k++) {
      uint8_t expected = (uint8_t)(bd->smallArr[sLen - 1 - k] + 1);
      EXPECT_EQ(expected, r.smallArr[k])
          << "smallArr[" << (int)k << "] mismatch at iteration " << i;
    }

    /* validate midArr at sample positions */
    EXPECT_EQ(mLen, r.midArrLen);
    EXPECT_EQ((uint8_t)(bd->midArr[mLen - 1] + 1), r.midArrFirst);
    EXPECT_EQ((uint8_t)(bd->midArr[mLen - 1 - mLen / 4] + 1), r.midArrQ1);
    EXPECT_EQ((uint8_t)(bd->midArr[mLen - 1 - mLen / 2] + 1), r.midArrMid);
    EXPECT_EQ((uint8_t)(bd->midArr[mLen - 1 - mLen * 3 / 4] + 1), r.midArrQ3);
    EXPECT_EQ((uint8_t)(bd->midArr[0] + 1), r.midArrLast);

    /* validate bigArr at sample positions */
    EXPECT_EQ(bLen, r.bigArrLen);
    EXPECT_EQ((uint8_t)(bd->bigArr[bLen - 1] + 1), r.bigArrFirst);
    EXPECT_EQ((uint8_t)(bd->bigArr[bLen - 1 - bLen / 4] + 1), r.bigArrQ1);
    EXPECT_EQ((uint8_t)(bd->bigArr[bLen - 1 - bLen / 2] + 1), r.bigArrMid);
    EXPECT_EQ((uint8_t)(bd->bigArr[bLen - 1 - bLen * 3 / 4] + 1), r.bigArrQ3);
    EXPECT_EQ((uint8_t)(bd->bigArr[0] + 1), r.bigArrLast);
  }
}

/* ProcessBigData TP busy: a long TP request (> SOMEIP_SF_MAX) is segmented
 * over multiple main-function cycles. While the 1st request is still ongoing,
 * a 2nd long TP request for the same method shall be rejected with
 * SOMEIP_E_BUSY (@SWS_SomeIpTp_00016, @PRS_SOMEIP_00750: interleaving of
 * different segmented messages on the same reassembly buffer is not supported).
 * The 1st request shall complete normally afterwards. */
TEST_F(SomeIpTest, MethodProcessBigData_TpBusy) {
  g_ProcessBigDataQ->Clear();
  /* BigData_Type is ~1M => heap allocation to avoid stack overflow */
  auto bd = std::make_unique<BigData_Type>();
  memset(bd.get(), 0, sizeof(BigData_Type));
  bd->smallArrLen = 100;
  bd->midArrLen = 1999;
  bd->bigArrLen = 70000; /* serialized payload > SOMEIP_SF_MAX => TP */

  /* 1st request: TP TX starts, returns E_OK immediately */
  EXPECT_EQ(E_OK, TestService_ProcessBigData(bd.get()));

  /* 2nd request right away: TP TX of the 1st is still ongoing => busy */
  EXPECT_EQ(SOMEIP_E_BUSY, TestService_ProcessBigData(bd.get()));

  /* the 1st request completes normally and gets its response */
  ProcessBigDataResult r;
  ASSERT_TRUE(g_ProcessBigDataQ->Get(r, true, MQ_TIMEOUT_MS));
  ASSERT_EQ(E_OK, r.ercd);
  EXPECT_EQ(100u, r.smallArrLen);
  EXPECT_EQ(1999u, r.midArrLen);
  EXPECT_EQ(70000u, r.bigArrLen);
}

/* BigNotify (event) TP busy: mirrors MethodProcessBigData_TpBusy on the
 * notification (@{SomeIp_Notification}) path. A long TP event (> SOMEIP_SF_MAX)
 * is segmented over multiple main-function cycles. While the 1st notification is
 * still ongoing, a 2nd notification for the same event shall be rejected with
 * SOMEIP_E_BUSY (@SWS_SomeIpTp_00016, @PRS_SOMEIP_00750). The server fires the
 * event twice back-to-back inside the NotifyBusy method and reports the 2nd
 * notification's return code back to the client via the method's uint32 result. */
TEST_F(SomeIpTest, EventBigNotify_TpBusy) {
  g_NotifyBusyQ->Clear();

  /* Trigger the server to send the long BigNotify event twice in a row. */
  EXPECT_EQ(E_OK, TestService_NotifyBusy());

  /* The method response carries the 2nd SomeIp_Notification() return code,
   * which must be SOMEIP_E_BUSY while the 1st TP TX is still ongoing. */
  NotifyBusyResult r;
  ASSERT_TRUE(g_NotifyBusyQ->Get(r, true, MQ_TIMEOUT_MS));
  ASSERT_EQ(E_OK, r.ercd);
  EXPECT_EQ((uint32_t)SOMEIP_E_BUSY, r.value);
}

/* ProcessTaggedBigData: cover remaining SomeIpXf_GetTag branches
 *   optMidArr (optional, variable, size=2000) => sizeOfDataLengthField=2 => GetTag 0x6000
 *   optBigArr (optional, variable, size=65536) => sizeOfDataLengthField=4 => GetTag 0x7000
 * Tests all 4 combinations of optional flags to exercise encode/decode with tags. */
TEST_F(SomeIpTest, MethodProcessTaggedBigData_GetTagBranches) {
  g_ProcessTaggedBigDataQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    /* TaggedBigData_Type is ~67K => heap allocation */
    auto tbd = std::make_unique<TaggedBigData_Type>();
    memset(tbd.get(), 0, sizeof(TaggedBigData_Type));

    tbd->base = 1000 + i;

    /* i%4 => 0:both, 1:midOnly, 2:bigOnly, 3:none */
    boolean setMid = (i % 4 != 2 && i % 4 != 3) ? TRUE : FALSE;
    boolean setBig = (i % 4 != 1 && i % 4 != 3) ? TRUE : FALSE;

    uint16_t mLen = 0;
    uint32_t bLen = 0;

    tbd->has_optMidArr = setMid;
    if (setMid) {
      mLen = (uint16_t)(10 + i);
      tbd->optMidArrLen = mLen;
      for (uint16_t j = 0; j < mLen; j++) {
        tbd->optMidArr[j] = (uint8_t)(0x40 + (j & 0xFF));
      }
    }

    tbd->has_optBigArr = setBig;
    if (setBig) {
      bLen = 10 + i;
      tbd->optBigArrLen = bLen;
      for (uint32_t j = 0; j < bLen; j++) {
        tbd->optBigArr[j] = (uint8_t)(0x50 + (j & 0xFF));
      }
    }

    EXPECT_EQ(E_OK, TestService_ProcessTaggedBigData(tbd.get()));
    ProcessTaggedBigDataResult r;
    ASSERT_TRUE(g_ProcessTaggedBigDataQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);

    /* validate base */
    EXPECT_EQ((uint32_t)(1001 + i), r.base);

    /* validate optMidArr (GetTag 0x6000 branch) */
    EXPECT_EQ(setMid, r.has_optMidArr);
    if (setMid) {
      EXPECT_EQ(mLen, r.optMidArrLen);
      for (uint16_t k = 0; k < mLen; k++) {
        uint8_t expected = (uint8_t)(tbd->optMidArr[mLen - 1 - k] + 1);
        EXPECT_EQ(expected, r.optMidArr[k])
            << "optMidArr[" << k << "] mismatch at iteration " << i;
      }
    }

    /* validate optBigArr (GetTag 0x7000 branch) */
    EXPECT_EQ(setBig, r.has_optBigArr);
    if (setBig) {
      EXPECT_EQ(bLen, r.optBigArrLen);
      for (uint32_t k = 0; k < bLen; k++) {
        uint8_t expected = (uint8_t)(tbd->optBigArr[bLen - 1 - k] + 1);
        EXPECT_EQ(expected, r.optBigArr[k])
            << "optBigArr[" << k << "] mismatch at iteration " << i;
      }
    }
  }
}

/* ProcessWrongVersion:
 * mode=0 -> server encodes valid length (arrLen=4, dataSize=4 OK) -> E_OK
 * mode=1 -> server purposely sets arrLen=10 (> max capacity 4),
 *           so client DecodeStruct compares received dataSize=10 >
 *           dataElement->dataSize=4 and returns -E_SER_WRONG_INTERFACE_VERSION,
 *           causing the proxy callback to push E_NOT_OK ercd.
 * This covers SomeIpXf_DecodeStruct: `if (dataSize > dataElement->dataSize)`
 * branch -> r = -E_SER_WRONG_INTERFACE_VERSION (continue). */
TEST_F(SomeIpTest, MethodProcessWrongVersion_E_SER_WRONG_INTERFACE_VERSION) {
  /* mode=0: normal, valid length 4 -> decode OK */
  g_ProcessWrongVersionQ->Clear();
  EXPECT_EQ(E_OK, TestService_ProcessWrongVersion(0));
  ProcessWrongVersionResult rOk;
  ASSERT_TRUE(g_ProcessWrongVersionQ->Get(rOk, true, MQ_TIMEOUT_MS));
  EXPECT_EQ(E_OK, rOk.ercd);
  EXPECT_TRUE(rOk.has_arr);
  EXPECT_EQ(4, rOk.arrLen);
  EXPECT_EQ(0x11, rOk.arr[0]);
  EXPECT_EQ(0x22, rOk.arr[1]);
  EXPECT_EQ(0x33, rOk.arr[2]);
  EXPECT_EQ(0x44, rOk.arr[3]);

  /* mode=1: oversized arrLen=10 -> E_SER_WRONG_INTERFACE_VERSION path
   * Proxy decode fails -> pushes ercd=E_NOT_OK (0-value struct) */
  g_ProcessWrongVersionQ->Clear();
  EXPECT_EQ(E_OK, TestService_ProcessWrongVersion(1));
  ProcessWrongVersionResult rBad;
  ASSERT_TRUE(g_ProcessWrongVersionQ->Get(rBad, true, MQ_TIMEOUT_MS));
  EXPECT_NE(E_OK, rBad.ercd) << "Expected decode failure for oversized variable-array length";
}

/* ---- Field tests ---- */

/* Counter: field Get, uint32 */
TEST_F(SomeIpTest, FieldGet_Counter) {
  g_GetCounterQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TestService_GetCounter());
    GetCounterResult r;
    ASSERT_TRUE(g_GetCounterQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
    EXPECT_GT(r.value, i);
  }
}

/* Mode: field Set, uint32, TP */
TEST_F(SomeIpTest, FieldSet_Mode_Tp) {
  g_SetModeQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    EXPECT_EQ(E_OK, TestService_SetMode(7 + i));
    SetModeResult r;
    ASSERT_TRUE(g_SetModeQ->Get(r, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, r.ercd);
  }
}

/* Config: field Set+Get, uint32, E2E */
TEST_F(SomeIpTest, Field_Config_E2E_GetSet) {
  g_SetConfigQ->Clear();
  g_GetConfigQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    /* Set */
    EXPECT_EQ(E_OK, TestService_SetConfig(90 + i));
    SetConfigResult sr;
    ASSERT_TRUE(g_SetConfigQ->Get(sr, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, sr.ercd);
    /* Get */
    EXPECT_EQ(E_OK, TestService_GetConfig());
    GetConfigResult gr;
    ASSERT_TRUE(g_GetConfigQ->Get(gr, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, gr.ercd);
    EXPECT_EQ(90u + i, gr.value);
  }
}

/* Status: field Set+Get, MultiType struct */
TEST_F(SomeIpTest, Field_Status_GetSet) {
  g_SetStatusQ->Clear();
  g_GetStatusQ->Clear();
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    /* Set */
    MultiType_Type st;
    st.b = (uint8_t)(9 - i);
    st.s = (uint16_t)(8 - i);
    st.l = (uint32_t)(7 - i);
    st.ll = (uint64_t)(6 - i);
    st.sarr[0] = (uint16_t)(5 - i);
    st.sarr[1] = (uint16_t)(4 - i);
    st.sarr[2] = (uint16_t)(3 - i);
    st.larr[0] = (uint32_t)(2 - i);
    st.larr[1] = (uint32_t)(1 - i);
    st.llarr[0] = (uint64_t)i;
    st.llarr[1] = (uint64_t)(99 - i);
    EXPECT_EQ(E_OK, TestService_SetStatus(&st));
    SetStatusResult sr;
    ASSERT_TRUE(g_SetStatusQ->Get(sr, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, sr.ercd);
    /* Get */
    EXPECT_EQ(E_OK, TestService_GetStatus());
    GetStatusResult gr;
    ASSERT_TRUE(g_GetStatusQ->Get(gr, true, MQ_TIMEOUT_MS));
    ASSERT_EQ(E_OK, gr.ercd);
    EXPECT_EQ((uint8_t)(9 - i), gr.field.b);
    EXPECT_EQ((uint16_t)(8 - i), gr.field.s);
    EXPECT_EQ((uint32_t)(7 - i), gr.field.l);
    EXPECT_EQ((uint64_t)(6 - i), gr.field.ll);
    EXPECT_EQ((uint16_t)(5 - i), gr.field.sarr[0]);
    EXPECT_EQ((uint16_t)(4 - i), gr.field.sarr[1]);
    EXPECT_EQ((uint16_t)(3 - i), gr.field.sarr[2]);
    EXPECT_EQ((uint32_t)(2 - i), gr.field.larr[0]);
    EXPECT_EQ((uint32_t)(1 - i), gr.field.larr[1]);
    EXPECT_EQ((uint64_t)i, gr.field.llarr[0]);
    EXPECT_EQ((uint64_t)(99 - i), gr.field.llarr[1]);
  }
}

/* ---- Event tests ---- */

/* Tick: event, uint32 */
TEST_F(SomeIpTest, Event_Tick) {
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    TickEvent ev;
    ASSERT_TRUE(g_TickQ->Get(ev, true, MQ_TIMEOUT_MS));
    EXPECT_GT(ev.value, 0u);
  }
}

/* DataNotify: event, Blob (variable array), E2E + TP */
TEST_F(SomeIpTest, Event_DataNotify_E2E_Tp) {
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    DataNotifyEvent ev;
    ASSERT_TRUE(g_DataNotifyQ->Get(ev, true, MQ_TIMEOUT_MS));
    EXPECT_GT(ev.dataLen, 0u);
  }
}

/* MetricNotify: event, Metric struct */
TEST_F(SomeIpTest, Event_MetricNotify_StructMetric) {
  for (uint32_t i = 0; i < TEST_LOOP; i++) {
    MetricNotifyEvent ev;
    ASSERT_TRUE(g_MetricNotifyQ->Get(ev, true, MQ_TIMEOUT_MS));
    EXPECT_GT(ev.id, 0u);
  }
}

/* ---- Subscription state, unsubscribe, and resubscribe tests ---- */

/* ========================================================================
 * COVERAGE TARGET: Proxy API subscription state management
 * Purpose: Verify GetSubscriptionState returns TRUE while subscribed,
 *          then unsubscribe all events, verify state FALSE,
 *          then resubscribe and verify state TRUE.
 *          Exercises the Proxy API subscription lifecycle via Sd
 *          consumed event group state transitions (REQUESTED <-> RELEASED).
 * ======================================================================== */
TEST_F(SomeIpTest, SubscriptionState_Unsubscribe_Resubscribe) {
  /* Verify currently subscribed (from SetUpTestSuite) */
  EXPECT_TRUE(TestService_GetTickSubscriptionState());
  EXPECT_TRUE(TestService_GetDataNotifySubscriptionState());
  EXPECT_TRUE(TestService_GetMetricNotifySubscriptionState());

  /* Unsubscribe Tick - poll state since Sd may not send SubAck for release */
  g_TickSubQ->Clear();
  TestService_UnsubscribeTick();
  bool tickUnsubed = false;
  for (int retry = 0; retry < 30 && !tickUnsubed; retry++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    tickUnsubed = !TestService_GetTickSubscriptionState();
  }
  EXPECT_TRUE(tickUnsubed);

  /* Unsubscribe DataNotify */
  g_DataSubQ->Clear();
  TestService_UnsubscribeDataNotify();
  bool dataUnsubed = false;
  for (int retry = 0; retry < 30 && !dataUnsubed; retry++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    dataUnsubed = !TestService_GetDataNotifySubscriptionState();
  }
  EXPECT_TRUE(dataUnsubed);

  /* Unsubscribe MetricNotify */
  g_MetricSubQ->Clear();
  TestService_UnsubscribeMetricNotify();
  bool metricUnsubed = false;
  for (int retry = 0; retry < 30 && !metricUnsubed; retry++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    metricUnsubed = !TestService_GetMetricNotifySubscriptionState();
  }
  EXPECT_TRUE(metricUnsubed);

  /* Resubscribe Tick */
  g_TickSubQ->Clear();
  EXPECT_EQ(E_OK, TestService_SubscribeTick());
  SubAckEvent tickSubAck;
  ASSERT_TRUE(g_TickSubQ->Get(tickSubAck, true, MQ_TIMEOUT_MS));
  ASSERT_TRUE(tickSubAck.subscribed);
  EXPECT_TRUE(TestService_GetTickSubscriptionState());

  /* Resubscribe DataNotify */
  g_DataSubQ->Clear();
  EXPECT_EQ(E_OK, TestService_SubscribeDataNotify());
  SubAckEvent dataSubAck;
  ASSERT_TRUE(g_DataSubQ->Get(dataSubAck, true, MQ_TIMEOUT_MS));
  ASSERT_TRUE(dataSubAck.subscribed);
  EXPECT_TRUE(TestService_GetDataNotifySubscriptionState());

  /* Resubscribe MetricNotify */
  g_MetricSubQ->Clear();
  EXPECT_EQ(E_OK, TestService_SubscribeMetricNotify());
  SubAckEvent metricSubAck;
  ASSERT_TRUE(g_MetricSubQ->Get(metricSubAck, true, MQ_TIMEOUT_MS));
  ASSERT_TRUE(metricSubAck.subscribed);
  EXPECT_TRUE(TestService_GetMetricNotifySubscriptionState());
}

/* ========================================================================
 * COVERAGE TARGET: SomeIp_ClientServiceModeChg - OFFLINE + ONLINE branches
 * Line: 1481 | Branch: if (SOAD_SOCON_OFFLINE == Mode) / else
 * Purpose: Kill the server to trigger socket disconnect, which exercises:
 *   - SomeIp_ClientServiceModeChg OFFLINE path (lines 1485-1488)
 *   - SomeIp_MainClientOnClose -> all *OnClose sub-functions (lines 1456-1461)
 *   - SomeIp_RequestOrFire context->online == FALSE branch (lines 705-707)
 *   Then restart the server to exercise the ONLINE path:
 *   - SomeIp_ClientServiceModeChg ONLINE path (lines 1489-1491)
 * Uses Proxy API (TestService_StopFindService/FindService/Add) for validation.
 * ======================================================================== */
TEST_F(SomeIpTest, ServerDisconnect_Reconnect) {
  g_AvailQ->Clear();

  /* Kill the server to force socket disconnect (UDP TestService / TCP TcpService).
   * When the socket closes, SoAd calls SomeIp_SoConModeChg with OFFLINE,
   * which calls SomeIp_ClientServiceModeChg OFFLINE path ->
   * SomeIp_MainClientOnClose + context->online = FALSE + onAvailability(FALSE). */
  StopServer();

  /* Wait for availability FALSE: onAvailability(FALSE) pushes AvailEvent{false} */
  AvailEvent availOff;
  ASSERT_TRUE(g_AvailQ->Get(availOff, true, AVAIL_TIMEOUT_MS));
  ASSERT_FALSE(availOff.available);

  /* Request fails when offline: SomeIp_RequestOrFire checks
   * context->online == FALSE (line 705) and returns E_NOT_OK (line 706). */
  EXPECT_NE(E_OK, TestService_Add(1, 2));

  /* Restart the server process */
  std::string serverExe = GetExePath("SomeIpTestServer", "SomeIpTestServer");
  StartServer(serverExe);
  std::this_thread::sleep_for(std::chrono::seconds(1));

  /* Reset Sd client state and re-discover the service via Proxy API */
  TestService_StopFindService();
  EXPECT_EQ(E_OK, TestService_FindService());

  /* Wait for availability TRUE: SomeIp_ClientServiceModeChg ONLINE path
   * (lines 1489-1491) -> context->online = TRUE + onAvailability(TRUE). */
  AvailEvent availOn;
  ASSERT_TRUE(g_AvailQ->Get(availOn, true, AVAIL_TIMEOUT_MS));
  ASSERT_TRUE(availOn.available);

  /* Verify request works after reconnect */
  g_AddQ->Clear();
  EXPECT_EQ(E_OK, TestService_Add(1, 2));
  AddResult r;
  ASSERT_TRUE(g_AddQ->Get(r, true, MQ_TIMEOUT_MS));
  ASSERT_EQ(E_OK, r.ercd);
  EXPECT_EQ(3u, r.value);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
