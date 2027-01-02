/**
 * SSAS - Simple Smart Automotive Software
 *
 * Static test configuration for gtest_CanTSyn.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "CanTSyn_Cfg.h"
#include "CanTSyn_Priv.h"
#include "CanTSyn.h"
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static const uint8_t CanTSyn_SyncDataIds[CANTSYN_DATA_ID_LIST_SIZE] = {
  0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u,
};

static const uint8_t CanTSyn_FupDataIds[CANTSYN_DATA_ID_LIST_SIZE] = {
  16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u, 24u, 25u, 26u, 27u, 28u, 29u, 30u, 31u,
};

static CanTSyn_MasterContextType CanTSyn_MasterContext0;
static CanTSyn_MasterContextType CanTSyn_MasterContext6;
static CanTSyn_MasterContextType CanTSyn_MasterContext7;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext1;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext2;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext3;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext4;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext5;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext8;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext9;
static CanTSyn_SlaveContextType CanTSyn_SlaveContext11;

static const CanTSyn_GlobalTimeMasterType CanTSyn_Master0 = {
  4u, /* CyclicMsgResumeTime */
  2u, /* GlobalTimeDebounceTime */
  3u, /* GlobalTimeTxPeriod */
  0u, /* TxPduId */
  3u, /* TxConfirmationTimeout */
  1u, /* SyncTransmissionsPerCycle */
  CanTSyn_SyncDataIds,
  CanTSyn_FupDataIds,
  TRUE, /* GlobalTimeTxCrcSecured */
  TRUE, /* ImmediateTimeSync */
  FALSE,
};

static const CanTSyn_GlobalTimeMasterType CanTSyn_Master6 = {
  0u,      /* CyclicMsgResumeTime */
  0u,      /* GlobalTimeDebounceTime */
  0xFFFFu, /* GlobalTimeTxPeriod: cyclic disabled in test */
  6u,      /* TxPduId */
  3u,      /* TxConfirmationTimeout */
  0u,      /* SyncTransmissionsPerCycle */
  CanTSyn_SyncDataIds,
  CanTSyn_FupDataIds,
  FALSE, /* GlobalTimeTxCrcSecured */
  TRUE,  /* ImmediateTimeSync */
  FALSE,
};

static const CanTSyn_GlobalTimeMasterType CanTSyn_Master7 = {
  0u,      /* CyclicMsgResumeTime */
  0u,      /* GlobalTimeDebounceTime */
  0xFFFFu, /* GlobalTimeTxPeriod */
  7u,      /* TxPduId */
  3u,      /* TxConfirmationTimeout */
  1u,      /* SyncTransmissionsPerCycle */
  CanTSyn_SyncDataIds,
  CanTSyn_FupDataIds,
  FALSE, /* GlobalTimeTxCrcSecured */
  TRUE,  /* ImmediateTimeSync */
  FALSE,
};

static CanTSyn_MasterContextType CanTSyn_MasterContext10;

static const CanTSyn_GlobalTimeMasterType CanTSyn_Master10 = {
  4u,  /* CyclicMsgResumeTime */
  0u,  /* GlobalTimeDebounceTime: hold-off timing is directly observable */
  2u,  /* GlobalTimeTxPeriod */
  10u, /* TxPduId */
  5u,  /* TxConfirmationTimeout */
  0u,  /* SyncTransmissionsPerCycle: unlimited */
  CanTSyn_SyncDataIds,
  CanTSyn_FupDataIds,
  FALSE, /* GlobalTimeTxCrcSecured */
  TRUE,  /* ImmediateTimeSync */
  FALSE,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveIgnored = {
  2u, /* GlobalTimeFollowUpTimeout */
  0u, /* GlobalTimeMinMsgGap */
  3u, /* GlobalTimeSequenceCounterJumpWidth */
  0u, /* GlobalTimeSequenceCounterHysteresis */
  0u, /* GlobalTimeRxDebounceTime */
  CANTSYN_CRC_IGNORED,
  FALSE,
  CanTSyn_SyncDataIds,
  CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveValidated = {
  2u, 1u, 3u, 0u, 0u, CANTSYN_CRC_VALIDATED, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveNotValidated = {
  2u, 1u, 3u, 0u, 0u, CANTSYN_CRC_NOT_VALIDATED, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveOptional = {
  2u, 1u, 3u, 0u, 0u, CANTSYN_CRC_OPTIONAL, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveExtended = {
  2u, 1u, 3u, 0u, 0u, CANTSYN_CRC_IGNORED, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveNoJumpCheck = {
  2u, 1u, 0u, 0u, 0u, CANTSYN_CRC_IGNORED, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveHysteresis = {
  3u, 1u, 3u, 1u, 0u, CANTSYN_CRC_IGNORED, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

static const CanTSyn_GlobalTimeSlaveType CanTSyn_SlaveDebounce = {
  3u, 0u, 3u, 0u, 2u, CANTSYN_CRC_IGNORED, FALSE, CanTSyn_SyncDataIds, CanTSyn_FupDataIds,
};

#define CANTSYN_DOMAIN_MASTER(id_, ctx_, cfg_, tb_, ext_)                                          \
  {{{&(ctx_), &(cfg_)}}, FALSE, (id_), 0u, 0u, (ext_), (tb_), CANTSYN_MASTER}

#define CANTSYN_DOMAIN_SLAVE(id_, ctx_, cfg_, tb_, ext_)                                           \
  {{{&(ctx_), &(cfg_)}}, FALSE, (id_), 0u, 0u, (ext_), (tb_), CANTSYN_SLAVE}

static const CanTSyn_GlobalTimeDomainType CanTSyn_GlobalTimeDomains[12] = {
  CANTSYN_DOMAIN_MASTER(0u, CanTSyn_MasterContext0, CanTSyn_Master0, 0u, FALSE),
  CANTSYN_DOMAIN_SLAVE(1u, CanTSyn_SlaveContext1, CanTSyn_SlaveIgnored, 1u, FALSE),
  CANTSYN_DOMAIN_SLAVE(2u, CanTSyn_SlaveContext2, CanTSyn_SlaveValidated, 2u, FALSE),
  CANTSYN_DOMAIN_SLAVE(3u, CanTSyn_SlaveContext3, CanTSyn_SlaveNotValidated, 3u, FALSE),
  CANTSYN_DOMAIN_SLAVE(4u, CanTSyn_SlaveContext4, CanTSyn_SlaveOptional, 4u, FALSE),
  CANTSYN_DOMAIN_SLAVE(5u, CanTSyn_SlaveContext5, CanTSyn_SlaveExtended, 5u, TRUE),
  CANTSYN_DOMAIN_MASTER(6u, CanTSyn_MasterContext6, CanTSyn_Master6, 6u, TRUE),
  CANTSYN_DOMAIN_MASTER(7u, CanTSyn_MasterContext7, CanTSyn_Master7, 7u, FALSE),
  CANTSYN_DOMAIN_SLAVE(8u, CanTSyn_SlaveContext8, CanTSyn_SlaveNoJumpCheck, 8u, FALSE),
  CANTSYN_DOMAIN_SLAVE(9u, CanTSyn_SlaveContext9, CanTSyn_SlaveHysteresis, 9u, FALSE),
  CANTSYN_DOMAIN_MASTER(10u, CanTSyn_MasterContext10, CanTSyn_Master10, 10u, FALSE),
  CANTSYN_DOMAIN_SLAVE(11u, CanTSyn_SlaveContext11, CanTSyn_SlaveDebounce, 11u, FALSE),
};

static const uint8_t CanTSyn_ControllerIdToDomainIdMap[] = {
  0u,    /* ControllerId 0 -> domain 0 */
  6u,    /* ControllerId 1 -> domain 6 */
  7u,    /* ControllerId 2 -> domain 7 */
  10u,   /* ControllerId 3 -> domain 10 */
  0xFFu, /* ControllerId 4 -> no master domain */
};

const CanTSyn_ConfigType CanTSyn_Config = {
  CanTSyn_GlobalTimeDomains,
  CanTSyn_ControllerIdToDomainIdMap,
  ARRAY_SIZE(CanTSyn_GlobalTimeDomains),
  ARRAY_SIZE(CanTSyn_ControllerIdToDomainIdMap),
};
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
