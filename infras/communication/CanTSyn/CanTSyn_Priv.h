/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2023 Parai Wang <parai@foxmail.com>
 *
 * ref: https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TimeSyncOverCAN.pdf
 */
#ifndef CANTSYN_PRIV_H
#define CANTSYN_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Types.h"
#include "ComStack_Types.h"
#include "StbM.h"
/* ================================ [ MACROS    ] ============================================== */
#define DET_THIS_MODULE_ID MODULE_ID_CANTSYN

#define CANTSYN_DATA_ID_LIST_SIZE 16u

#define CANTSYN_CRC_IGNORED ((CanTSyn_RxCrcValidatedType)0x00)
#define CANTSYN_CRC_NOT_VALIDATED ((CanTSyn_RxCrcValidatedType)0x01)
#define CANTSYN_CRC_OPTIONAL ((CanTSyn_RxCrcValidatedType)0x02)
#define CANTSYN_CRC_VALIDATED ((CanTSyn_RxCrcValidatedType)0x03)

#define CANTSYN_MASTER ((CanTSyn_DomainTypeType)0x00)
#define CANTSYN_SLAVE ((CanTSyn_DomainTypeType)0x01)

/* @SWS_CanTSyn_00015 */
#define CANTSYN_SYNC_NO_CRC 0x10
/* @SWS_CanTSyn_00016 */
#define CANTSYN_FUP_NO_CRC 0x18
/* @SWS_CanTSyn_00017 */
#define CANTSYN_SYNC_WITH_CRC 0x20
/* @SWS_CanTSyn_00018 */
#define CANTSYN_FUP_WITH_CRC 0x28
/* @SWS_CanTSyn_00126 */
#define CANTSYN_OFS_NO_CRC 0x34
/* @SWS_CanTSyn_00127 */
#define CANTSYN_OFNS_NO_CRC 0x3C
/* @SWS_CanTSyn_00128 */
#define CANTSYN_OFS_WITH_CRC 0x44
/* @SWS_CanTSyn_00129 */
#define CANTSYN_OFNS_WITH_CRC 0x4C
/* @SWS_CanTSyn_00111 */
#define CANTSYN_EXT_OFS_NO_CRC 0x54
/* @SWS_CanTSyn_00112 */
#define CANTSYN_EXT_OFS_WITH_CRC 0x64

#define CANTSYN_SLAVE_IDLE ((CanTSync_SlaveStateType)0x00)
#define CANTSYN_SLAVE_SYNC ((CanTSync_SlaveStateType)0x01)

#define CANTSYN_MASTER_IDLE ((CanTSync_MasterStateType)0x00)
#define CANTSYN_MASTER_SYNC ((CanTSync_MasterStateType)0x01)
#define CANTSYN_MASTER_SYNCED ((CanTSync_MasterStateType)0x02)
#define CANTSYN_MASTER_FUP ((CanTSync_MasterStateType)0x03)
#define CANTSYN_MASTER_FUPED ((CanTSync_MasterStateType)0x04)
#define CANTSYN_MASTER_TIMEOUT ((CanTSync_MasterStateType)0x05)
/* @SWS_CanTSyn_00043, @SWS_CanTSyn_00044: TX_OFF suspends all master activity */
#define CANTSYN_MASTER_SUSPEND ((CanTSync_MasterStateType)0x06)
/* @SWS_CanTSyn_00120: remember an immediate SYNC until its confirmation, so
 * cyclicMsgResumeCounter is started only after a successful transmission */
#define CANTSYN_MASTER_SYNC_IMMEDIATE ((CanTSync_MasterStateType)0x07)
#define CANTSYN_MASTER_SYNCED_IMMEDIATE ((CanTSync_MasterStateType)0x08)

/* ================================ [ TYPES     ] ============================================== */
typedef uint8_t CanTSyn_RxCrcValidatedType; /* @ECUC_CanTSyn_00021 */

typedef uint8_t CanTSyn_DomainTypeType;

/* @ECUC_CanTSyn_00009 */
typedef struct {
  PduIdType ConfirmationHandleId;
  PduIdType GlobalTimePduRef;
} CanTSyn_GlobalTimeMasterPduType;

/* @ECUC_CanTSyn_00007 */
typedef struct {
  uint16_t CyclicMsgResumeTime;    /* @ECUC_CanTSyn_00044: in ms */
  uint16_t GlobalTimeDebounceTime; /* @ECUC_CanTSyn_00045: in ms */
  uint16_t GlobalTimeTxPeriod;     /* @ECUC_CanTSyn_00017: in ms */
  PduIdType TxPduId;
  uint16_t TxConfirmationTimeout;    /* 2 seconds, expressed in main cycles */
  uint8_t SyncTransmissionsPerCycle; /* @SWS_CanTSyn_00228 - 00230, 0: unlimited */
  const uint8_t *SyncDataIdList;     /* @SWS_CanTSyn_00054: [16] */
  const uint8_t *FupDataIdList;      /* @SWS_CanTSyn_00054: [16] */
  boolean GlobalTimeTxCrcSecured;    /* @ECUC_CanTSyn_00015: if true crc supported else not*/
  boolean ImmediateTimeSync;         /* @ECUC_CanTSyn_00043 */
  boolean TxTmacCalculated;          /* @ECUC_CanTSyn_00047: if true TMAC calculated else not */
} CanTSyn_GlobalTimeMasterType;

/* @ECUC_CanTSyn_00012 */
typedef struct {
  uint16_t GlobalTimeFollowUpTimeout;          /* @ECUC_CanTSyn_00006: in ms */
  uint16_t GlobalTimeMinMsgGap;                /* minimum gap between SYNC messages */
  uint8_t GlobalTimeSequenceCounterJumpWidth;  /* @SWS_CanTSyn_00221 - 00223 */
  uint8_t GlobalTimeSequenceCounterHysteresis; /* @SWS_CanTSyn_00227 */
  uint16_t GlobalTimeRxDebounceTime;           /* @SWS_CanTSyn_00183 */
  uint8_t RxCrcValidated;
  boolean RxTmacValidated;       /* @ECUC_CanTSyn_00048: if true TMAC validated else not */
  const uint8_t *SyncDataIdList; /* @SWS_CanTSyn_00084: [16] */
  const uint8_t *FupDataIdList;  /* @SWS_CanTSyn_00084: [16] */
} CanTSyn_GlobalTimeSlaveType;

typedef uint8_t CanTSync_MasterStateType;

typedef struct {
  uint32_t T0GlobalTimeNs;
  StbM_VirtualLocalTimeType T0r;
  StbM_VirtualLocalTimeType T1r;
  uint16_t Timer;
  uint16_t DebounceCounter;
  uint16_t TxTimeout;
  uint16_t CyclicMsgResumeCounter;
  CanTSync_MasterStateType State;
  uint8_t TimeBaseUpdateCounter;
  uint8_t SC;
  boolean T0SyncToGateway;
} CanTSyn_MasterContextType;

typedef uint8_t CanTSync_SlaveStateType;

typedef struct {
  uint32_t St0r;                 /* @SWS_CanTSyn_00145, @SWS_CanTSyn_00148: T0 for TGRx */
  StbM_VirtualLocalTimeType T2r; /* @SWS_CanTSyn_00146 - 00148: Rx tuple VLT */
  uint16_t Timer;                /* @SWS_CanTSyn_00063: FUP reception timeout */
  uint8_t SC;                    /* @SWS_CanTSyn_00076, @SWS_CanTSyn_00221 - 00227 */
  uint8_t UserByte0;             /* @SWS_CanTSyn_00011, @SWS_CanTSyn_00014 */
  uint8_t UserByte1;             /* @SWS_CanTSyn_00011, @SWS_CanTSyn_00014 */
  uint8_t HysteresisCounter;     /* @SWS_CanTSyn_00226, @SWS_CanTSyn_00227 */
  uint16_t RxDebounceCounter;    /* @SWS_CanTSyn_00183: RX frame debounce */
  boolean FirstInTimeout;        /* @SWS_CanTSyn_00224 - 00226 */
  CanTSync_SlaveStateType State; /* @SWS_CanTSyn_00063, @SWS_CanTSyn_00182 */
} CanTSyn_SlaveContextType;

/* @ECUC_CanTSyn_00004  */
typedef struct {
  union {
    struct {
      void *Context;
      const void *Config;
    } V;
    struct {
      CanTSyn_MasterContextType *Context;
      const CanTSyn_GlobalTimeMasterType *Master;
    } M;
    struct {
      CanTSyn_SlaveContextType *Context;
      const CanTSyn_GlobalTimeSlaveType *Slave;
    } S;
  } U;
  boolean EnableTimeValidation;                          /* @ECUC_CanTSyn_00051  */
  uint8_t GlobalTimeDomainId;                            /* @ECUC_CanTSyn_00005: range 0 .. 31 */
  uint8_t GlobalTimeNetworkSegmentId;                    /* @ECUC_CanTSyn_00052 */
  uint8_t GlobalTimeSecureTmacLength;                    /* @ECUC_CanTSyn_00046: range 0 .. 16 */
  boolean UseExtendedMsgFormat;                          /* @ECUC_CanTSyn_00042 */
  StbM_SynchronizedTimeBaseType SynchronizedTimeBaseRef; /* @ECUC_CanTSyn_00022 */
  CanTSyn_DomainTypeType DomainType;
} CanTSyn_GlobalTimeDomainType;

struct CanTSyn_Config_s {
  const CanTSyn_GlobalTimeDomainType *GlobalTimeDomains;
  const uint8_t *ControllerIdToDomainIdMap; /* 0xFF: no master domain on the controller */
  uint8_t NumOfGlobalTimeDomains;
  uint8_t NumOfControllerIds;
};

/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */

#endif /* CANTSYN_PRIV_H */
