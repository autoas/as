/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021-2026 Parai Wang <parai@foxmail.com>
 *
 * SOME/IP test server: time-limited, covers all skeleton template features.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <string.h>
#include <stdlib.h>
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
#include "TestServiceSkeleton.h"
#include "TcpServiceSkeleton.h"
#include "SomeIp_Cfg.h"
#include "SomeIpXf_Cfg.h"

#include "Std_Timer.h"

#include "Std_Debug.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TESTSRV 1
#define SERVER_TIMEOUT_SEC 60
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static Std_TimerType timer10ms;
static Std_TimerType timer1s;
static uint32_t lLifeSeconds = 0;
static boolean lTickSubscribed = FALSE;
static boolean lDataSubscribed = FALSE;
static uint32_t lCounter = 0;
static uint32_t lMode = 0;
static uint32_t lConfig = 100;
static uint32_t lTickCount = 0;
static boolean lMetricSubscribed = FALSE;
static boolean lBigSubscribed = FALSE;
static MultiType_Type lStatus = {0};
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
/* ---- SD / connection callbacks ---- */
boolean Sd_ServerServiceTestService_CRMC(PduIdType pduID, uint8_t type, uint16_t serviceID,
                                          uint16_t instanceID, uint8_t majorVersion,
                                          uint32_t minorVersion,
                                          const Sd_ConfigOptionStringType *receivedConfigOptionPtrArray,
                                          const Sd_ConfigOptionStringType *configuredConfigOptionPtrArray) {
  return TRUE;
}

void SomeIp_TestService_OnConnect(uint16_t conId, boolean isConnected) {
}

boolean Sd_ServerServiceTcpService_CRMC(PduIdType pduID, uint8_t type, uint16_t serviceID,
                                        uint16_t instanceID, uint8_t majorVersion,
                                        uint32_t minorVersion,
                                        const Sd_ConfigOptionStringType *receivedConfigOptionPtrArray,
                                        const Sd_ConfigOptionStringType *configuredConfigOptionPtrArray) {
  return TRUE;
}

void SomeIp_TcpService_OnConnect(uint16_t conId, boolean isConnected) {
}

/* ---- subscription callbacks ---- */
void TestService_OnTickSubscribed(boolean isSubscribe, TcpIp_SockAddrType *RemoteAddr) {
  ASLOG(TESTSRV, ("Tick %s\n", isSubscribe ? "subscribed" : "unsubscribed"));
  lTickSubscribed = isSubscribe;
}

void TestService_OnDataNotifySubscribed(boolean isSubscribe, TcpIp_SockAddrType *RemoteAddr) {
  ASLOG(TESTSRV, ("DataNotify %s\n", isSubscribe ? "subscribed" : "unsubscribed"));
  lDataSubscribed = isSubscribe;
}

void TestService_OnMetricNotifySubscribed(boolean isSubscribe, TcpIp_SockAddrType *RemoteAddr) {
  ASLOG(TESTSRV, ("MetricNotify %s\n", isSubscribe ? "subscribed" : "unsubscribed"));
  lMetricSubscribed = isSubscribe;
}

void TestService_OnBigNotifySubscribed(boolean isSubscribe, TcpIp_SockAddrType *RemoteAddr) {
  ASLOG(TESTSRV, ("BigNotify %s\n", isSubscribe ? "subscribed" : "unsubscribed"));
  lBigSubscribed = isSubscribe;
}

/* ---- method handlers ---- */
Std_ReturnType TestService_Add(const uint32_t a, const uint32_t b, uint32_t *returnValue) {
  *returnValue = a + b;
  return E_OK;
}

Std_ReturnType TestService_Add_Async(uint32_t *returnValue) {
  return E_OK;
}

Std_ReturnType TestService_GetVersion(uint32_t *returnValue) {
  *returnValue = 42;
  return E_OK;
}

Std_ReturnType TestService_GetVersion_Async(uint32_t *returnValue) {
  return E_OK;
}

Std_ReturnType TestService_Echo(const Blob_Type *input, Blob_Type *returnEcho) {
  uint32_t copyLen = input->dataLen;
  if (copyLen > 1400) {
    copyLen = 1400;
  }
  returnEcho->dataLen = (uint8_t)copyLen;
  memcpy(returnEcho->data, input->data, copyLen);
  return E_OK;
}

Std_ReturnType TestService_Echo_Async(Blob_Type *returnEcho) {
  return E_OK;
}

Std_ReturnType TcpService_Add(const uint32_t a, const uint32_t b, uint32_t *returnValue) {
  *returnValue = a + b;
  return E_OK;
}

Std_ReturnType TcpService_Add_Async(uint32_t *returnValue) {
  return E_OK;
}

Std_ReturnType TcpService_Echo(const Blob_Type *input, Blob_Type *returnEcho) {
  uint32_t copyLen = input->dataLen;
  if (copyLen > 1400) {
    copyLen = 1400;
  }
  returnEcho->dataLen = (uint16_t)copyLen;
  memcpy(returnEcho->data, input->data, copyLen);
  return E_OK;
}

Std_ReturnType TcpService_Echo_Async(Blob_Type *returnEcho) {
  return E_OK;
}

Std_ReturnType TcpService_SendLargeTp(const BigData_Type *input, BigData_Type *returnData) {
  uint32_t n = input->bigArrLen;
  if (n > 1048576u) {
    n = 1048576u;
  }
  returnData->smallArrLen = 0u;
  returnData->midArrLen = 0u;
  returnData->bigArrLen = n;
  for (uint32_t i = 0u; i < n; i++) {
    returnData->bigArr[i] = (uint8_t)(input->bigArr[n - 1u - i] + 1u);
  }
  return E_OK;
}

Std_ReturnType TcpService_SendLargeTp_Async(BigData_Type *returnData) {
  return E_OK;
}

Std_ReturnType TestService_ProcessMetric(const Metric_Type *m, uint8_t *returnValue) {
  *returnValue = (uint8_t)(m->id + 1);
  return E_OK;
}

Std_ReturnType TestService_ProcessMetric_Async(uint8_t *returnValue) {
  return E_OK;
}

Std_ReturnType TestService_SwapMultiType(const MultiType_Type *mt, MultiType_Type *returnMt) {
  returnMt->b = mt->b + 1;
  returnMt->s = mt->s + 1;
  returnMt->l = mt->l + 1;
  returnMt->ll = mt->ll + 1;
  for (int i = 0; i < 3; i++) returnMt->sarr[i] = mt->sarr[i] + 1;
  for (int i = 0; i < 2; i++) returnMt->larr[i] = mt->larr[i] + 1;
  for (int i = 0; i < 2; i++) returnMt->llarr[i] = mt->llarr[i] + 1;
  return E_OK;
}

Std_ReturnType TestService_SwapMultiType_Async(MultiType_Type *returnMt) {
  return E_OK;
}

Std_ReturnType TestService_ForwardPacket(const Packet_Type *pkt, Packet_Type *returnPkt) {
  returnPkt->hdr.seq = pkt->hdr.seq + 1;
  returnPkt->hdr.ts = pkt->hdr.ts;
  returnPkt->hdr.src = pkt->hdr.src;
  returnPkt->payloadLen = pkt->payloadLen;
  if (returnPkt->payloadLen > 256) returnPkt->payloadLen = 256;
  memcpy(returnPkt->payload, pkt->payload, returnPkt->payloadLen);
  return E_OK;
}

Std_ReturnType TestService_ForwardPacket_Async(Packet_Type *returnPkt) {
  return E_OK;
}

Std_ReturnType TestService_ProcessOptional(const OptionalStruct_Type *opt,
                                           OptionalStruct_Type *returnOpt) {
  returnOpt->mandatory = opt->mandatory + 1;
  returnOpt->has_extra = opt->has_extra;
  if (opt->has_extra) {
    returnOpt->extra = opt->extra + 1;
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessOptional_Async(OptionalStruct_Type *returnOpt) {
  return E_OK;
}

Std_ReturnType TestService_ProcessPointList(const PointList_Type *pl, PointList_Type *returnPl) {
  returnPl->count = pl->count;
  if (returnPl->count > 8) returnPl->count = 8;
  for (int i = 0; i < returnPl->count; i++) {
    returnPl->points[i].x = pl->points[i].x + 1;
    returnPl->points[i].y = pl->points[i].y + 1;
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessPointList_Async(PointList_Type *returnPl) {
  return E_OK;
}

Std_ReturnType TestService_ProcessPointListVar(const PointListVar_Type *plv,
                                                PointListVar_Type *returnPlv) {
  /* STRUCT_ARRAY with variable_array => dataLenOffset != 0
   * This covers SomeIpXf_SetLenghtIfhave STRUCT_ARRAY branch */
  uint8_t n = plv->pointsLen;
  if (n > 8) n = 8;
  returnPlv->pointsLen = n;
  for (uint8_t i = 0; i < n; i++) {
    returnPlv->points[i].x = (uint16_t)(plv->points[i].x + 1);
    returnPlv->points[i].y = (uint16_t)(plv->points[i].y + 1);
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessPointListVar_Async(PointListVar_Type *returnPlv) {
  return E_OK;
}

Std_ReturnType TestService_GetShort(uint16_t *returnValue) {
  *returnValue = 0xBEEF;
  return E_OK;
}

Std_ReturnType TestService_GetShort_Async(uint16_t *returnValue) {
  return E_OK;
}

Std_ReturnType TestService_GetLongLong(uint64_t *returnValue) {
  *returnValue = 0x0123456789ABCDEFULL;
  return E_OK;
}

Std_ReturnType TestService_GetLongLong_Async(uint64_t *returnValue) {
  return E_OK;
}

Std_ReturnType TestService_ProcessOptionalAll(const OptionalAll_Type *oa, OptionalAll_Type *returnOa) {
  returnOa->base = oa->base + 1;
  returnOa->has_optByte = oa->has_optByte;
  if (oa->has_optByte) {
    returnOa->optByte = (uint8_t)(oa->optByte + 1);
  }
  returnOa->has_optShort = oa->has_optShort;
  if (oa->has_optShort) {
    returnOa->optShort = (uint16_t)(oa->optShort + 1);
  }
  returnOa->has_optLong = oa->has_optLong;
  if (oa->has_optLong) {
    returnOa->optLong = oa->optLong + 1;
  }
  returnOa->has_optLongLong = oa->has_optLongLong;
  if (oa->has_optLongLong) {
    returnOa->optLongLong = oa->optLongLong + 1;
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessOptionalAll_Async(OptionalAll_Type *returnOa) {
  return E_OK;
}

Std_ReturnType TestService_ProcessVariableArrays(const VariableArrays_Type *va,
                                                  VariableArrays_Type *returnVa) {
  uint16_t n;
  n = va->byteArrLen;
  if (n > 128) n = 128;
  returnVa->byteArrLen = n;
  for (uint16_t i = 0; i < n; i++) {
    returnVa->byteArr[i] = (uint8_t)(va->byteArr[n - 1 - i] + 1);
  }
  n = va->shortArrLen;
  if (n > 64) n = 64;
  returnVa->shortArrLen = n;
  for (uint16_t i = 0; i < n; i++) {
    returnVa->shortArr[i] = (uint16_t)(va->shortArr[n - 1 - i] + 1);
  }
  n = va->longArrLen;
  if (n > 32) n = 32;
  returnVa->longArrLen = n;
  for (uint16_t i = 0; i < n; i++) {
    returnVa->longArr[i] = va->longArr[n - 1 - i] + 1;
  }
  n = va->llArrLen;
  if (n > 16) n = 16;
  returnVa->llArrLen = n;
  for (uint16_t i = 0; i < n; i++) {
    returnVa->llArr[i] = va->llArr[n - 1 - i] + 1;
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessVariableArrays_Async(VariableArrays_Type *returnVa) {
  return E_OK;
}

Std_ReturnType TestService_ProcessComplex(const ComplexStruct_Type *cs,
                                           ComplexStruct_Type *returnCs) {
  returnCs->id = (uint16_t)(cs->id + 1);
  returnCs->nameLen = cs->nameLen;
  if (returnCs->nameLen > 32) returnCs->nameLen = 32;
  for (uint16_t i = 0; i < returnCs->nameLen; i++) {
    returnCs->name[i] = (uint8_t)(cs->name[i] + 1);
  }
  returnCs->has_optValue = cs->has_optValue;
  if (cs->has_optValue) {
    returnCs->optValue = cs->optValue + 1;
  }
  returnCs->has_optCount = cs->has_optCount;
  if (cs->has_optCount) {
    returnCs->optCount = (uint16_t)(cs->optCount + 1);
  }
  returnCs->has_optFlag = cs->has_optFlag;
  if (cs->has_optFlag) {
    returnCs->optFlag = (uint8_t)(cs->optFlag + 1);
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessComplex_Async(ComplexStruct_Type *returnCs) {
  return E_OK;
}

Std_ReturnType TestService_ProcessBigData(const BigData_Type *bd, BigData_Type *returnBd) {
  uint16_t n;
  uint32_t k;
  /* smallArr: dataSize=200 < 256 => uint8 dataLen branch */
  n = bd->smallArrLen;
  if (n > 200) n = 200;
  returnBd->smallArrLen = (uint8_t)n;
  for (uint16_t i = 0; i < n; i++) {
    returnBd->smallArr[i] = (uint8_t)(bd->smallArr[n - 1 - i] + 1);
  }
  /* midArr: dataSize=2000 < 65536 => uint16 dataLen branch */
  n = bd->midArrLen;
  if (n > 2000) n = 2000;
  returnBd->midArrLen = (uint16_t)n;
  for (uint16_t i = 0; i < n; i++) {
    returnBd->midArr[i] = (uint8_t)(bd->midArr[n - 1 - i] + 1);
  }
  /* bigArr: dataSize=1M >= 65536 => uint32 dataLen branch */
  k = bd->bigArrLen;
  if (k > 1048576) k = 1048576;
  returnBd->bigArrLen = k;
  for (uint32_t i = 0; i < k; i++) {
    returnBd->bigArr[i] = (uint8_t)(bd->bigArr[k - 1 - i] + 1);
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessBigData_Async(BigData_Type *returnBd) {
  return E_OK;
}

Std_ReturnType TestService_ProcessTaggedBigData(const TaggedBigData_Type *tbd,
                                                 TaggedBigData_Type *returnTbd) {
  returnTbd->base = tbd->base + 1;
  /* optMidArr: sizeOfDataLengthField=2 => GetTag 0x6000 branch */
  returnTbd->has_optMidArr = tbd->has_optMidArr;
  if (tbd->has_optMidArr) {
    uint16_t n = tbd->optMidArrLen;
    if (n > 2000) n = 2000;
    returnTbd->optMidArrLen = n;
    for (uint16_t i = 0; i < n; i++) {
      returnTbd->optMidArr[i] = (uint8_t)(tbd->optMidArr[n - 1 - i] + 1);
    }
  }
  /* optBigArr: sizeOfDataLengthField=4 => GetTag 0x7000 branch */
  returnTbd->has_optBigArr = tbd->has_optBigArr;
  if (tbd->has_optBigArr) {
    uint32_t n = tbd->optBigArrLen;
    if (n > 65536) n = 65536;
    returnTbd->optBigArrLen = n;
    for (uint32_t i = 0; i < n; i++) {
      returnTbd->optBigArr[i] = (uint8_t)(tbd->optBigArr[n - 1 - i] + 1);
    }
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessTaggedBigData_Async(TaggedBigData_Type *returnTbd) {
  return E_OK;
}

Std_ReturnType TestService_ProcessWrongVersion(uint32_t mode, WrongVersionBlob_Type *returnWvb) {
  /*
   * mode=0: normal, arrLen=4 (<=max 4) -> client decode OK (E_OK path)
   * mode=1: arrLen=10 (> max 4 in Cfg: dataSize = 4 bytes)
   *         => encoder writes length 10, client SomeIpXf_DecodeStruct reads
   *            dataSize=10 > dataElement->dataSize=4
   *            => E_SER_WRONG_INTERFACE_VERSION branch hit
   *         => client returns ercd = E_NOT_OK (decode failed)
   */
  memset(returnWvb, 0, sizeof(*returnWvb));
  returnWvb->has_arr = TRUE;
  /* Fill the 4-byte backing array with data so encoder doesn't read garbage */
  returnWvb->arr[0] = 0x11;
  returnWvb->arr[1] = 0x22;
  returnWvb->arr[2] = 0x33;
  returnWvb->arr[3] = 0x44;
  if (0 == mode) {
    returnWvb->arrLen = 4; /* valid: within dataSize=4 */
  } else {
    /*
     * Purposely set length > max capacity (4) but still small enough to
     * fit into the generated Response buffer (12 bytes payload).
     * Required encoding space: struct_len(1) + tag(2) + data_len(1) + N(data)
     *   = 4 + N <= 12 => N <= 8.
     * With arrLen=8, encoder writes length=8, the data portion
     *   reads 4 bytes from arr[] + 4 bytes trailing C-struct memory
     *   (static data, safe to read). Client decoder compares received
     *   dataSize=8 > dataElement->dataSize=4 =>
     *   -E_SER_WRONG_INTERFACE_VERSION (the branch we want to hit).
     */
    returnWvb->arrLen = 8;
  }
  return E_OK;
}

Std_ReturnType TestService_ProcessWrongVersion_Async(WrongVersionBlob_Type *returnWvb) {
  return E_OK;
}

/* NotifyBusy: fire a long TP event (BigNotify, > SOMEIP_SF_MAX) twice in a row.
 * The 1st notification starts segmented TX and returns E_OK; while that TP TX is
 * still ongoing the 2nd notification for the same event must be rejected with
 * SOMEIP_E_BUSY (@SWS_SomeIpTp_00016, @PRS_SOMEIP_00750). The 2nd return code is
 * reported back to the client so the gtest can assert it. */
Std_ReturnType TestService_NotifyBusy(uint32_t *returnValue) {
  static BigNotify_Type bigEvt;
  static boolean bigInited = FALSE;
  Std_ReturnType r1;
  Std_ReturnType r2;
  if (FALSE == bigInited) {
    bigEvt.dataLen = 2000; /* serialized 2002 + 4 = 2006 > SOMEIP_SF_MAX => TP */
    memset(bigEvt.data, 0x5A, sizeof(bigEvt.data));
    bigInited = TRUE;
  }
  r1 = TestService_SendBigNotify(&bigEvt); /* starts long TP TX, expect E_OK */
  r2 = TestService_SendBigNotify(&bigEvt); /* 2nd while 1st ongoing => SOMEIP_E_BUSY */
  ASLOG(TESTSRV, ("NotifyBusy: 1st=%d 2nd=%d\n", (int)r1, (int)r2));
  *returnValue = (uint32_t)r2;
  return E_OK;
}

Std_ReturnType TestService_NotifyBusy_Async(uint32_t *returnValue) {
  return E_OK;
}

/* ---- field get/set handlers ---- */
Std_ReturnType TestService_GetCounter(uint32_t *field) {
  *field = ++lCounter;
  return E_OK;
}

Std_ReturnType TestService_GetCounter_Async(uint32_t *field) {
  return E_OK;
}

Std_ReturnType TestService_SetMode(uint32_t *field) {
  lMode = *field;
  return E_OK;
}

Std_ReturnType TestService_SetMode_Async(uint32_t *field) {
  return E_OK;
}

Std_ReturnType TestService_GetConfig(uint32_t *field) {
  *field = lConfig;
  return E_OK;
}

Std_ReturnType TestService_GetConfig_Async(uint32_t *field) {
  return E_OK;
}

Std_ReturnType TestService_SetConfig(uint32_t *field) {
  lConfig = *field;
  return E_OK;
}

Std_ReturnType TestService_SetConfig_Async(uint32_t *field) {
  return E_OK;
}

Std_ReturnType TestService_GetStatus(MultiType_Type *field) {
  memcpy(field, &lStatus, sizeof(MultiType_Type));
  return E_OK;
}

Std_ReturnType TestService_GetStatus_Async(MultiType_Type *field) {
  return E_OK;
}

Std_ReturnType TestService_SetStatus(MultiType_Type *field) {
  memcpy(&lStatus, field, sizeof(MultiType_Type));
  return E_OK;
}

Std_ReturnType TestService_SetStatus_Async(MultiType_Type *field) {
  return E_OK;
}

/* ---- periodic event/field notification ---- */
static void TestServiceNotify(void) {
  if (lTickSubscribed) {
    lTickCount++;
    (void)TestService_SendTick(lTickCount);
  }
  if (lDataSubscribed) {
    Blob_Type blob;
    blob.dataLen = 64;
    memset(blob.data, (uint8_t)(lTickCount & 0xFF), 64);
    (void)TestService_SendDataNotify(&blob);
  }
  if (lMetricSubscribed) {
    Metric_Type m;
    m.id = (uint8_t)(lTickCount & 0xFF);
    m.value = lTickCount * 1000ULL;
    m.flags[0] = 1;
    m.flags[1] = 2;
    m.flags[2] = 3;
    m.flags[3] = 4;
    (void)TestService_SendMetricNotify(&m);
  }
}

int main(int argc, char *argv[]) {
  setvbuf(stdout, NULL, _IONBF, 0);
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

  TestService_OfferService();
  TcpService_OfferService();

  Std_TimerStart(&timer10ms);
  Std_TimerStart(&timer1s);

  for (;;) {
    if (lLifeSeconds >= SERVER_TIMEOUT_SEC) {
      break;
    }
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
    if (Std_GetTimerElapsedTime(&timer1s) >= 1000000) {
      Std_TimerStart(&timer1s);
      lLifeSeconds++;
      TestServiceNotify();
    }
  }

  return 0;
}
