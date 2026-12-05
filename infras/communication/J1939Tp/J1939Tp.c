/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2024 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of a Transport Layer for SAE J1939 AUTOSAR CP R23-11
 * ref: CAN: SAE-J1939-21-2006
 * ref: CAN-FD: SAE J1939-22_202107.pdf
 * ref: Figure A1 - RTS/CTS data transfer without errors
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "J1939Tp.h"
#include "J1939Tp_Priv.h"
#include "J1939Tp_Cfg.h"
#include "PduR_J1939Tp.h"
#include "CanIf.h"

#include "Std_Debug.h"

#include "Det.h"
#include <string.h>
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_J1939TP 0u
#define AS_LOG_J1939TPI 0u
#define AS_LOG_J1939TPE 3

#ifdef J1939TP_USE_PB_CONFIG
#define J1939TP_CONFIG j1939tpConfig
#else
#define J1939TP_CONFIG (&J1939Tp_Config)
#endif

#ifdef J1939TP_FIX_LINK_LAYER_DATA_LENGTH
#define J1939Tp_GetDL(len, LinkLayerDataLength) LinkLayerDataLength
#endif

#define J1939TpIsFd(config) (config->LinkLayerDataLength > 8u)
#define J1939TP_RX_PG_INDEX_NONE 0xFFFFu
#define J1939TP_TX_PG_INDEX_NONE 0xFFFFu

#define J1939TP_CM_RTS 16u
#define J1939TP_CM_CTS 17u
#define J1939TP_CM_EOMA 19u
#define J1939TP_CM_BAM 32u
#define J1939TP_CM_ABORT 0xFFu

#define DT_DATA_SIZE (config->LinkLayerDataLength - 1u)
#define J1939TpNumDtPackets(s) (((s) + DT_DATA_SIZE - 1u) / DT_DATA_SIZE)

#define J1939TP_NUM_OF_DT_PACKETS J1939TpNumDtPackets(config->Context->TpSduLength)

#define J1939TP_FD_CM_RTS ((config->S << 4) | 0u)
#define J1939TP_FD_CM_CTS ((config->S << 4) | 1u)
#define J1939TP_FD_CM_EOMS ((config->S << 4) | 2u)
#define J1939TP_FD_CM_EOMA ((config->S << 4) | 3u)
#define J1939TP_FD_CM_BAM ((config->S << 4) | 4u)
#define J1939TP_FD_CM_ABORT ((config->S << 4) | 15u)
#define J1939TP_FD_DTFI ((config->S << 4) | 0u)

#define FD_DT_DATA_SIZE (config->LinkLayerDataLength - 4u)
#define J1939TpNumFdDtPackets(s) (((s) + FD_DT_DATA_SIZE - 1u) / FD_DT_DATA_SIZE)
#define J1939TP_NUM_OF_FD_DT_PACKETS J1939TpNumFdDtPackets(config->Context->TpSduLength)

/* Already in one or more connection managed sessions and cannot support another. */
#define J1939TP_ABORT_REASON_BUSY 1u

/* System resources were needed for another task so this connection managed session was terminated.
 */
#define J1939TP_ABORT_REASON_OUT_OF_RESOURCE 2u

/* A timeout occurred and this is the connection abort to close the session */
#define J1939TP_ABORT_REASON_TIMEOUT 3u

/* CTS messages received when data transfer is in progress */
#define J1939TP_ABORT_REASON_CTS_DURING_DATA 4u

/* Bad sequence/segment number (software cannot recover) */
#define J1939TP_ABORT_REASON_BAD_SEQUENCE_NUMBER 7u

/* J1939-21 Table 7: SNA (not available), used when retry support is disabled */
#define J1939TP_ABORT_REASON_SNA 255u

/* Total Message Size exceeds system resources */
#define J1939TP_ABORT_REASON_MESSAGE_TOO_BIG 9u

/* Assurance Data does not match expected value (software cannot recover) */
#define J1939TP_ABORT_REASON_ASSURANCE_DATA_NOT_MATCH 10u

/* Assurance Data not received (if required) */
#define J1939TP_ABORT_REASON_ASSURANCE_DATA_MISSING 11u
/* ================================ [ TYPES     ] ============================================== */
enum {
  J1939TP_IDLE = 0,
  J1939TP_RESEND_DIRECT_PG,
  J1939TP_RESEND_CM_RTS,
  J1939TP_RESEND_CM_BAM,
  J1939TP_RESEND_CM_ABORT,
  J1939TP_WAIT_DT_STMIN_TIMEOUT,
  J1939TP_RESEND_DT,
  J1939TP_RESEND_CM_EOMS,
  J1939TP_RESEND_CM_CTS,
  J1939TP_RESEND_CM_EMOA,
  J1939TP_WAIT_DIRECT_PG_TX_COMPLETED,
  J1939TP_WAIT_CM_RTS_TX_COMPLETED,
  J1939TP_WAIT_CM_BAM_TX_COMPLETED,
  J1939TP_WAIT_CM_ABORT_TX_COMPLETED,
  J1939TP_WAIT_DT_TX_COMPLETED,
  J1939TP_WAIT_CM_EOMS_TX_COMPLETED,
  J1939TP_WAIT_CM_CTS_RX,
  J1939TP_WAIT_END_OF_MSG_ACK_RX,
  J1939TP_WAIT_CM_CTS_TX_COMPLETED,
  J1939TP_WAIT_CM_EOMA_TX_COMPLETED,
  J1939TP_WAIT_DT_RX,
  J1939TP_WAIT_CM_EOMS_RX,
};
/* ================================ [ DECLARES  ] ============================================== */
extern const J1939Tp_ConfigType J1939Tp_Config;
/* ================================ [ DATAS     ] ============================================== */
#ifndef J1939TP_FIX_LINK_LAYER_DATA_LENGTH
static const PduLengthType lLinkLayerDataLengths[] = {8u, 12u, 16u, 20u, 24u, 32u, 48u};
#endif
#ifdef J1939TP_USE_PB_CONFIG
static const J1939Tp_ConfigType *j1939tpConfig = NULL;
#endif
/* ================================ [ LOCALS    ] ============================================== */
#ifndef J1939TP_FIX_LINK_LAYER_DATA_LENGTH
static PduLengthType J1939Tp_GetDL(PduLengthType len, PduLengthType linkLayerDataLength) {
  PduLengthType dl = linkLayerDataLength;
  PduLengthType i;

  for (i = 0u; i < ARRAY_SIZE(lLinkLayerDataLengths); i++) {
    if (len <= lLinkLayerDataLengths[i]) {
      dl = lLinkLayerDataLengths[i];
      break;
    }
  }
  return dl;
}
#endif

/* J1939-22 Table 11 defines reason 7 for a bad segment number, while
 * J1939-21 Table 7 leaves 4..250 to SAE assignment; AUTOSAR R23-11 requires
 * reason 255 (SNA) for classic TP when retry support is disabled. */
static uint8_t J1939Tp_SequenceAbortReason(boolean fd) {
  uint8_t reason;

  if (TRUE == fd) {
    reason = J1939TP_ABORT_REASON_BAD_SEQUENCE_NUMBER;
  } else {
    reason = J1939TP_ABORT_REASON_SNA;
  }

  return reason;
}

static void J1939Tp_TxResetToIdle(const J1939Tp_TxChannelType *config) {
  (void)memset(config->Context, 0u, sizeof(J1939Tp_TxChannelContextType));
  config->Context->PgIndex = J1939TP_TX_PG_INDEX_NONE;
}

static void J1939Tp_RxResetToIdle(const J1939Tp_RxChannelType *config) {
  (void)memset(config->Context, 0u, sizeof(J1939Tp_RxChannelContextType));
  config->Context->PgIndex = J1939TP_RX_PG_INDEX_NONE;
}

/* Resolve the PG announced in TP.CM to its configured RxPg index. AUTOSAR
 * identifies the N-SDU by an exact PGN match; an unknown PGN is an error and
 * must not change the TP state. */
static boolean J1939Tp_FindRxPg(const J1939Tp_RxChannelType *config, uint32_t pgPGN,
                                uint16_t *pgIndex) {
  uint16_t i;
  boolean found = FALSE;
  uint16_t selectedPgIndex = J1939TP_RX_PG_INDEX_NONE;

  for (i = 0u; i < config->NumOfRxPgs; i++) {
    if (pgPGN == config->RxPgs[i].PgPGN) {
      found = TRUE;
      selectedPgIndex = i;
      break;
    }
  }

  DET_VALIDATE(TRUE == found, 0x42, J1939TP_E_INVALID_PGN, (void)0);

  *pgIndex = selectedPgIndex;

  return found;
}

static void J1939Tp_SendDirectPG(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  J1939Tp_TxChannelContextType *context = config->Context;
  const J1939Tp_TxPgType *pg = &config->TxPgs[context->PgIndex];
  PduInfoType PduInfo;
  uint8_t *data;
  BufReq_ReturnType bufReq;
  PduLengthType bufferSize;
  PduLengthType pos = 0u;
  Std_ReturnType ret;

  data = config->Data;
  PduInfo.MetaDataPtr = (uint8_t *)&pos;
  PduInfo.SduDataPtr = data;
  PduInfo.SduLength = context->TpSduLength;

  bufReq = PduR_J1939TpCopyTxData(pg->PduR_TxPduId, &PduInfo, NULL, &bufferSize);
  if (BUFREQ_OK == bufReq) {
    ASLOG(J1939TPI, ("[%d]TX Direct=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel, data[0u],
                     data[1], data[2], data[3], data[4], data[5], data[6], data[7]));
    if (PduInfo.SduLength > 8u) {
      pos = PduInfo.SduLength;
      PduInfo.SduLength = J1939Tp_GetDL(pos, config->LinkLayerDataLength);
      while (pos < PduInfo.SduLength) {
        data[pos] = config->Padding;
        pos++;
      }
    }

    context->PduInfo.SduDataPtr = data;
    context->PduInfo.SduLength = PduInfo.SduLength;

    ret = CanIf_Transmit(pg->CanIf_TxDirectNPdu, &context->PduInfo);
    if (E_OK == ret) {
      context->State = J1939TP_WAIT_DIRECT_PG_TX_COMPLETED;
      context->Timer = config->Tr;
    } else {
      context->State = J1939TP_RESEND_DIRECT_PG;
      context->Timer = config->Tr;
    }
  } else {
    ASLOG(J1939TPE, ("[%d]DirectPG: failed to provide TX data, reset to idle\n", channel));
    PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
    J1939Tp_TxResetToIdle(config);
  }
}

static void J1939Tp_StartToSend_CMDT(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  uint8_t *data;
  Std_ReturnType ret;
  uint32_t totalSegments = 0u;
  uint8_t maxSegments = 0u;

  data = config->Data;

  config->Context->PduInfo.SduDataPtr = data;

  if (J1939TpIsFd(config)) {
    totalSegments = J1939TP_NUM_OF_FD_DT_PACKETS;
    maxSegments = config->TxMaxPacketsPerBlock;
    if ((totalSegments > 0u) && ((uint32_t)maxSegments > totalSegments)) {
      maxSegments = (uint8_t)totalSegments;
    }

    data[0u] = J1939TP_FD_CM_RTS;

    data[1] = config->Context->TpSduLength & 0xFFu;
    data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;
    data[3] = (config->Context->TpSduLength >> 16) & 0xFFu;

    data[4] = totalSegments & 0xFFu;
    data[5] = (totalSegments >> 8) & 0xFFu;
    data[6] = (totalSegments >> 16) & 0xFFu;

    data[7] = maxSegments;

    data[8] = config->ADType;

    data[9] = pg->PgPGN & 0xFFu;
    data[10] = (pg->PgPGN >> 8) & 0xFFu;
    data[11] = (pg->PgPGN >> 16) & 0xFFu;
    config->Context->PduInfo.SduLength = 12u;

    ASLOG(J1939TPI,
          ("[%d]TX FD CM.RTS=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n",
           channel, data[0u], data[1], data[2], data[3], data[4], data[5], data[6], data[7],
           data[8], data[9], data[10], data[11]));
  } else {
    /* CM_RTS message */
    data[0u] = J1939TP_CM_RTS;

    /* Message size in bytes, low byte at the begin. */
    data[1] = config->Context->TpSduLength & 0xFFu;
    data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;

    data[3] = J1939TP_NUM_OF_DT_PACKETS; /* Number of DT packets */

    data[4] = config->TxMaxPacketsPerBlock;
    data[5] = pg->PgPGN & 0xFFu;
    data[6] = (pg->PgPGN >> 8) & 0xFFu;
    data[7] = (pg->PgPGN >> 16) & 0xFFu;
    config->Context->PduInfo.SduLength = 8;

    ASLOG(J1939TPI, ("[%d]TX CM.RTS=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel, data[0u],
                     data[1], data[2], data[3], data[4], data[5], data[6], data[7]));
  }

  ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
  if (E_OK == ret) {
    config->Context->State = J1939TP_WAIT_CM_RTS_TX_COMPLETED;
    config->Context->Timer = config->Tr;
  } else {
    config->Context->State = J1939TP_RESEND_CM_RTS;
    config->Context->Timer = config->Tr;
  }
}

static void J1939Tp_SendDT(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  PduInfoType PduInfo;
  uint8_t *data;
  BufReq_ReturnType bufReq;
  PduLengthType bufferSize;
  PduLengthType linkLayerDataLength;
  PduLengthType pos;
  PduLengthType offset = 0u;
  Std_ReturnType ret;

  if (J1939TpIsFd(config)) {
    data = config->Data;
    data[0u] = J1939TP_FD_DTFI;
    data[1] = (config->Context->NextSN + 1u) & 0xFFu;
    data[2] = ((config->Context->NextSN + 1u) >> 8) & 0xFFu;
    data[3] = ((config->Context->NextSN + 1u) >> 16) & 0xFFu;
    pos = 4;

    offset = config->Context->NextSN * FD_DT_DATA_SIZE;

    bufferSize = config->Context->TpSduLength - offset;
    if (bufferSize > (config->LinkLayerDataLength - 4u)) {
      bufferSize = config->LinkLayerDataLength - 4u;
    }
  } else {
    data = config->Data;
    data[0u] = config->Context->NextSN + 1u;
    pos = 1;

    offset = config->Context->NextSN * DT_DATA_SIZE;

    bufferSize = config->Context->TpSduLength - offset;
    if (bufferSize > (config->LinkLayerDataLength - 1u)) {
      bufferSize = config->LinkLayerDataLength - 1u;
    }
  }

  PduInfo.MetaDataPtr = (uint8_t *)&offset;
  PduInfo.SduDataPtr = &data[pos];
  PduInfo.SduLength = bufferSize;

  bufReq = PduR_J1939TpCopyTxData(pg->PduR_TxPduId, &PduInfo, NULL, &bufferSize);
  if (BUFREQ_OK == bufReq) {
    pos += PduInfo.SduLength;
    linkLayerDataLength = J1939Tp_GetDL(pos, config->LinkLayerDataLength);
    while (pos < linkLayerDataLength) {
      data[pos] = config->Padding;
      pos++;
    }
    ASLOG(J1939TPI, ("[%d]TX DT=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel, data[0u],
                     data[1], data[2], data[3], data[4], data[5], data[6], data[7]));
    config->Context->PduInfo.SduDataPtr = data;
    config->Context->PduInfo.SduLength = linkLayerDataLength;

    if ((J1939TP_WAIT_CM_CTS_RX == config->Context->State) || (0u == config->STMin)) {
      ret = CanIf_Transmit(config->CanIf_TxDtNPdu, &config->Context->PduInfo);
      if (E_OK == ret) {
        config->Context->State = J1939TP_WAIT_DT_TX_COMPLETED;
        config->Context->Timer = config->Tr;
      } else {
        config->Context->State = J1939TP_RESEND_DT;
        config->Context->Timer = config->Tr;
      }
    } else {
      config->Context->State = J1939TP_WAIT_DT_STMIN_TIMEOUT;
      config->Context->Timer = config->STMin;
    }
  } else {
    ASLOG(J1939TPE, ("[%d]DT: failed to provide TX data, reset to idle\n", channel));
    PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
    J1939Tp_TxResetToIdle(config);
  }
}

static void J1939Tp_SendEOMS(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  uint8_t *data;
  Std_ReturnType ret;

  data = config->Data;

  config->Context->PduInfo.SduDataPtr = data;

  data[0u] = J1939TP_FD_CM_EOMS;

  data[1] = config->Context->TpSduLength & 0xFFu;
  data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;
  data[3] = (config->Context->TpSduLength >> 16) & 0xFFu;

  data[4] = J1939TP_NUM_OF_FD_DT_PACKETS & 0xFFu;
  data[5] = (J1939TP_NUM_OF_FD_DT_PACKETS >> 8) & 0xFFu;
  data[6] = (J1939TP_NUM_OF_FD_DT_PACKETS >> 16) & 0xFFu;

  data[7] = 0u; /* TODO: AD Size */

  data[8] = config->ADType;

  data[9] = pg->PgPGN & 0xFFu;
  data[10] = (pg->PgPGN >> 8) & 0xFFu;
  data[11] = (pg->PgPGN >> 16) & 0xFFu;
  /* TODO: append assurance data: CRC32 for example */
  config->Context->PduInfo.SduLength = 12u;

  ASLOG(J1939TPI, ("[%d]TX EOMS=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel, data[0u],
                   data[1], data[2], data[3], data[4], data[5], data[6], data[7]));

  ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
  if (E_OK == ret) {
    config->Context->State = J1939TP_WAIT_CM_EOMS_TX_COMPLETED;
    config->Context->Timer = config->Tr;
  } else {
    config->Context->State = J1939TP_RESEND_CM_EOMS;
    config->Context->Timer = config->Tr;
  }
}

static void J1939Tp_StartToSend_BAM(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  uint8_t *data;
  Std_ReturnType ret;

  data = config->Data;

  config->Context->PduInfo.SduDataPtr = data;

  if (J1939TpIsFd(config)) {
    data[0u] = J1939TP_FD_CM_BAM;

    data[1] = config->Context->TpSduLength & 0xFFu;
    data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;
    data[3] = (config->Context->TpSduLength >> 16) & 0xFFu;

    data[4] = J1939TP_NUM_OF_FD_DT_PACKETS & 0xFFu;
    data[5] = (J1939TP_NUM_OF_FD_DT_PACKETS >> 8) & 0xFFu;
    data[6] = (J1939TP_NUM_OF_FD_DT_PACKETS >> 16) & 0xFFu;

    data[7] = 0xFFu;

    data[8] = config->ADType;

    data[9] = pg->PgPGN & 0xFFu;
    data[10] = (pg->PgPGN >> 8) & 0xFFu;
    data[11] = (pg->PgPGN >> 16) & 0xFFu;
    config->Context->PduInfo.SduLength = 12u;

    ASLOG(J1939TPI,
          ("[%d]TX FD CM.BAM=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n",
           channel, data[0u], data[1], data[2], data[3], data[4], data[5], data[6], data[7],
           data[8], data[9], data[10], data[11]));
  } else {
    /* CM_BAM message */
    data[0u] = J1939TP_CM_BAM;

    /* Message size in bytes, low byte at the begin. */
    data[1] = config->Context->TpSduLength & 0xFFu;
    data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;

    data[3] = J1939TP_NUM_OF_DT_PACKETS; /* Number of DT packets */

    data[4] = 0xFFu;
    data[5] = pg->PgPGN & 0xFFu;
    data[6] = (pg->PgPGN >> 8) & 0xFFu;
    data[7] = (pg->PgPGN >> 16) & 0xFFu;
    config->Context->PduInfo.SduLength = 8;

    ASLOG(J1939TPI, ("[%d]TX CM.BAM=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel, data[0u],
                     data[1], data[2], data[3], data[4], data[5], data[6], data[7]));
  }

  ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
  if (E_OK == ret) {
    config->Context->State = J1939TP_WAIT_CM_BAM_TX_COMPLETED;
    config->Context->Timer = config->Tr;
  } else {
    config->Context->State = J1939TP_RESEND_CM_BAM;
    config->Context->Timer = config->Tr;
  }
}

static void J1939Tp_StartToSend(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  uint8_t maxDirectLength = config->LinkLayerDataLength;

  if (J1939TpIsFd(config)) {
    maxDirectLength = FD_DT_DATA_SIZE;
  }

  if (maxDirectLength >= config->Context->TpSduLength) {
    J1939Tp_SendDirectPG(channel);
  } else if (J1939TP_PROTOCOL_CMDT == config->TxProtocol) {
    J1939Tp_StartToSend_CMDT(channel);
  } else { /* BAM */
    J1939Tp_StartToSend_BAM(channel);
  }
}

static void J1939Tp_TxSendCmAbort(uint16_t channel, uint8_t abortReason) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  uint8_t *data;
  Std_ReturnType ret;

  data = config->Data;
  config->Context->PduInfo.SduDataPtr = data;

  if (J1939TpIsFd(config)) {
    data[0u] = J1939TP_FD_CM_ABORT;
    /* Reserved */
    data[1] = 0xFFu;
    data[2] = 0xFFu;
    data[3] = 0xFFu;
    data[4] = 0xFFu;
    data[5] = 0xFFu;
    data[6] = 0xFFu;
    data[7] = 0xFFu;
    data[8] = abortReason;
    data[9] = pg->PgPGN & 0xFFu;
    data[10] = (pg->PgPGN >> 8) & 0xFFu;
    data[11] = (pg->PgPGN >> 16) & 0xFFu;
    config->Context->PduInfo.SduLength = 12u;
  } else {
    /* CM Connection abort message */
    data[0u] = J1939TP_CM_ABORT;
    /* abort reason */
    data[1] = abortReason;
    /* Reserved */
    data[2] = 0xFFu;
    data[3] = 0xFFu;
    data[4] = 0xFFu;
    data[5] = pg->PgPGN & 0xFFu;
    data[6] = (pg->PgPGN >> 8) & 0xFFu;
    data[7] = (pg->PgPGN >> 16) & 0xFFu;
    config->Context->PduInfo.SduLength = 8;
  }

  ASLOG(J1939TPI, ("[%d]TX CM.ABORT=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel, data[0u],
                   data[1], data[2], data[3], data[4], data[5], data[6], data[7]));

  ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
  if (E_OK == ret) {
    config->Context->State = J1939TP_WAIT_CM_ABORT_TX_COMPLETED;
    config->Context->Timer = config->Tr;
  } else {
    config->Context->State = J1939TP_RESEND_CM_ABORT;
    config->Context->Timer = config->Tr;
  }
}

static void J1939Tp_RxSendCmAbort(uint16_t channel, uint8_t abortReason) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = &config->RxPgs[config->Context->PgIndex];
  uint8_t *data;
  Std_ReturnType ret;
  PduIdType pduRId;

  /* J1939-21 5.10.2.4: a global destination (BAM) session is closed silently,
   * no TP.Conn_Abort may be sent by the responder. */
  if ((J1939TP_PROTOCOL_CMDT == config->RxProtocol) && (FALSE == config->Context->BamMode)) {
    data = config->Data;
    config->Context->PduInfo.SduDataPtr = data;

    if (J1939TpIsFd(config)) {
      data[0u] = J1939TP_FD_CM_ABORT;
      /* Reserved */
      data[1] = 0xFFu;
      data[2] = 0xFFu;
      data[3] = 0xFFu;
      data[4] = 0xFFu;
      data[5] = 0xFFu;
      data[6] = 0xFFu;
      data[7] = 0xFFu;
      data[8] = abortReason;
      data[9] = pg->PgPGN & 0xFFu;
      data[10] = (pg->PgPGN >> 8) & 0xFFu;
      data[11] = (pg->PgPGN >> 16) & 0xFFu;
      config->Context->PduInfo.SduLength = 12u;
    } else {
      /* CM Connection abort message */
      data[0u] = J1939TP_CM_ABORT;
      /* abort reason */
      data[1] = abortReason;
      /* Reserved */
      data[2] = 0xFFu;
      data[3] = 0xFFu;
      data[4] = 0xFFu;
      data[5] = pg->PgPGN & 0xFFu;
      data[6] = (pg->PgPGN >> 8) & 0xFFu;
      data[7] = (pg->PgPGN >> 16) & 0xFFu;
      config->Context->PduInfo.SduLength = 8;
    }

    ASLOG(J1939TPI, ("[%d]RX -> TX CM.ABORT=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel,
                     data[0u], data[1], data[2], data[3], data[4], data[5], data[6], data[7]));

    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_ABORT_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    } else {
      config->Context->State = J1939TP_RESEND_CM_ABORT;
      config->Context->Timer = config->Tr;
    }
  } else {
    pduRId = pg->PduR_RxPduId;
    PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
    J1939Tp_RxResetToIdle(config);
  }
}

static void J1939Tp_RxSendCmCTS(uint16_t channel) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  uint8_t *data;
  Std_ReturnType ret;
  uint32_t nextSN;
  uint32_t PgPGN;
  uint8_t numOfPackets;

  /* BAM sessions never send a CTS (J1939-21 5.10.2.4) */
  if ((J1939TP_PROTOCOL_BAM == config->RxProtocol) || (TRUE == config->Context->BamMode)) {
    config->Context->State = J1939TP_WAIT_DT_RX;
    config->Context->Timer = config->T1;
  } else {
    if (J1939TpIsFd(config)) {
      numOfPackets = J1939TP_NUM_OF_FD_DT_PACKETS - config->Context->NextSN;
    } else {
      numOfPackets = J1939TP_NUM_OF_DT_PACKETS - config->Context->NextSN;
    }

    if (numOfPackets > config->RxPacketsPerBlock) {
      numOfPackets = config->RxPacketsPerBlock;
    }

    if (numOfPackets > config->Context->MaxPacketsPerBlock) {
      numOfPackets = config->Context->MaxPacketsPerBlock;
    }

    config->Context->NumPacketsThisBlock = numOfPackets;

    if (J1939TP_PROTOCOL_CMDT == config->RxProtocol) {
      data = config->Data;
      config->Context->PduInfo.SduDataPtr = data;
      nextSN = config->Context->NextSN + 1u;
      PgPGN = config->RxPgs[config->Context->PgIndex].PgPGN;

      if (J1939TpIsFd(config)) {
        data[0u] = J1939TP_FD_CM_CTS;
        /* Reserved */
        data[1] = 0xFFu;
        data[2] = 0xFFu;
        data[3] = 0xFFu;

        data[4] = nextSN & 0xFFu;
        data[5] = (nextSN >> 8) & 0xFFu;
        data[6] = (nextSN >> 16) & 0xFFu;
        data[7] = numOfPackets;
        data[8] = 0u; /* RQST = 0u */
        data[9] = PgPGN & 0xFFu;
        data[10] = (PgPGN >> 8) & 0xFFu;
        data[11] = (PgPGN >> 16) & 0xFFu;
        config->Context->PduInfo.SduLength = 12u;
      } else {
        data[0u] = J1939TP_CM_CTS;
        data[1] = numOfPackets;
        data[2] = nextSN & 0xFFu;
        data[3] = 0xFFu;
        data[4] = 0xFFu;
        data[5] = PgPGN & 0xFFu;
        data[6] = (PgPGN >> 8) & 0xFFu;
        data[7] = (PgPGN >> 16) & 0xFFu;
        config->Context->PduInfo.SduLength = 8;
      }

      ASLOG(J1939TPI, ("[%d]RX -> TX CM.CTS=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel,
                       data[0u], data[1], data[2], data[3], data[4], data[5], data[6], data[7]));

      ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
      if (E_OK == ret) {
        config->Context->State = J1939TP_WAIT_CM_CTS_TX_COMPLETED;
        config->Context->Timer = config->Tr;
      } else {
        config->Context->State = J1939TP_RESEND_CM_CTS;
        config->Context->Timer = config->Tr;
      }
    } else {
      config->Context->State = J1939TP_WAIT_DT_RX;
      config->Context->Timer = config->T1;
    }
  }
}

static void J1939Tp_RxSendCmEOMA(uint16_t channel) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  uint8_t *data;
  Std_ReturnType ret;
  uint32_t PgPGN;

  /* BAM sessions never send an EOMA (J1939-21 5.10.2.4) */
  if ((J1939TP_PROTOCOL_CMDT == config->RxProtocol) && (FALSE == config->Context->BamMode)) {
    data = config->Data;
    config->Context->PduInfo.SduDataPtr = data;
    PgPGN = config->RxPgs[config->Context->PgIndex].PgPGN;

    if (J1939TpIsFd(config)) {
      data[0u] = J1939TP_FD_CM_EOMA;
      data[1] = config->Context->TpSduLength & 0xFFu;
      data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;
      data[3] = (config->Context->TpSduLength >> 16) & 0xFFu;

      data[4] = J1939TP_NUM_OF_FD_DT_PACKETS & 0xFFu;
      data[5] = (J1939TP_NUM_OF_FD_DT_PACKETS >> 8) & 0xFFu;
      data[6] = (J1939TP_NUM_OF_FD_DT_PACKETS >> 16) & 0xFFu;
      data[7] = 0xFFu;
      data[8] = 0xFFu;
      data[9] = PgPGN & 0xFFu;
      data[10] = (PgPGN >> 8) & 0xFFu;
      data[11] = (PgPGN >> 16) & 0xFFu;
      config->Context->PduInfo.SduLength = 12u;
    } else {
      data[0u] = J1939TP_CM_EOMA;
      data[1] = config->Context->TpSduLength & 0xFFu;
      data[2] = (config->Context->TpSduLength >> 8) & 0xFFu;
      data[3] = J1939TP_NUM_OF_DT_PACKETS;
      data[4] = 0xFFu;
      data[5] = PgPGN & 0xFFu;
      data[6] = (PgPGN >> 8) & 0xFFu;
      data[7] = (PgPGN >> 16) & 0xFFu;
      config->Context->PduInfo.SduLength = 8;
    }

    ASLOG(J1939TPI, ("[%d]RX -> TX CM.EOMA=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", channel,
                     data[0u], data[1], data[2], data[3], data[4], data[5], data[6], data[7]));

    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_EOMA_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    } else {
      config->Context->State = J1939TP_RESEND_CM_EMOA;
      config->Context->Timer = config->Tr;
    }
  } else {
    J1939Tp_RxResetToIdle(config);
  }
}

static void J1939Tp_HandleDT_TxConfirmation_TxChannel(uint16_t channel, Std_ReturnType result) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  boolean moreData;

  if (J1939TpIsFd(config)) {
    moreData = ((config->Context->NextSN + 1u) < J1939TP_NUM_OF_FD_DT_PACKETS);
  } else {
    moreData = ((config->Context->NextSN + 1u) < J1939TP_NUM_OF_DT_PACKETS);
  }

  if (E_OK == result) {
    if (TRUE == moreData) {
      config->Context->NextSN++;
      if (J1939TP_PROTOCOL_CMDT == config->TxProtocol) {
        if (config->Context->NumPacketsToSend > 0u) {
          config->Context->NumPacketsToSend--;
        }
        if (0u == config->Context->NumPacketsToSend) {
          config->Context->State = J1939TP_WAIT_CM_CTS_RX;
          config->Context->Timer = config->T3;
        } else {
          J1939Tp_SendDT(channel);
        }
      } else {
        J1939Tp_SendDT(channel);
      }
    } else { /* reach the end */
      if (J1939TpIsFd(config)) {
        J1939Tp_SendEOMS(channel);
      } else {
        if (J1939TP_PROTOCOL_CMDT == config->TxProtocol) {
          config->Context->State = J1939TP_WAIT_END_OF_MSG_ACK_RX;
          config->Context->Timer = config->T3;
        } else {
          PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_OK);
          J1939Tp_TxResetToIdle(config);
        }
      }
    }
  } else {
    PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
    J1939Tp_TxResetToIdle(config);
    ASLOG(J1939TPE, ("[%d] Fatal Error, send DT failed\n", channel));
    /* as maybe network issue, bus off, etc, so not send Abort message */
  }
}

static void J1939Tp_TxConfirmation_Direct(uint16_t channel, uint16_t nsduIndex,
                                          Std_ReturnType result) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  J1939Tp_TxChannelContextType *context = config->Context;
  const J1939Tp_TxPgType *pg = NULL;
  uint16_t pgIndex;

  if (context->PgIndex >= config->NumOfTxPgs) {
    J1939Tp_TxResetToIdle(config);
  } else {
    pg = &config->TxPgs[context->PgIndex];
    pgIndex = J1939TP_CONFIG->TxNSdus[nsduIndex].PgIndex;
    if ((J1939TP_WAIT_DIRECT_PG_TX_COMPLETED == context->State) && (pgIndex == context->PgIndex)) {
      PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, result);
      J1939Tp_TxResetToIdle(config);
    }
  }
}

static void J1939Tp_TxConfirmation_TxChannel(uint16_t channel, Std_ReturnType result) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = NULL;

  switch (config->Context->State) {
  case J1939TP_WAIT_CM_RTS_TX_COMPLETED:
    if (config->Context->PgIndex >= config->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(config);
    } else if (E_OK != result) {
      pg = &config->TxPgs[config->Context->PgIndex];
      PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, result);
      J1939Tp_TxResetToIdle(config);
    } else {
      config->Context->State = J1939TP_WAIT_CM_CTS_RX;
      config->Context->Timer = config->T3;
    }
    break;
  case J1939TP_WAIT_CM_BAM_TX_COMPLETED:
    if (config->Context->PgIndex >= config->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(config);
    } else if (E_OK != result) {
      pg = &config->TxPgs[config->Context->PgIndex];
      PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, result);
      J1939Tp_TxResetToIdle(config);
    } else {
      config->Context->NumPacketsToSend = 0xFFu;
      J1939Tp_SendDT(channel);
    }
    break;
  case J1939TP_WAIT_CM_ABORT_TX_COMPLETED:
    if (config->Context->PgIndex >= config->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(config);
    } else {
      pg = &config->TxPgs[config->Context->PgIndex];
      PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
      J1939Tp_TxResetToIdle(config);
    }
    break;
  case J1939TP_WAIT_DT_TX_COMPLETED:
    if (config->Context->PgIndex >= config->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(config);
    } else {
      J1939Tp_HandleDT_TxConfirmation_TxChannel(channel, result);
    }
    break;
  case J1939TP_WAIT_CM_EOMS_TX_COMPLETED:
    if (config->Context->PgIndex >= config->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(config);
    } else {
      pg = &config->TxPgs[config->Context->PgIndex];
      if (E_OK != result) {
        PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, result);
        J1939Tp_TxResetToIdle(config);
      } else {
        if (J1939TP_PROTOCOL_BAM == config->TxProtocol) {
          PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_OK);
          J1939Tp_TxResetToIdle(config);
        } else {
          config->Context->State = J1939TP_WAIT_END_OF_MSG_ACK_RX;
          config->Context->Timer = config->T5;
        }
      }
    }
    break;
  default:
    ASLOG(J1939TPE,
          ("[%d] TX TxConfirmation when in state %d, abort\n", channel, config->Context->State));
    J1939Tp_TxResetToIdle(config);
    break;
  }
}

static uint32_t J1939Tp_GetU24(const uint8_t *data) {
  return ((uint32_t)data[0u] | ((uint32_t)data[1u] << 8) | ((uint32_t)data[2u] << 16));
}

/* Classify a complete CM CTS frame.  The length guard keeps a truncated CM
 * frame from being treated as a duplicate CTS while DT is in flight. */
static boolean J1939Tp_IsCmCts(const J1939Tp_TxChannelType *config, const PduInfoType *pduInfoPtr) {
  uint8_t ctrl = J1939TP_CM_CTS;
  boolean validLength = FALSE;
  boolean ret = FALSE;

  if (J1939TpIsFd(config)) {
    ctrl = J1939TP_FD_CM_CTS;
    if (12u <= pduInfoPtr->SduLength) {
      validLength = TRUE;
    }
  } else {
    if (8u == pduInfoPtr->SduLength) {
      validLength = TRUE;
    }
  }

  if ((ctrl == pduInfoPtr->SduDataPtr[0u]) && (TRUE == validLength)) {
    ret = TRUE;
  }

  return ret;
}

static boolean J1939Tp_IsCmAbort(const J1939Tp_TxChannelType *config,
                                 const PduInfoType *pduInfoPtr) {
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  uint8_t ctrl = J1939TP_CM_ABORT;
  boolean validLength = FALSE;
  uint32_t pgn = 0u;
  boolean ret = FALSE;

  if (J1939TpIsFd(config)) {
    ctrl = J1939TP_FD_CM_ABORT;
    if (12u <= pduInfoPtr->SduLength) {
      validLength = TRUE;
      pgn = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[9u]);
    }
  } else {
    if (8u == pduInfoPtr->SduLength) {
      validLength = TRUE;
      pgn = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[5u]);
    }
  }

  if ((ctrl == pduInfoPtr->SduDataPtr[0u]) && (TRUE == validLength) && (pgn == pg->PgPGN)) {
    ret = TRUE;
  }

  return ret;
}

/* J1939-22 6.6.3.2.3/.5: RQST=1 requests an EOMS resend and requires
 * NEXT SEGMENT NUMBER=FFFFFFh; XFR SGMTS is irrelevant.  The PGN binds the
 * request to the current session. */
static boolean J1939Tp_IsEomsResendRequest(const J1939Tp_TxChannelType *config,
                                           const PduInfoType *pduInfoPtr) {
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  boolean ret = FALSE;
  boolean ctsFrame = J1939Tp_IsCmCts(config, pduInfoPtr);
  boolean hasFullCm = (12u <= pduInfoPtr->SduLength);
  uint32_t nextSn = 0u;
  uint32_t pgn = 0u;

  /* Only a full FD CTS carries a request; read its fields afterwards. */
  if (J1939TpIsFd(config) && (TRUE == ctsFrame) && (TRUE == hasFullCm)) {
    nextSn = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[4u]);
    pgn = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[9u]);
    if ((1u == pduInfoPtr->SduDataPtr[8u]) && (0xFFFFFFu == nextSn) && (pg->PgPGN == pgn)) {
      ret = TRUE;
    }
  }

  return ret;
}

static void J1939Tp_HandleCM_CTS(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  boolean ctsFrame = J1939Tp_IsCmCts(config, pduInfoPtr);
  boolean eomsResend = FALSE;
  uint8_t NumPacketsToSend = 0u;
  uint32_t NextSN = 0u;
  uint32_t PgPGN = 0u;
  uint32_t numOfDtPackets = 0u;
  uint8_t maxPacketsPerBlock = config->TxMaxPacketsPerBlock;
  Std_ReturnType ret = E_NOT_OK;

  if (J1939TpIsFd(config)) {
    if ((TRUE == ctsFrame) && (12u <= pduInfoPtr->SduLength)) {
      NextSN = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[4u]);
      NumPacketsToSend = pduInfoPtr->SduDataPtr[7u];
      PgPGN = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[9u]);
      numOfDtPackets = J1939TP_NUM_OF_FD_DT_PACKETS;
      ret = E_OK;
    }
  } else {
    if ((TRUE == ctsFrame) && (8u == pduInfoPtr->SduLength)) {
      NumPacketsToSend = pduInfoPtr->SduDataPtr[1u];
      NextSN = pduInfoPtr->SduDataPtr[2u];
      PgPGN = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[5u]);
      numOfDtPackets = J1939TP_NUM_OF_DT_PACKETS;
      ret = E_OK;
    }
  }
  if (E_OK == ret) {
    if (PgPGN == pg->PgPGN) {
      eomsResend = J1939Tp_IsEomsResendRequest(config, pduInfoPtr);
      /* This state still has DT segments to send: J1939-22 6.6.3.2.5 says the
       * originator ignores RQST until the final segment.  Check it before
       * XFR SGMTS==0 because that field is ignored for a resend request.
       * The valid resend is served in J1939Tp_HandleCM_WaitEoma(). */
      if (TRUE == eomsResend) {
        ASLOG(J1939TPE, ("[%d] TX ignore FD EOMS resend request before final DT\n", channel));
      } else if (NumPacketsToSend == 0u) {
        /* Receiver wants to keep the connection open but can't receive packets */
        config->Context->Timer = config->T4;
      } else if ((NextSN == (config->Context->NextSN + 1u)) &&
                 (NumPacketsToSend <= maxPacketsPerBlock) &&
                 (((uint32_t)config->Context->NextSN + NumPacketsToSend) <= numOfDtPackets)) {
        config->Context->NumPacketsToSend = NumPacketsToSend;
        J1939Tp_SendDT(channel);
      } else {
        PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
        J1939Tp_TxSendCmAbort(channel, J1939Tp_SequenceAbortReason(J1939TpIsFd(config)));
      }
    }
  } else {
    ASLOG(J1939TPE,
          ("[%d] TX Get Packet CM %02X len=%d when in state %d, ignore\n", channel,
           pduInfoPtr->SduDataPtr[0u], (int)pduInfoPtr->SduLength, config->Context->State));
  }
}

/* Handles a CM frame received while the originator waits for EOMA.  J1939-22
 * 6.6.3.3/.4: the responder may either acknowledge with EOMA or, before that,
 * ask for the EOMS to be resent with a CTS carrying RQST=1. */
static void J1939Tp_HandleCM_WaitEoma(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  boolean eomsResend = J1939Tp_IsEomsResendRequest(config, pduInfoPtr);
  uint32_t totalMsgSize;
  uint32_t totalNumPackets;
  uint32_t PgPGN;

  if (TRUE == eomsResend) {
    J1939Tp_SendEOMS(channel);
  } else {
    if (J1939TpIsFd(config)) {
      if ((J1939TP_FD_CM_EOMA == pduInfoPtr->SduDataPtr[0u]) && (12u <= pduInfoPtr->SduLength)) {
        PgPGN = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[9u]);

        if (PgPGN == pg->PgPGN) {
          totalMsgSize = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[1u]);
          totalNumPackets = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[4u]);
          if ((totalMsgSize == config->Context->TpSduLength) &&
              (totalNumPackets == J1939TP_NUM_OF_FD_DT_PACKETS)) {
            PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_OK);
            J1939Tp_TxResetToIdle(config);
          } else {
            PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
            J1939Tp_TxResetToIdle(config);
          }
        }
      }
    } else {
      if ((J1939TP_CM_EOMA == pduInfoPtr->SduDataPtr[0u]) && (8u == pduInfoPtr->SduLength)) {
        PgPGN = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[5u]);
        if (PgPGN == pg->PgPGN) {
          totalMsgSize = pduInfoPtr->SduDataPtr[1u] + ((uint32_t)pduInfoPtr->SduDataPtr[2u] << 8);
          totalNumPackets = pduInfoPtr->SduDataPtr[3u];
          if ((totalMsgSize == config->Context->TpSduLength) &&
              (totalNumPackets == J1939TP_NUM_OF_DT_PACKETS)) {
            PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_OK);
            J1939Tp_TxResetToIdle(config);
          } else {
            PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
            J1939Tp_TxResetToIdle(config);
          }
        }
      }
    }
  }
}

/* CM frames on a TX channel are routed by the session state:
 *   Abort                      any state             -> close the session
 *   WAIT_CM_CTS_RX             CTS                   -> send the next DT block
 *   WAIT_END_OF_MSG_ACK_RX     EOMA / FD RQST=1 CTS  -> close / resend EOMS
 *   EOMS tx confirmation       FD RQST=1 CTS         -> resend EOMS
 *   DT still in flight         CTS                   -> abort, reason 4
 *   anything else                                    -> ignored
 * See SWS_J1939Tp_00098, SWS_J1939Tp_00224 and J1939-22 6.6.3.2/3/4. */
static void J1939Tp_HandleCM(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = &config->TxPgs[config->Context->PgIndex];
  boolean abortFrame = J1939Tp_IsCmAbort(config, pduInfoPtr);
  boolean ctsFrame = FALSE;
  boolean eomsResend = FALSE;

  if (TRUE == abortFrame) {
    if (J1939TP_IDLE != config->Context->State) {
      PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
      J1939Tp_TxResetToIdle(config);
    }
  } else {
    switch (config->Context->State) {
    case J1939TP_WAIT_CM_CTS_RX:
      J1939Tp_HandleCM_CTS(channel, pduInfoPtr);
      break;
    case J1939TP_WAIT_END_OF_MSG_ACK_RX:
      J1939Tp_HandleCM_WaitEoma(channel, pduInfoPtr);
      break;
    /* The final DT has been handed over; an RQST=1 CTS must resend EOMS. */
    case J1939TP_WAIT_CM_EOMS_TX_COMPLETED:
      eomsResend = J1939Tp_IsEomsResendRequest(config, pduInfoPtr);
      if (TRUE == eomsResend) {
        J1939Tp_SendEOMS(channel);
      } else {
        ctsFrame = J1939Tp_IsCmCts(config, pduInfoPtr);
        if (TRUE == ctsFrame) {
          PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
          J1939Tp_TxSendCmAbort(channel, J1939TP_ABORT_REASON_CTS_DURING_DATA);
        } else {
          ASLOG(J1939TPE, ("[%d] TX Get Packet CM when in state %d, ignore\n", channel,
                           config->Context->State));
        }
      }
      break;
    /* A CTS while DT is still in flight is a duplicate and aborts reason 4. */
    case J1939TP_WAIT_DT_TX_COMPLETED:
    case J1939TP_WAIT_DT_STMIN_TIMEOUT:
    case J1939TP_RESEND_DT:
      ctsFrame = J1939Tp_IsCmCts(config, pduInfoPtr);
      if (TRUE == ctsFrame) {
        PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
        J1939Tp_TxSendCmAbort(channel, J1939TP_ABORT_REASON_CTS_DURING_DATA);
      } else {
        ASLOG(J1939TPE, ("[%d] TX Get Packet CM when in state %d, ignore\n", channel,
                         config->Context->State));
      }
      break;
    default:
      ASLOG(J1939TPE,
            ("[%d] TX Get Packet CM when in state %d, ignore\n", channel, config->Context->State));
      break;
    }
  }
}

static void J1939Tp_RxIndication_TxChannel(uint16_t channel, J1939Tp_PacketType packetType,
                                           const PduInfoType *pduInfoPtr) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];

  switch (packetType) {
  case J1939TP_PACKET_CM:
    J1939Tp_HandleCM(channel, pduInfoPtr);
    break;
  default:
    ASLOG(J1939TPE, ("[%d] TX Get Packet %d when in state %d, ignore\n", channel, packetType,
                     config->Context->State));
    break;
  }
}

static void J1939Tp_TxConfirmation_RxChannel(uint16_t channel, Std_ReturnType result) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  PduIdType pduRId;

  if (config->Context->PgIndex >= config->NumOfRxPgs) {
    J1939Tp_RxResetToIdle(config);
  } else {
    pg = &config->RxPgs[config->Context->PgIndex];
    pduRId = pg->PduR_RxPduId;
    if (E_OK == result) {
      switch (config->Context->State) {
      case J1939TP_WAIT_CM_ABORT_TX_COMPLETED:
        /* SWS_J1939Tp_00031: an aborted reception is reported to the upper
         * layer with PduR_J1939TpRxIndication(), not TxConfirmation(). */
        PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
        J1939Tp_RxResetToIdle(config);
        break;
      case J1939TP_WAIT_CM_CTS_TX_COMPLETED:
        config->Context->State = J1939TP_WAIT_DT_RX;
        config->Context->Timer = config->T2;
        break;
      case J1939TP_WAIT_CM_EOMA_TX_COMPLETED:
        J1939Tp_RxResetToIdle(config);
        break;
      default:
        ASLOG(J1939TPE, ("[%d] RX TxConfirmation when in state %d, abort\n", channel,
                         config->Context->State));
        J1939Tp_RxResetToIdle(config);
        break;
      }
    } else {
      /* SWS_J1939Tp_00035: a failed transmit confirmation aborts the reception
       * immediately and no Connection Abort frame is sent in this case. */
      PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
      J1939Tp_RxResetToIdle(config);
    }
  }
}

static void J1939Tp_RxIndication_RxChannel_CM_RTS(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  Std_ReturnType ret = E_NOT_OK;
  uint32_t totalMsgSize;
  uint32_t totalNumPackets;
  uint32_t PgPGN;
  uint8_t maxPacketsPerBlock;
  uint8_t ADType = 0u;
  PduLengthType bufferSize;
  BufReq_ReturnType bufReq;
  PduIdType pduRId;
  uint16_t pgIndex;
  boolean pgFound;

  if (J1939TpIsFd(config)) {
    if (12u == pduInfoPtr->SduLength) {
      PgPGN = pduInfoPtr->SduDataPtr[9] + ((uint32_t)pduInfoPtr->SduDataPtr[10] << 8) +
              ((uint32_t)pduInfoPtr->SduDataPtr[11] << 16);
      totalMsgSize = pduInfoPtr->SduDataPtr[1] + ((uint32_t)pduInfoPtr->SduDataPtr[2] << 8) +
                     ((uint32_t)pduInfoPtr->SduDataPtr[3] << 16);
      totalNumPackets = pduInfoPtr->SduDataPtr[4] + ((uint32_t)pduInfoPtr->SduDataPtr[5] << 8) +
                        ((uint32_t)pduInfoPtr->SduDataPtr[6] << 16);
      maxPacketsPerBlock = pduInfoPtr->SduDataPtr[7];
      ADType = pduInfoPtr->SduDataPtr[8];
      if ((J1939TpNumFdDtPackets(totalMsgSize) == totalNumPackets) && (0u != maxPacketsPerBlock)) {
        if (0u == ADType) {
          ret = E_OK;
        } else {
          /* TODO */
          ASLOG(J1939TPE, ("[%d]RX Get FD CM RTS with assurance is not supported\n", channel));
        }
      }
    } else {
      ASLOG(J1939TPE, ("[%d]RX Get FD CM RTS with invalid length\n", channel));
    }
  } else {
    PgPGN = pduInfoPtr->SduDataPtr[5] + ((uint32_t)pduInfoPtr->SduDataPtr[6] << 8) +
            ((uint32_t)pduInfoPtr->SduDataPtr[7] << 16);
    totalMsgSize = pduInfoPtr->SduDataPtr[1] + ((uint32_t)pduInfoPtr->SduDataPtr[2] << 8);
    totalNumPackets = pduInfoPtr->SduDataPtr[3];
    maxPacketsPerBlock = pduInfoPtr->SduDataPtr[4];
    if ((J1939TpNumDtPackets(totalMsgSize) == totalNumPackets) && (0u != maxPacketsPerBlock)) {
      ret = E_OK;
    }
  }

  if (E_OK == ret) {
    pgFound = J1939Tp_FindRxPg(config, PgPGN, &pgIndex);
    if (TRUE == pgFound) {
      /* SWS_J1939Tp_00225: a new RTS for an active reception stops the old
       * session (no abort is sent for the abandoned RTS) and starts a new one. */
      if (J1939TP_IDLE != config->Context->State) {
        if (config->Context->PgIndex >= config->NumOfRxPgs) {
          J1939Tp_RxResetToIdle(config);
        } else {
          pg = &config->RxPgs[config->Context->PgIndex];
          pduRId = pg->PduR_RxPduId;
          PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
          J1939Tp_RxResetToIdle(config);
        }
      }
      config->Context->PgIndex = pgIndex;
      pg = &config->RxPgs[pgIndex];
      pduRId = pg->PduR_RxPduId;
      config->Context->BamMode = FALSE; /* RTS/CTS session */
      bufReq = PduR_J1939TpStartOfReception(pduRId, NULL, totalMsgSize, &bufferSize);
      if (BUFREQ_OK == bufReq) {
        config->Context->NextSN = 0u;
        config->Context->TpSduLength = totalMsgSize;
        config->Context->MaxPacketsPerBlock = maxPacketsPerBlock;
        J1939Tp_RxSendCmCTS(channel);
      } else {
        /* SWS_J1939Tp_00173: StartOfReception rejection uses reason 1 for
         * CMDT; FD TP uses reason 9 (message size exceeds resources). */
        if (J1939TpIsFd(config)) {
          J1939Tp_RxSendCmAbort(channel, J1939TP_ABORT_REASON_MESSAGE_TOO_BIG);
        } else {
          J1939Tp_RxSendCmAbort(channel, J1939TP_ABORT_REASON_BUSY);
        }
      }
    }
  }
}

static void J1939Tp_RxIndication_RxChannel_CM_BAM(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  Std_ReturnType ret = E_NOT_OK;
  uint32_t totalMsgSize;
  uint32_t totalNumPackets;
  uint32_t PgPGN;
  uint8_t ADType = 0u;
  PduLengthType bufferSize;
  BufReq_ReturnType bufReq;
  PduIdType pduRId;
  uint16_t pgIndex;
  boolean pgFound;

  if (J1939TpIsFd(config) && (J1939TP_IDLE == config->Context->State)) {
    if (12u == pduInfoPtr->SduLength) {
      PgPGN = pduInfoPtr->SduDataPtr[9] + ((uint32_t)pduInfoPtr->SduDataPtr[10] << 8) +
              ((uint32_t)pduInfoPtr->SduDataPtr[11] << 16);
      totalMsgSize = pduInfoPtr->SduDataPtr[1] + ((uint32_t)pduInfoPtr->SduDataPtr[2] << 8) +
                     ((uint32_t)pduInfoPtr->SduDataPtr[3] << 16);
      totalNumPackets = pduInfoPtr->SduDataPtr[4] + ((uint32_t)pduInfoPtr->SduDataPtr[5] << 8) +
                        ((uint32_t)pduInfoPtr->SduDataPtr[6] << 16);
      ADType = pduInfoPtr->SduDataPtr[8];
      if (J1939TpNumFdDtPackets(totalMsgSize) == totalNumPackets) {
        if (0u == ADType) {
          ret = E_OK;
        } else {
          /* TODO */
          ASLOG(J1939TPE, ("[%d]RX Get FD CM BAM with assurance is not supported\n", channel));
        }
      }

    } else {
      ASLOG(J1939TPE, ("[%d]RX Get FD CM BAM with invalid length\n", channel));
    }
  } else if (J1939TP_IDLE == config->Context->State) {
    PgPGN = pduInfoPtr->SduDataPtr[5] + ((uint32_t)pduInfoPtr->SduDataPtr[6] << 8) +
            ((uint32_t)pduInfoPtr->SduDataPtr[7] << 16);
    totalMsgSize = pduInfoPtr->SduDataPtr[1] + ((uint32_t)pduInfoPtr->SduDataPtr[2] << 8);
    totalNumPackets = pduInfoPtr->SduDataPtr[3];
    if (J1939TpNumDtPackets(totalMsgSize) == totalNumPackets) {
      ret = E_OK;
    }
  } else {
    ASLOG(J1939TPE, ("[%d]RX Get CM BAM %02X when in state %d, ignore\n", channel,
                     pduInfoPtr->SduDataPtr[0u], config->Context->State));
  }

  if (E_OK == ret) {
    pgFound = J1939Tp_FindRxPg(config, PgPGN, &pgIndex);
    if (TRUE == pgFound) {
      config->Context->PgIndex = pgIndex;
      pg = &config->RxPgs[pgIndex];
      pduRId = pg->PduR_RxPduId;
      bufReq = PduR_J1939TpStartOfReception(pduRId, NULL, totalMsgSize, &bufferSize);
      if (BUFREQ_OK == bufReq) {
        config->Context->NextSN = 0u;
        config->Context->TpSduLength = totalMsgSize;
        config->Context->MaxPacketsPerBlock = 0xFFu;
        config->Context->BamMode = TRUE; /* no CTS/EOMA in BAM sessions */
        config->Context->State = J1939TP_WAIT_DT_RX;
        config->Context->Timer = config->T1;
      }
    }
  }
}

static void J1939Tp_RxIndication_RxChannel_CM_EOMS(uint16_t channel,
                                                   const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;

  uint32_t totalMsgSize;
  uint32_t totalNumPackets;
  uint32_t PgPGN;
  uint8_t ADSize;
  uint8_t ADType;
  PduIdType pduRId;
  boolean pgMatch;

  if (J1939TP_WAIT_CM_EOMS_RX == config->Context->State) {
    if (config->Context->PgIndex >= config->NumOfRxPgs) {
      J1939Tp_RxResetToIdle(config);
    } else {
      PgPGN = pduInfoPtr->SduDataPtr[9] + ((uint32_t)pduInfoPtr->SduDataPtr[10] << 8) +
              ((uint32_t)pduInfoPtr->SduDataPtr[11] << 16);
      pgMatch = (PgPGN == config->RxPgs[config->Context->PgIndex].PgPGN);
      if (TRUE == pgMatch) {
        totalMsgSize = pduInfoPtr->SduDataPtr[1] + ((uint32_t)pduInfoPtr->SduDataPtr[2] << 8) +
                       ((uint32_t)pduInfoPtr->SduDataPtr[3] << 16);
        totalNumPackets = pduInfoPtr->SduDataPtr[4] + ((uint32_t)pduInfoPtr->SduDataPtr[5] << 8) +
                          ((uint32_t)pduInfoPtr->SduDataPtr[6] << 16);
        ADSize = pduInfoPtr->SduDataPtr[7];
        ADType = pduInfoPtr->SduDataPtr[8];
        if ((ADSize + 12u) == pduInfoPtr->SduLength) {
          if ((totalMsgSize == config->Context->TpSduLength) &&
              (totalNumPackets == J1939TP_NUM_OF_FD_DT_PACKETS)) {
            if ((0u == ADType) && (0u == ADSize)) { /* No assurance data (default) */
              pg = &config->RxPgs[config->Context->PgIndex];
              pduRId = pg->PduR_RxPduId;
              PduR_J1939TpRxIndication(pduRId, E_OK);
              J1939Tp_RxSendCmEOMA(channel);
            } else {
              /* TODO: */
              ASLOG(J1939TPE, ("[%d]RX Get CM EOMS with assurance is not supported\n", channel));
              J1939Tp_RxSendCmAbort(channel, J1939TP_ABORT_REASON_ASSURANCE_DATA_NOT_MATCH);
            }
          }
        } else {
          ASLOG(J1939TPE, ("[%d]RX Get CM EOMS with invalid length\n", channel));
        }
      }
    }
  } else {
    ASLOG(J1939TPE, ("[%d]RX Get CM EOMS %02X when in state %d, ignore\n", channel,
                     pduInfoPtr->SduDataPtr[0u], config->Context->State));
  }
}

/* SWS_J1939Tp_00163: a received Connection Abort closes an active reception
 * and is reported to the upper layer; no abort frame is sent in return. */
static void J1939Tp_RxHandleReceivedAbort(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  uint32_t pgn = 0u;
  boolean active;
  boolean pgMatch = FALSE;
  PduIdType pduRId;

  if (J1939TpIsFd(config)) {
    pgn = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[9u]);
  } else {
    pgn = J1939Tp_GetU24(&pduInfoPtr->SduDataPtr[5u]);
  }

  active = (J1939TP_IDLE != config->Context->State);
  if (TRUE == active) {
    if (config->Context->PgIndex >= config->NumOfRxPgs) {
      J1939Tp_RxResetToIdle(config);
      active = FALSE;
    } else {
      pg = &config->RxPgs[config->Context->PgIndex];
      pgMatch = (pgn == pg->PgPGN);
    }
  }
  if ((TRUE == active) && (TRUE == pgMatch)) {
    pduRId = pg->PduR_RxPduId;
    PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
    J1939Tp_RxResetToIdle(config);
  }
}

static void J1939Tp_RxIndication_RxChannel_CM(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];

  if (J1939TpIsFd(config)) {
    if (12u <= pduInfoPtr->SduLength) {
      if (J1939TP_FD_CM_RTS == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxIndication_RxChannel_CM_RTS(channel, pduInfoPtr);
      } else if (J1939TP_FD_CM_EOMS == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxIndication_RxChannel_CM_EOMS(channel, pduInfoPtr);
      } else if (J1939TP_FD_CM_BAM == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxIndication_RxChannel_CM_BAM(channel, pduInfoPtr);
      } else if (J1939TP_FD_CM_ABORT == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxHandleReceivedAbort(channel, pduInfoPtr);
      } else {
        ASLOG(J1939TPE, ("[%d]RX FD unknwon CM %02X\n", channel, pduInfoPtr->SduDataPtr[0u]));
      }
    } else {
      ASLOG(J1939TPE,
            ("[%d]RX FD CM with invalid length: %d\n", channel, (int)pduInfoPtr->SduLength));
    }
  } else {
    if (8u == pduInfoPtr->SduLength) {
      if (J1939TP_CM_RTS == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxIndication_RxChannel_CM_RTS(channel, pduInfoPtr);
      } else if (J1939TP_CM_BAM == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxIndication_RxChannel_CM_BAM(channel, pduInfoPtr);
      } else if (J1939TP_CM_ABORT == pduInfoPtr->SduDataPtr[0u]) {
        J1939Tp_RxHandleReceivedAbort(channel, pduInfoPtr);
      } else {
        ASLOG(J1939TPE, ("[%d]RX FD unknwon CM %02X\n", channel, pduInfoPtr->SduDataPtr[0u]));
      }
    } else {
      ASLOG(J1939TPE, ("[%d]RX CM with invalid length\n", channel));
    }
  }
}

static void J1939Tp_RxIndication_RxChannel_DT(uint16_t channel, const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  Std_ReturnType ret = E_NOT_OK;
  PduInfoType PduInfo;
  uint32_t SN;
  BufReq_ReturnType bufReq;
  PduLengthType bufferSize;
  PduIdType pduRId;
  PduLengthType offset = 0u;

  if (J1939TP_WAIT_DT_RX == config->Context->State) {
    if (J1939TpIsFd(config)) {
      if ((J1939TP_FD_DTFI == pduInfoPtr->SduDataPtr[0u]) && (pduInfoPtr->SduLength > 4u)) {
        SN = pduInfoPtr->SduDataPtr[1] + ((uint32_t)pduInfoPtr->SduDataPtr[2] << 8) +
             ((uint32_t)pduInfoPtr->SduDataPtr[3] << 16);
        offset = config->Context->NextSN * FD_DT_DATA_SIZE;
        PduInfo.SduLength = config->Context->TpSduLength - offset;
        PduInfo.SduDataPtr = &pduInfoPtr->SduDataPtr[4];
        if (PduInfo.SduLength > (pduInfoPtr->SduLength - 4u)) {
          PduInfo.SduLength = pduInfoPtr->SduLength - 4u;
        }
        ret = E_OK;
      } else {
        ASLOG(J1939TPE, ("[%d]RX DT witn invalid DTFI or Length\n", channel));
      }
    } else {
      if (pduInfoPtr->SduLength > 1u) {
        SN = pduInfoPtr->SduDataPtr[0u];
        offset = config->Context->NextSN * DT_DATA_SIZE;
        PduInfo.SduLength = config->Context->TpSduLength - offset;
        PduInfo.SduDataPtr = &pduInfoPtr->SduDataPtr[1];
        if (PduInfo.SduLength > (pduInfoPtr->SduLength - 1u)) {
          PduInfo.SduLength = pduInfoPtr->SduLength - 1u;
        }
        ret = E_OK;
      } else {
        ASLOG(J1939TPE, ("[%d]RX DT witn invalid Length\n", channel));
      }
    }
  } else {
    ASLOG(J1939TPE, ("[%d]RX DT %02X when in state %d, ignore\n", channel,
                     pduInfoPtr->SduDataPtr[0u], config->Context->State));
  }

  if (E_OK == ret) {
    if (config->Context->PgIndex >= config->NumOfRxPgs) {
      J1939Tp_RxResetToIdle(config);
    } else {
      pg = &config->RxPgs[config->Context->PgIndex];
      pduRId = pg->PduR_RxPduId;
      if (SN == (config->Context->NextSN + 1u)) {
        config->Context->NextSN++;
        PduInfo.MetaDataPtr = (uint8_t *)&offset;
        bufReq = PduR_J1939TpCopyRxData(pduRId, &PduInfo, &bufferSize);
        if (BUFREQ_OK == bufReq) {
          if (J1939TpIsFd(config) && (config->Context->NextSN >= J1939TP_NUM_OF_FD_DT_PACKETS)) {
            config->Context->State = J1939TP_WAIT_CM_EOMS_RX;
            config->Context->Timer = config->T1;
          } else if (config->Context->NextSN >= J1939TP_NUM_OF_DT_PACKETS) {
            PduR_J1939TpRxIndication(pduRId, E_OK);
            J1939Tp_RxSendCmEOMA(channel);
          } else {
            if (config->Context->NumPacketsThisBlock > 0u) {
              config->Context->NumPacketsThisBlock--;
            }
            if (0u == config->Context->NumPacketsThisBlock) {
              J1939Tp_RxSendCmCTS(channel);
            } else {
              config->Context->State = J1939TP_WAIT_DT_RX;
              config->Context->Timer = config->T1;
            }
          }
        } else {
          ASLOG(J1939TPE, ("[%d]RX DT CopyRxData failed.\n", channel));
          J1939Tp_RxSendCmAbort(channel, J1939TP_ABORT_REASON_OUT_OF_RESOURCE);
        }
      } else {
        ASLOG(J1939TPE, ("[%d]RX DT with invalid SN\n", channel));
        J1939Tp_RxSendCmAbort(channel, J1939Tp_SequenceAbortReason(J1939TpIsFd(config)));
        ret = E_NOT_OK;
      }
    }
  }
}

static void J1939Tp_RxIndication_RxChannel_Direct(uint16_t channel, uint16_t pgIndex,
                                                  const PduInfoType *pduInfoPtr) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  PduIdType pduRId;
  BufReq_ReturnType bufReq;
  PduLengthType bufferSize;
  PduLengthType offset = 0u;
  PduInfoType PduInfo;

  if (pgIndex < config->NumOfRxPgs) {
    pg = &config->RxPgs[pgIndex];
    pduRId = pg->PduR_RxPduId;
    /* Direct frames carry no TP.CM PGN. The CanIf RxPduId selected this RxPg,
     * so its PduR id is used for all three upper-layer callbacks. */
    bufReq = PduR_J1939TpStartOfReception(pduRId, pduInfoPtr, pduInfoPtr->SduLength, &bufferSize);
    if (BUFREQ_OK == bufReq) {
      PduInfo.SduDataPtr = pduInfoPtr->SduDataPtr;
      PduInfo.SduLength = pduInfoPtr->SduLength;
      PduInfo.MetaDataPtr = (uint8_t *)&offset;
      bufReq = PduR_J1939TpCopyRxData(pduRId, &PduInfo, &bufferSize);
      if (BUFREQ_OK == bufReq) {
        PduR_J1939TpRxIndication(pduRId, E_OK);
      } else {
        /* SWS_J1939Tp_00040: a failed direct reception is reported as aborted. */
        PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
      }
    } else {
      PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
    }
  }
}

static void J1939Tp_RxIndication_RxChannel(uint16_t channel, uint16_t pgIndex,
                                           J1939Tp_PacketType packetType,
                                           const PduInfoType *pduInfoPtr) {
  ASLOG(J1939TP, ("[%d]RX Packet Type %d\n", channel, packetType));
  switch (packetType) {
  case J1939TP_PACKET_CM:
    J1939Tp_RxIndication_RxChannel_CM(channel, pduInfoPtr);
    break;
  case J1939TP_PACKET_DT:
    J1939Tp_RxIndication_RxChannel_DT(channel, pduInfoPtr);
    break;
  case J1939TP_PACKET_DIRECT:
    J1939Tp_RxIndication_RxChannel_Direct(channel, pgIndex, pduInfoPtr);
    break;
  default:
    break;
  }
}

/* ================================ [ FUNCTIONS ] ============================================== */
void J1939Tp_MainFunction_TxChannelFast(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = NULL;
  Std_ReturnType ret = E_NOT_OK;

  switch (config->Context->State) {
  case J1939TP_RESEND_DIRECT_PG:
    if (config->Context->PgIndex >= config->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(config);
    } else {
      pg = &config->TxPgs[config->Context->PgIndex];
      ret = CanIf_Transmit(pg->CanIf_TxDirectNPdu, &config->Context->PduInfo);
      if (E_OK == ret) {
        config->Context->State = J1939TP_WAIT_DIRECT_PG_TX_COMPLETED;
        config->Context->Timer = config->Tr;
      }
    }
    break;
  case J1939TP_RESEND_CM_RTS:
    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_RTS_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  case J1939TP_RESEND_CM_BAM:
    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_BAM_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  case J1939TP_RESEND_CM_ABORT:
    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_ABORT_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  case J1939TP_RESEND_DT:
    ret = CanIf_Transmit(config->CanIf_TxDtNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_DT_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  case J1939TP_RESEND_CM_EOMS:
    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_EOMS_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  default:
    break;
  }
}

void J1939Tp_MainFunction_TxChannel(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  const J1939Tp_TxPgType *pg = NULL;
  Std_ReturnType ret;

  if (config->Context->PgIndex >= config->NumOfTxPgs) {
    J1939Tp_TxResetToIdle(config);
  } else {
    pg = &config->TxPgs[config->Context->PgIndex];
    if (config->Context->Timer > 0u) {
      config->Context->Timer--;
      if (0u == config->Context->Timer) {
        if (J1939TP_WAIT_DT_STMIN_TIMEOUT != config->Context->State) {
          ASLOG(J1939TPE, ("[%d]TX timer timeout in state %d\n", channel, config->Context->State));
        }
        switch (config->Context->State) {
        case J1939TP_WAIT_DT_STMIN_TIMEOUT:
          ret = CanIf_Transmit(config->CanIf_TxDtNPdu, &config->Context->PduInfo);
          if (E_OK == ret) {
            config->Context->State = J1939TP_WAIT_DT_TX_COMPLETED;
            config->Context->Timer = config->Tr;
          } else {
            config->Context->State = J1939TP_RESEND_DT;
            config->Context->Timer = config->Tr;
          }
          break;
        case J1939TP_WAIT_DIRECT_PG_TX_COMPLETED:
          PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
          J1939Tp_TxResetToIdle(config);
          break;
        case J1939TP_WAIT_CM_RTS_TX_COMPLETED:
        case J1939TP_WAIT_CM_BAM_TX_COMPLETED:
        case J1939TP_WAIT_CM_ABORT_TX_COMPLETED:
          PduR_J1939TpTxConfirmation(pg->PduR_TxPduId, E_NOT_OK);
          J1939Tp_TxResetToIdle(config);
          break;
        case J1939TP_WAIT_CM_CTS_RX:
        case J1939TP_WAIT_DT_TX_COMPLETED:
        case J1939TP_WAIT_END_OF_MSG_ACK_RX:
          /* J1939-21 5.10.2.4 / J1939-22 6.6.3.3: T3 expired waiting for the
           * CTS or the EndOfMsgACK -> close the session with an abort */
          J1939Tp_TxSendCmAbort(channel, J1939TP_ABORT_REASON_TIMEOUT);
          break;
        default:
          J1939Tp_TxResetToIdle(config);
          break;
        }
      }
    }
  }
}

void J1939Tp_MainFunction_RxChannelFast(uint16_t channel) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  Std_ReturnType ret;

  switch (config->Context->State) {
  case J1939TP_RESEND_CM_CTS:
    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_CTS_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  case J1939TP_RESEND_CM_EMOA:
    ret = CanIf_Transmit(config->CanIf_TxCmNPdu, &config->Context->PduInfo);
    if (E_OK == ret) {
      config->Context->State = J1939TP_WAIT_CM_EOMA_TX_COMPLETED;
      config->Context->Timer = config->Tr;
    }
    break;
  default:
    break;
  }
}

void J1939Tp_MainFunction_RxChannel(uint16_t channel) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  const J1939Tp_RxPgType *pg = NULL;
  PduIdType pduRId;

  if (config->Context->Timer > 0u) {
    config->Context->Timer--;
    if (0u == config->Context->Timer) {
      ASLOG(J1939TPE, ("[%d]RX timer timeout in state %d\n", channel, config->Context->State));
      switch (config->Context->State) {
      case J1939TP_WAIT_CM_ABORT_TX_COMPLETED:
      case J1939TP_RESEND_CM_ABORT:
        /* the abort was already sent (or cannot be sent): only report it */
        if (config->Context->PgIndex >= config->NumOfRxPgs) {
          J1939Tp_RxResetToIdle(config);
        } else {
          pg = &config->RxPgs[config->Context->PgIndex];
          pduRId = pg->PduR_RxPduId;
          PduR_J1939TpRxIndication(pduRId, E_NOT_OK);
          J1939Tp_RxResetToIdle(config);
        }
        break;
      case J1939TP_WAIT_CM_EOMA_TX_COMPLETED:
        J1939Tp_RxResetToIdle(config); /* reception already completed */
        break;
      default:
        /* SWS_J1939Tp_00159/00160: a reception timeout aborts the session.
         * BAM suppresses the abort frame but still reports E_NOT_OK. */
        if (J1939TP_IDLE != config->Context->State) {
          if (config->Context->PgIndex >= config->NumOfRxPgs) {
            J1939Tp_RxResetToIdle(config);
          } else {
            J1939Tp_RxSendCmAbort(channel, J1939TP_ABORT_REASON_TIMEOUT);
          }
        }
        break;
      }
    }
  }
}

void J1939Tp_InitRxChannel(uint16_t channel) {
  const J1939Tp_RxChannelType *config = &J1939TP_CONFIG->RxChannels[channel];
  J1939Tp_RxResetToIdle(config);
}

void J1939Tp_InitTxChannel(uint16_t channel) {
  const J1939Tp_TxChannelType *config = &J1939TP_CONFIG->TxChannels[channel];
  J1939Tp_TxResetToIdle(config);
}

void J1939Tp_Init(const J1939Tp_ConfigType *configPtr) {
  uint16_t i;
#ifdef J1939TP_USE_PB_CONFIG
  if (NULL != configPtr) {
    J1939TP_CONFIG = configPtr;
  } else {
    J1939TP_CONFIG = &J1939Tp_Config;
  }
#else
  (void)configPtr;
#endif
  for (i = 0u; i < J1939TP_CONFIG->NumOfTxChannels; i++) {
    J1939Tp_InitTxChannel(i);
  }

  for (i = 0u; i < J1939TP_CONFIG->NumOfRxChannels; i++) {
    J1939Tp_InitRxChannel(i);
  }
}

Std_ReturnType J1939Tp_Transmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_OK;
  const J1939Tp_TxChannelType *config;
  J1939Tp_TxChannelContextType *context;
  uint16_t channel;
  uint16_t pgIndex;

  DET_VALIDATE(NULL != J1939TP_CONFIG, 0x49, J1939TP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(txPduId < J1939TP_CONFIG->NumOfTxNSdus, 0x49, J1939TP_E_INVALID_PDU_SDU_ID,
               return E_NOT_OK);
  DET_VALIDATE(NULL != pduInfoPtr, 0x49, J1939TP_E_PARAM_POINTER, return E_NOT_OK);

  channel = J1939TP_CONFIG->TxNSdus[txPduId].Channel;
  pgIndex = J1939TP_CONFIG->TxNSdus[txPduId].PgIndex;
  config = &J1939TP_CONFIG->TxChannels[channel];
  context = config->Context;

  if (J1939TP_IDLE != context->State) {
    ret = E_NOT_OK;
  } else {
    context->PgIndex = pgIndex;
    context->TpSduLength = pduInfoPtr->SduLength;

    if (FALSE == J1939TpIsFd(config)) {
      if (J1939TP_NUM_OF_DT_PACKETS > 0xFFu) {
        ret = E_NOT_OK;
      }
    }

    if (E_OK == ret) {
      J1939Tp_StartToSend(channel);
    }
  }

  return ret;
}

void J1939Tp_TxConfirmation(PduIdType txPduId, Std_ReturnType result) {
  const J1939Tp_PduInfoType *PduInfo;

  DET_VALIDATE(NULL != J1939TP_CONFIG, 0x40, J1939TP_E_UNINIT, return);
  DET_VALIDATE(txPduId < J1939TP_CONFIG->NumOfTxPduInfos, 0x40, J1939TP_E_PARAM_POINTER, return);

  PduInfo = &(J1939TP_CONFIG->TxPduInfos[txPduId]);
  if (J1939TP_RX_CHANNEL == PduInfo->ChannelType) {
    J1939Tp_TxConfirmation_RxChannel(PduInfo->RxPduInfo->RxChannel, result);
  } else {
    if (J1939TP_PACKET_DIRECT == PduInfo->TxPduInfo->PacketType) {
      J1939Tp_TxConfirmation_Direct(PduInfo->TxPduInfo->TxChannel, PduInfo->TxPduInfo->NSduIndex,
                                    result);
    } else {
      J1939Tp_TxConfirmation_TxChannel(PduInfo->TxPduInfo->TxChannel, result);
    }
  }
}

void J1939Tp_RxIndication(PduIdType rxPduId, const PduInfoType *pduInfoPtr) {
  const J1939Tp_PduInfoType *PduInfo;
  const J1939Tp_TxChannelType *txConfig;

  DET_VALIDATE(NULL != J1939TP_CONFIG, 0x42, J1939TP_E_UNINIT, return);
  DET_VALIDATE(rxPduId < J1939TP_CONFIG->NumOfRxPduInfos, 0x42, J1939TP_E_PARAM_POINTER, return);
  DET_VALIDATE((NULL != pduInfoPtr) && (NULL != pduInfoPtr->SduDataPtr) &&
                 (pduInfoPtr->SduLength > 0),
               0x42, J1939TP_E_PARAM_POINTER, return);

  ASLOG(J1939TP, ("[%d]RX len=%d data=[%02X,%02X,%02X,%02X,%02X,%02X,%02X,%02X]\n", rxPduId,
                  pduInfoPtr->SduLength, pduInfoPtr->SduDataPtr[0u], pduInfoPtr->SduDataPtr[1],
                  pduInfoPtr->SduDataPtr[2], pduInfoPtr->SduDataPtr[3], pduInfoPtr->SduDataPtr[4],
                  pduInfoPtr->SduDataPtr[5], pduInfoPtr->SduDataPtr[6], pduInfoPtr->SduDataPtr[7]));

  PduInfo = &(J1939TP_CONFIG->RxPduInfos[rxPduId]);
  if (J1939TP_RX_CHANNEL == PduInfo->ChannelType) {
    J1939Tp_RxIndication_RxChannel(PduInfo->RxPduInfo->RxChannel, PduInfo->RxPduInfo->PgIndex,
                                   PduInfo->RxPduInfo->PacketType, pduInfoPtr);
  } else {
    txConfig = &J1939TP_CONFIG->TxChannels[PduInfo->TxPduInfo->TxChannel];
    if (txConfig->Context->PgIndex >= txConfig->NumOfTxPgs) {
      J1939Tp_TxResetToIdle(txConfig);
    } else {
      J1939Tp_RxIndication_TxChannel(PduInfo->TxPduInfo->TxChannel, PduInfo->TxPduInfo->PacketType,
                                     pduInfoPtr);
    }
  }
}

void J1939Tp_MainFunction(void) {
  uint16_t i;

  DET_VALIDATE(NULL != J1939TP_CONFIG, 0x04, J1939TP_E_UNINIT, return);

  for (i = 0u; i < J1939TP_CONFIG->NumOfTxChannels; i++) {
    J1939Tp_MainFunction_TxChannel(i);
  }

  for (i = 0u; i < J1939TP_CONFIG->NumOfRxChannels; i++) {
    J1939Tp_MainFunction_RxChannel(i);
  }
}

void J1939Tp_MainFunctionFast(void) {
  uint16_t i;

  DET_VALIDATE(NULL != J1939TP_CONFIG, 0x04, J1939TP_E_UNINIT, return);

  for (i = 0u; i < J1939TP_CONFIG->NumOfTxChannels; i++) {
    J1939Tp_MainFunction_TxChannelFast(i);
  }

  for (i = 0u; i < J1939TP_CONFIG->NumOfRxChannels; i++) {
    J1939Tp_MainFunction_RxChannelFast(i);
  }
}

void J1939Tp_GetVersionInfo(Std_VersionInfoType *versionInfo) {
  DET_VALIDATE(NULL != versionInfo, 0x03, J1939TP_E_PARAM_POINTER, return);

  versionInfo->VendorId = STD_VENDOR_ID_AS;
  versionInfo->ModuleId = MODULE_ID_J1939TP;
  versionInfo->SwMajorVersion = 4;
  versionInfo->SwMinorVersion = 1;
  versionInfo->SwPatchVersion = 0;
}
/** @brief release notes
 * - 4.0.1: Fix FD DT transmit SN check issue
 * - 4.1.0: Add PgPGN group support: multiple TxPg/RxPg per channel own PGN,
 *   PduR and DIRECT ids; contexts track PgIndex with exact RX PGN matching.
 */
