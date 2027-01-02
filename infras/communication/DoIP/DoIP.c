/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Diagnostic over IP AUTOSAR CP Release 4.4.0
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "DoIP.h"
#include "DoIP_Priv.h"
#include "SoAd.h"
#include "TLS.h"
#include "PduR_DoIP.h"

#include "Std_Debug.h"
#include <string.h>

#include "Det.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_DOIP 0
#define AS_LOG_DOIPE 2

#define DOIP_PROTOCOL_VERSION 2
/* SA(2)+TA(2)+at least one UDS byte before starting PduR reception */
#define DOIP_DIAG_ADDR_LEN 4u /* SA(2) + TA(2), everything before UDS */
#define DOIP_DIAG_PREFIX_LENGTH (DOIP_DIAG_ADDR_LEN + 1u)
/* Only when the whole UDS payload is 2 bytes does Dcm_StartOfReception()
 * inspect info->SduDataPtr[0..1] for the suppressed-response TesterPresent
 * (0x3E 0x80); in that case those 2 UDS bytes are staged together with SA/TA. */
#define DOIP_DIAG_UDS_LOOKAHEAD 2u
#define DOIP_DIAG_PREFIX_STAGE_LEN (DOIP_DIAG_ADDR_LEN + DOIP_DIAG_UDS_LOOKAHEAD)
/* Per-connection cache layout (zero-copy Rx staging + Tx for short responses
 * and UDS acks):
 *   [0..7]  8B DoIP response header, rebuilt right before sending
 *   [8]     spare byte so the 5B ack prefix [8..12] fits without moving echo
 *   [9..]   received DoIP payload: UDS = SA[9..10], TA[11..12], UDS[13..]
 * Ack body is [8..9]=TA, [10..11]=SA, [12]=ackCode, [13..]=UDS echo; the
 * echoed UDS bytes are therefore already in place at [13..]. */
#define DOIP_CACHE_DATA_OFFSET (DOIP_HEADER_LENGTH + 1u)

#define DOIP_CONFIG (&DoIP_Config)

#ifndef DOIP_SHORT_MSG_LOCAL_BUFFER_SIZE
#define DOIP_SHORT_MSG_LOCAL_BUFFER_SIZE (DOIP_HEADER_LENGTH + DOIP_SHORT_MSG_PAYLOAD_SIZE)
#endif

/* return this when negative response buffer set */
#define DOIP_E_NOT_OK ((Std_ReturnType)200)

#define DOIP_E_NOT_OK_SILENT ((Std_ReturnType)201)
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  const uint8_t *Req;
  uint8_t *Res; /* response buffer for this message */
  uint32_t PayloadLength;
  PduLengthType ReqLen;
  PduLengthType ResLen;
  uint16_t PayloadType;
} DoIP_MsgType;

typedef struct {
  DoIP_ActivationLineType ActivationLineState;
} DoIP_ContextType;
/* ================================ [ DECLARES  ] ============================================== */
extern const DoIP_ConfigType DoIP_Config;

static void DoIP_FlushPendingTx(void);
/* ================================ [ DATAS     ] ============================================== */
static DoIP_ContextType DoIP_Context;
/* ================================ [ LOCALS    ] ============================================== */
static void DoIP_FillHeader(uint8_t *header, uint16_t payloadType, uint32_t payloadLength) {
  header[0] = DOIP_PROTOCOL_VERSION;
  header[1] = ~DOIP_PROTOCOL_VERSION;
  header[2] = (payloadType >> 8) & 0xFF;
  header[3] = payloadType & 0xFF;
  header[4] = (payloadLength >> 24) & 0xFF;
  header[5] = (payloadLength >> 16) & 0xFF;
  header[6] = (payloadLength >> 8) & 0xFF;
  header[7] = payloadLength & 0xFF;
}

static Std_ReturnType DoIP_DecodeMsg(const PduInfoType *pduInfoPtr, DoIP_MsgType *msg) {
  Std_ReturnType ret = E_NOT_OK;

  if ((pduInfoPtr->SduLength >= DOIP_HEADER_LENGTH) && (pduInfoPtr->SduDataPtr != NULL)) {
    /* @SWS_DoIP_00005, @SWS_DoIP_00006 */
    if ((DOIP_PROTOCOL_VERSION == pduInfoPtr->SduDataPtr[0]) &&
        (pduInfoPtr->SduDataPtr[0] == ((~pduInfoPtr->SduDataPtr[1]) & 0xFF))) {

      msg->PayloadType = ((uint16_t)pduInfoPtr->SduDataPtr[2] << 8) + pduInfoPtr->SduDataPtr[3];
      msg->PayloadLength = ((uint32_t)pduInfoPtr->SduDataPtr[4] << 24) +
                           ((uint32_t)pduInfoPtr->SduDataPtr[5] << 16) +
                           ((uint32_t)pduInfoPtr->SduDataPtr[6] << 8) + pduInfoPtr->SduDataPtr[7];
      msg->Req = &pduInfoPtr->SduDataPtr[DOIP_HEADER_LENGTH];
      msg->ReqLen = pduInfoPtr->SduLength - DOIP_HEADER_LENGTH;
      ret = E_OK;
    }
  }
  return ret;
}

static PduLengthType DoIP_SetupVehicleAnnouncementResponse(uint8_t *data) {
  Std_ReturnType ret;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  DoIP_FillHeader(data, DOIP_VAN_MSG_OR_VIN_RESPONCE, 33);
  /* @SWS_DoIP_00072 */
  ret = config->GetVin(&data[DOIP_HEADER_LENGTH]);
  if (E_OK != ret) {
    memset(&data[DOIP_HEADER_LENGTH], config->VinInvalidityPattern, 17);
    data[DOIP_HEADER_LENGTH + 31] = DOIP_NO_FURTHER_ACTION_REQUIRED;
    data[DOIP_HEADER_LENGTH + 32] = DOIP_VIN_GID_INCOMPLETE_NOT_SYNCHRONIZED;
  } else {
    data[DOIP_HEADER_LENGTH + 31] = DOIP_NO_FURTHER_ACTION_REQUIRED;
    data[DOIP_HEADER_LENGTH + 32] = DOIP_VIN_GID_ARE_SYNCHRONIZED;
  }

  data[DOIP_HEADER_LENGTH + 17] = (config->LogicalAddress >> 8) & 0xFF;
  data[DOIP_HEADER_LENGTH + 18] = config->LogicalAddress & 0xFF;

  config->GetEID(&data[DOIP_HEADER_LENGTH + 19]);
  config->GetGID(&data[DOIP_HEADER_LENGTH + 25]);

  return DOIP_HEADER_LENGTH + 33;
}

Std_ReturnType doipTpSendResponse(const DoIP_TesterConnectionType *connection, uint8_t *data,
                                  PduLengthType length) {
  PduInfoType PduInfo;
  Std_ReturnType ret;
  if (length > 0) {
    PduInfo.SduDataPtr = data;
    PduInfo.MetaDataPtr = NULL;
    PduInfo.SduLength = length;
#ifdef USE_TLS
    if (TRUE == connection->EnableTLS) {
      ret = TLS_IfTransmit(connection->SoAdTxPdu, &PduInfo);
    } else {
      ret = SoAd_TpTransmit(connection->SoAdTxPdu, &PduInfo);
    }
#else
    ret = SoAd_TpTransmit(connection->SoAdTxPdu, &PduInfo);
#endif
  } else {
    ret = E_NOT_OK;
  }
  return ret;
}

static Std_ReturnType DoIP_HandleVIDRequest(PduIdType rxPduId, DoIP_MsgType *msg, uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  if (0u == msg->PayloadLength) {
    msg->ResLen = DoIP_SetupVehicleAnnouncementResponse(msg->Res);
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }
  ASLOG(DOIP, ("[%d] handle VID Request\n", rxPduId));
  return ret;
}

static Std_ReturnType DoIP_HandleVIDRequestWithEID(PduIdType rxPduId, DoIP_MsgType *msg,
                                                   uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint8_t myEID[6];
  if (6u == msg->PayloadLength) {
    ret = config->GetEID(myEID);
    if ((E_OK == ret) && (0u == memcmp(myEID, msg->Req, 6u))) {
      msg->ResLen = DoIP_SetupVehicleAnnouncementResponse(msg->Res);
    } else {
      ret = DOIP_E_NOT_OK_SILENT;
    }
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }
  ASLOG(DOIP, ("[%d] handle VID Request with EID\n", rxPduId));
  return ret;
}

static Std_ReturnType DoIP_HandleVIDRequestWithVIN(PduIdType rxPduId, DoIP_MsgType *msg,
                                                   uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint8_t myVIN[17];

  if (17u == msg->PayloadLength) {
    ret = config->GetVin(myVIN);
    if (E_OK != ret) {
      ret = DOIP_E_NOT_OK_SILENT;
    } else {
      if (0u == memcmp(myVIN, msg->Req, 17u)) {
        msg->ResLen = DoIP_SetupVehicleAnnouncementResponse(msg->Res);
      } else {
        ret = DOIP_E_NOT_OK_SILENT;
      }
    }
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }
  ASLOG(DOIP, ("[%d] handle VID Request with VIN\n", rxPduId));
  return ret;
}

static Std_ReturnType DoIP_HandleEntityStatusRequest(PduIdType rxPduId, DoIP_MsgType *msg,
                                                     uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint8_t curOpened = 0u;
  uint16_t i;

  if (0u == msg->PayloadLength) {
    msg->Res[DOIP_HEADER_LENGTH] = config->NodeType;
    msg->Res[DOIP_HEADER_LENGTH + 1u] = (uint8_t)config->MaxTesterConnections;
    for (i = 0u; i < config->MaxTesterConnections; i++) {
      if (DOIP_CON_OPEN == config->TesterConnections[i].Context->State) {
        curOpened++;
      }
    }
    msg->Res[DOIP_HEADER_LENGTH + 2u] = curOpened;
    if (TRUE == config->EntityStatusMaxByteFieldUse) {
      msg->Res[DOIP_HEADER_LENGTH + 3u] = (DOIP_ENTITY_STATUS_MAX_DATA_SIZE >> 24) & 0xFF;
      msg->Res[DOIP_HEADER_LENGTH + 4u] = (DOIP_ENTITY_STATUS_MAX_DATA_SIZE >> 16) & 0xFF;
      msg->Res[DOIP_HEADER_LENGTH + 5u] = (DOIP_ENTITY_STATUS_MAX_DATA_SIZE >> 8) & 0xFF;
      msg->Res[DOIP_HEADER_LENGTH + 6u] = DOIP_ENTITY_STATUS_MAX_DATA_SIZE & 0xFF;
      DoIP_FillHeader(msg->Res, DOIP_ENTITY_STATUS_RESPONSE, 7u);
      msg->ResLen = DOIP_HEADER_LENGTH + 7u;
    } else {
      DoIP_FillHeader(msg->Res, DOIP_ENTITY_STATUS_RESPONSE, 3u);
      msg->ResLen = DOIP_HEADER_LENGTH + 3u;
    }
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }
  ASLOG(DOIP, ("[%d] handle Entity Status Request\n", rxPduId));
  return ret;
}

static Std_ReturnType DoIP_HandleDiagnosticPowerModeInfoRequest(PduIdType rxPduId,
                                                                DoIP_MsgType *msg, uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint8_t PowerState = DOIP_POWER_NOT_READY;

  if (0u == msg->PayloadLength) {
    DoIP_FillHeader(msg->Res, DOIP_DIAGNOSTIC_POWER_MODE_INFORMATION_RESPONSE, 1u);
    /* @SWS_DoIP_00093 */
    ret = config->GetPowerModeStatus(&PowerState);
    if (E_OK == ret) {
      msg->Res[DOIP_HEADER_LENGTH] = PowerState;
    } else {
      msg->Res[DOIP_HEADER_LENGTH] = DOIP_POWER_NOT_READY;
    }
    msg->ResLen = DOIP_HEADER_LENGTH + 1u;
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }
  ASLOG(DOIP, ("[%d] handle Power Mode Request\n", rxPduId));
  return ret;
}

static const DoIP_TesterType *DoIP_FindTester(uint16_t sourceAddress) {
  const DoIP_TesterType *tester = NULL;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint16_t i;

  for (i = 0u; i < config->NumOfTesters; i++) {
    if (config->Testers[i].TesterSA == sourceAddress) {
      tester = &config->Testers[i];
      break;
    }
  }

  return tester;
}

static const DoIP_RoutingActivationType *
doipFindRoutingActivation(const DoIP_TesterType *tester, uint8_t activationType, uint8_t *raid) {
  const DoIP_RoutingActivationType *ra = NULL;
  uint16_t i;

  for (i = 0; i < tester->NumOfRoutingActivations; i++) {
    if (tester->RoutingActivationRefs[i]->Number == activationType) {
      ra = tester->RoutingActivationRefs[i];
      if (NULL != raid) {
        *raid = (uint8_t)i;
      }
    }
  }

  return ra;
};

static void DoIP_BuildRoutineActivationResponse(DoIP_MsgType *msg, uint16_t sa, uint8_t resCode) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  Std_ReturnType ret2;
  uint32_t payloadLength = 9u;

  ret2 = config->GetRoutingActivationResponseOem(&msg->Res[DOIP_HEADER_LENGTH + 9u]);
  if (E_OK == ret2) { /* has OEM */
    payloadLength += 4u;
  }
  DoIP_FillHeader(msg->Res, DOIP_ROUTING_ACTIVATION_RESPONSE, payloadLength);
  msg->Res[DOIP_HEADER_LENGTH + 0u] = (sa >> 8) & 0xFF; /* Logical Address Tester */
  msg->Res[DOIP_HEADER_LENGTH + 1u] = sa & 0xFF;

  msg->Res[DOIP_HEADER_LENGTH + 2u] =
    (config->LogicalAddress >> 8) & 0xFF; /* Logical address of DoIP entity */
  msg->Res[DOIP_HEADER_LENGTH + 3u] = config->LogicalAddress & 0xFF;
  msg->Res[DOIP_HEADER_LENGTH + 4u] = resCode;
  (void)memset(&msg->Res[DOIP_HEADER_LENGTH + 5u], 0, 4);
  msg->ResLen = DOIP_HEADER_LENGTH + payloadLength;
}

static Std_ReturnType DoIP_CheckTesterConnectionAlive(const DoIP_TesterConnectionType *connection) {
  Std_ReturnType ret = E_OK;
  uint8_t data[DOIP_HEADER_LENGTH];
  const DoIP_ConfigType *config = DOIP_CONFIG;

  if (0u == connection->Context->AliveCheckResponseTimer) {
    /* no request is already on going, start one */
    DoIP_FillHeader(data, DOIP_ALIVE_CHECK_REQUEST, 0);
    connection->Context->IsAlive = FALSE;
    connection->Context->AliveCheckResponseTimer = config->AliveCheckResponseTimeout;
    ret = doipTpSendResponse(connection, data, DOIP_HEADER_LENGTH);
  }
  return ret;
}

static Std_ReturnType DoIP_SocketHandler(const DoIP_TesterConnectionType *tstcon,
                                         uint8_t *resCode) {
  Std_ReturnType ret = E_OK;
  boolean isAliveCheckOngoing = FALSE;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint16_t i;
  const DoIP_TesterConnectionType *connection;
  for (i = 0; (i < config->MaxTesterConnections) && (E_OK == ret); i++) {
    connection = &config->TesterConnections[i];
    if ((tstcon != connection) && (DOIP_CON_OPEN == connection->Context->State) &&
        (tstcon->Context->Ramgr.Tester == connection->Context->TesterRef)) {
      ASLOG(DOIP, ("Tester 0x%x is already active on connection %d, check alive\n",
                   tstcon->Context->Ramgr.Tester->TesterSA, i));
      ret = DoIP_CheckTesterConnectionAlive(connection);
      if (E_OK == ret) {
        isAliveCheckOngoing = TRUE;
      } else {
        /* this connection is closed by Tester, close it */
        ASLOG(DOIP, ("Tester SoCon %d not alive, close it\n", i));
        SoAd_CloseSoCon(connection->SoConId, TRUE);
        memset(connection->Context, 0, sizeof(DoIP_TesterConnectionContextType));
        ret = E_OK;
      }
    }
  }

  if (E_OK == ret) {
    if (TRUE == isAliveCheckOngoing) {
      ret = DOIP_E_PENDING;
    }
  }

  return ret;
}

static Std_ReturnType DoIP_SocketHandler2(const DoIP_TesterConnectionType *tstcon,
                                          uint8_t *resCode) {
  Std_ReturnType ret = E_OK;
  boolean isAliveCheckOngoing = FALSE;
  uint16_t i;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection;
  for (i = 0; (i < config->MaxTesterConnections) && (E_OK == ret); i++) {
    connection = &config->TesterConnections[i];
    if ((tstcon != connection) && (DOIP_CON_OPEN == connection->Context->State) &&
        (tstcon->Context->Ramgr.Tester == connection->Context->TesterRef)) {
      ASLOG(DOIP, ("Tester 0x%x is already active on connection %d, check alive response\n",
                   tstcon->Context->Ramgr.Tester->TesterSA, i));
      if (TRUE == connection->Context->IsAlive) {
        /* @SWS_DoIP_00105 */
        *resCode = DOIP_RA_SA_ALREADY_ACTIVE;
        ret = DOIP_E_NOT_OK;
        break;
      } else if (connection->Context->AliveCheckResponseTimer > 0) {
        isAliveCheckOngoing = TRUE;
      } else {
      }
    }
  }

  if (E_OK == ret) {
    if (TRUE == isAliveCheckOngoing) {
      ret = DOIP_E_PENDING;
    }
  }

  return ret;
}

static Std_ReturnType DoIP_RoutingActivationManager(const DoIP_TesterConnectionType *connection,
                                                    DoIP_MsgType *msg, uint8_t *resCode) {
  Std_ReturnType ret = E_OK;
  const DoIP_TesterType *tester = connection->Context->Ramgr.Tester;
  uint8_t raid = connection->Context->Ramgr.Raid;
  const DoIP_RoutingActivationType *ra = tester->RoutingActivationRefs[raid];
  boolean Authentified = FALSE;
  boolean Confirmed = FALSE;
  boolean ongoing = FALSE;

  do {
    switch (connection->Context->Ramgr.State) {
    case DOIP_RA_SOCKET_HANDLER:
      ret = DoIP_SocketHandler(connection, resCode);
      if (DOIP_E_NOT_OK != ret) {
        connection->Context->Ramgr.State = DOIP_RA_SOCKET_HANDLER_2;
        ongoing = TRUE;
      } else {
        ongoing = FALSE;
      }
      break;
    case DOIP_RA_SOCKET_HANDLER_2:
      ret = DoIP_SocketHandler2(connection, resCode);
      if (E_OK == ret) {
        connection->Context->Ramgr.State = DOIP_RA_CHECK_AUTHENTICATION;
        ongoing = TRUE;
      } else {
        ongoing = FALSE;
      }
      break;
    case DOIP_RA_CHECK_AUTHENTICATION:
      ongoing = FALSE;
      ret = ra->AuthenticationCallback(&Authentified, connection->Context->Ramgr.OEM,
                                       &msg->Res[DOIP_HEADER_LENGTH + 9]);
      if ((E_OK == ret) && (TRUE == Authentified)) {
        /* pass, going to check confirmed or not */
        connection->Context->Ramgr.State = DOIP_RA_CHECK_CONFIRMATION;
        ongoing = TRUE;
      } else if (DOIP_E_PENDING == ret) {
        /* @SWS_DoIP_00110 */
      } else {
        *resCode = DOIP_RA_AUTHENTICATION_FAILED; /* @SWS_DoIP_00111 */
        ret = DOIP_E_NOT_OK;
      }
      break;
    case DOIP_RA_CHECK_CONFIRMATION:
      ongoing = FALSE;
      ret = ra->ConfirmationCallback(&Confirmed, connection->Context->Ramgr.OEM,
                                     &msg->Res[DOIP_HEADER_LENGTH + 9]);
      if ((E_OK == ret) && (Confirmed)) {
        *resCode = DOIP_RA_OK; /* @SWS_DoIP_00113 */
        connection->Context->RAMask |= (1u << raid);
        connection->Context->TesterRef = tester;
        connection->Context->Ramgr.State = DOIP_RA_IDLE;
      } else if (DOIP_E_PENDING == ret) {
        *resCode = DOIP_RA_PENDING_CONFIRMATION; /* @SWS_DoIP_00114 */
      } else {
        *resCode = DOIP_RA_REJECTED_CONFIRMATION; /* @SWS_DoIP_00274 */
        ret = DOIP_E_NOT_OK;
      }
      break;
    default:
      ongoing = FALSE;
      *resCode = 101; /* internall state error */
      ret = DOIP_E_NOT_OK;
      break;
    }
  } while (ongoing);

  return ret;
}

static Std_ReturnType DoIP_HandleRoutineActivation(PduIdType rxPduId, DoIP_MsgType *msg,
                                                   uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection =
    &config->TesterConnections[config->RxPduIdToConnectionMap[rxPduId]];
  const DoIP_TesterType *tester = NULL;
  const DoIP_RoutingActivationType *ra = NULL;
  uint8_t raid;
  uint16_t sourceAddress;
  uint8_t activationType;
  uint8_t resCode = DOIP_RA_NO_RES_CODE;
  if ((7u == msg->PayloadLength) || (11u == msg->PayloadLength)) { /* @SWS_DoIP_00117 */
    sourceAddress = ((uint16_t)msg->Req[0] << 8) + msg->Req[1];
    activationType = msg->Req[2];
    tester = DoIP_FindTester(sourceAddress);
    if (NULL == tester) {
      resCode = DOIP_RA_UNKNOWN_SA; /* @SWS_DoIP_00104 */
    } else {
      ra = doipFindRoutingActivation(tester, activationType, &raid);
      if (NULL == ra) {
        resCode = DOIP_RA_UNSUPPORTED_TYPE; /* SWS_DoIP_00160 */
      }
    }
    if (NULL != ra) {
      if ((0u != connection->Context->RAMask) && (connection->Context->TesterRef != tester)) {
        resCode = DOIP_RA_CONNECTION_IN_USE; /* @SWS_DoIP_00106*/
        ret = DOIP_E_NOT_OK;
      }
    } else {
      ret = DOIP_E_NOT_OK;
    }

    if (E_OK == ret) {
      connection->Context->Ramgr.Tester = tester;
      connection->Context->Ramgr.Raid = raid;
      if (11u == msg->PayloadLength) {
        memcpy(connection->Context->Ramgr.OEM, &msg->Req[7], 4);
      } else {
        memset(connection->Context->Ramgr.OEM, 0, sizeof(connection->Context->Ramgr.OEM));
      }
      connection->Context->Ramgr.State = DOIP_RA_SOCKET_HANDLER;
      ret = DoIP_RoutingActivationManager(connection, msg, &resCode);
    }

    if ((DOIP_E_PENDING != ret) || (DOIP_RA_PENDING_CONFIRMATION == resCode)) {
      DoIP_BuildRoutineActivationResponse(msg, sourceAddress, resCode);
    }
    if ((DOIP_E_PENDING == ret) && (DOIP_RA_PENDING_CONFIRMATION == resCode)) {
      (void)doipTpSendResponse(connection, msg->Res, msg->ResLen); /* @SWS_DoIP_00114 */
    }
    if (DOIP_E_NOT_OK == ret) {
      connection->Context->InactivityTimer = 1; /* close it the next MainFunction */
    }
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }
  ASLOG(DOIP, ("[%d] handle Routine Activation Request\n", rxPduId));
  return ret;
}

static void DoIP_HandleRoutineActivationMain() {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection;
  uint16_t i;
  uint8_t resCode;
  Std_ReturnType ret;
  boolean sendResponse;
  DoIP_MsgType msg;
  uint8_t logcalMsg[DOIP_SHORT_MSG_LOCAL_BUFFER_SIZE];
  msg.Res = logcalMsg;
  msg.ResLen = sizeof(logcalMsg);

  for (i = 0; i < config->MaxTesterConnections; i++) {
    connection = &config->TesterConnections[i];
    resCode = DOIP_RA_NO_RES_CODE;
    if (DOIP_CON_CLOSED != connection->Context->State) {
      if (DOIP_RA_IDLE != connection->Context->Ramgr.State) {
        ret = DoIP_RoutingActivationManager(connection, &msg, &resCode);
        sendResponse = FALSE;
        if (DOIP_E_NOT_OK == ret) {
          connection->Context->InactivityTimer = 1; /* close it the next MainFunction */
          sendResponse = TRUE;
        } else if (E_OK == ret) {
          connection->Context->InactivityTimer = config->GeneralInactivityTime;
          sendResponse = TRUE;
        } else if ((DOIP_E_PENDING == ret) && (DOIP_RA_PENDING_CONFIRMATION == resCode)) {
          sendResponse = TRUE; /* @SWS_DoIP_00114 */
        } else {
          /* do nothing */
        }
        if (TRUE == sendResponse) {
          DoIP_BuildRoutineActivationResponse(&msg, connection->Context->Ramgr.Tester->TesterSA,
                                              resCode);
          (void)doipTpSendResponse(connection, msg.Res, msg.ResLen);
        }
      }
    }
  }
}

static Std_ReturnType DoIP_IfHandleMessage(PduIdType rxPduId, DoIP_MsgType *msg, uint8_t *nack) {
  Std_ReturnType ret = E_OK;

  switch (msg->PayloadType) {
  case DOIP_VID_REQUEST:
    ret = DoIP_HandleVIDRequest(rxPduId, msg, nack);
    break;
  case DOIP_VID_REQUEST_WITH_EID:
    ret = DoIP_HandleVIDRequestWithEID(rxPduId, msg, nack);
    break;
  case DOIP_VID_REQUEST_WITH_VIN:
    ret = DoIP_HandleVIDRequestWithVIN(rxPduId, msg, nack);
    break;
  case DOIP_VAN_MSG_OR_VIN_RESPONCE:
    /* @SWS_DoIP_00293 */
    ret = DOIP_E_NOT_OK_SILENT;
    break;
  case DOIP_ENTITY_STATUS_REQUEST:
    ret = DoIP_HandleEntityStatusRequest(rxPduId, msg, nack);
    break;
  case DOIP_DIAGNOSTIC_POWER_MODE_INFORMATION_REQUEST:
    ret = DoIP_HandleDiagnosticPowerModeInfoRequest(rxPduId, msg, nack);
    break;
  default:
    /* @SWS_DoIP_00016 */
    *nack = DOIP_UNKNOW_PAYLOAD_TYPE_NACK;
    ret = E_NOT_OK;
    break;
  }

  return ret;
}

static const DoIP_TargetAddressType *
doipFindTargetAddress(const DoIP_TesterType *tester, const DoIP_TesterConnectionType *connection,
                      uint16_t ta) {
  const DoIP_TargetAddressType *TargetAddressRef = NULL;
  const DoIP_RoutingActivationType *ra;
  int i, j;

  for (i = 0; (i < tester->NumOfRoutingActivations) && (NULL == TargetAddressRef); i++) {
    if (0u != (connection->Context->RAMask & (1u << i))) {
      ra = tester->RoutingActivationRefs[i];
      for (j = 0; (j < ra->NumOfTargetAddressRefs) && (NULL == TargetAddressRef); j++) {
        if (ta == ra->TargetAddressRefs[j]->TargetAddress) {
          TargetAddressRef = ra->TargetAddressRefs[j];
          ASLOG(DOIP, ("target address %x is %u\n", ta, j));
        }
      }
    }
  }

  return TargetAddressRef;
}

static Std_ReturnType DoIP_IsTaConfigured(const DoIP_TesterType *tester, uint16_t ta) {
  Std_ReturnType ret = E_NOT_OK;
  const DoIP_RoutingActivationType *ra;
  int i, j;

  for (i = 0; (i < tester->NumOfRoutingActivations) && (E_NOT_OK == ret); i++) {
    ra = tester->RoutingActivationRefs[i];
    for (j = 0; (j < ra->NumOfTargetAddressRefs) && (E_NOT_OK == ret); j++) {
      if (ta == ra->TargetAddressRefs[j]->TargetAddress) {
        ret = E_OK;
      }
    }
  }

  return ret;
}

static void DoIP_ResetFramedRx(const DoIP_TesterConnectionType *connection) {
  DoIP_MessageContextType *msgCtx = &connection->Context->Msg;

  /* Keep TargetAddressRef for Dcm's asynchronous UDS response; it is cleared
   * when the connection context is reset on reopen. */
  msgCtx->PayloadLength = 0u;
  msgCtx->Index = 0u;
  msgCtx->PayloadType = DOIP_INVALID_PAYLOAD_TYPE;
  msgCtx->State = DOIP_MSG_IDLE;
}

/* @SWS_DoIP_00138: build the diagnostic ack/nack in place in the per-connection
 * cache. The received payload (SA[9..10], TA[11..12], UDS[13..]) is already
 * staged there, so only the 8B header and the 5B ack prefix [8..12] are written
 * and the echoed UDS bytes stay untouched at [13..]. */
static void DoIP_ReplyDiagMsg(const DoIP_TesterConnectionType *connection, DoIP_MsgType *msg,
                              uint8_t resCode) {
  DoIP_MessageContextType *msgCtx = &connection->Context->Msg;
  uint8_t *cache = connection->CacheBuf;
  PduLengthType resLen = 5u;
  uint16_t payloadType = DOIP_DIAGNOSTIC_MESSAGE_POSITIVE_ACK;
  uint16_t echoMax = 0u;
  PduLengthType udsLen = 0u;
  uint8_t sa0, sa1;

  msg->Res = cache;
  if (NULL != connection->Context->TesterRef) {
    echoMax = connection->Context->TesterRef->NumByteDiagAckNack;
  }
  if (msgCtx->Index > DOIP_DIAG_ADDR_LEN) {
    udsLen = msgCtx->Index - DOIP_DIAG_ADDR_LEN;
  }
  if (udsLen > echoMax) {
    udsLen = echoMax;
  }
  resLen += udsLen;
  if (0x0u != resCode) {
    payloadType = DOIP_DIAGNOSTIC_MESSAGE_NEGATIVE_ACK;
  }
  /* Save SA[9..10] before overwriting [8..12] with TA + SA + ackCode. */
  sa0 = cache[DOIP_CACHE_DATA_OFFSET + 0u];
  sa1 = cache[DOIP_CACHE_DATA_OFFSET + 1u];
  cache[DOIP_HEADER_LENGTH + 0u] = cache[DOIP_CACHE_DATA_OFFSET + 2u];
  cache[DOIP_HEADER_LENGTH + 1u] = cache[DOIP_CACHE_DATA_OFFSET + 3u];
  cache[DOIP_HEADER_LENGTH + 2u] = sa0;
  cache[DOIP_HEADER_LENGTH + 3u] = sa1;
  cache[DOIP_HEADER_LENGTH + 4u] = resCode;
  DoIP_FillHeader(cache, payloadType, resLen);
  msg->ResLen = DOIP_HEADER_LENGTH + resLen;
}

/* @SWS_DoIP_00123/00124/00127: validate SA/TA from the cached diagnostic
 * payload (SA[9..10], TA[11..12]); returns E_OK with *targetAddressRef set,
 * or DOIP_E_NOT_OK with the 0x8003 diagnostic *resCode. */
static Std_ReturnType DoIP_DiagCheckAddress(const DoIP_TesterConnectionType *connection,
                                            const DoIP_TargetAddressType **targetAddressRef,
                                            uint8_t *resCode) {
  Std_ReturnType ret = DOIP_E_NOT_OK;
  const uint8_t *cache = connection->CacheBuf;
  uint16_t sa =
    ((uint16_t)cache[DOIP_CACHE_DATA_OFFSET + 0u] << 8) + cache[DOIP_CACHE_DATA_OFFSET + 1u];
  uint16_t ta =
    ((uint16_t)cache[DOIP_CACHE_DATA_OFFSET + 2u] << 8) + cache[DOIP_CACHE_DATA_OFFSET + 3u];
  *resCode = 0x0u;

  *targetAddressRef = NULL;
  if ((0u == connection->Context->RAMask) || (NULL == connection->Context->TesterRef)) {
    *resCode = DOIP_DIAG_INVALID_SA; /* @SWS_DoIP_00123 */
    ASLOG(DOIPE, ("not activated\n"));
  } else if (sa != connection->Context->TesterRef->TesterSA) {
    ASLOG(DOIPE, ("sa %X not right, expected %X\n", sa, connection->Context->TesterRef->TesterSA));
    *resCode = DOIP_DIAG_INVALID_SA; /* @SWS_DoIP_00123 */
  } else {
    *targetAddressRef = doipFindTargetAddress(connection->Context->TesterRef, connection, ta);
    if (NULL == *targetAddressRef) {
      ret = DoIP_IsTaConfigured(connection->Context->TesterRef, ta);
      if (E_OK == ret) {
        *resCode = DOIP_DIAG_TARGET_UNREACHABLE; /* @SWS_DoIP_00127 */
      } else {
        *resCode = DOIP_DIAG_UNKNOWN_TA; /* @SWS_DoIP_00124 */
      }
      ret = DOIP_E_NOT_OK;
    } else {
      ret = E_OK;
    }
  }

  return ret;
}

/* Forward one UDS part to PduR. Return codes:
 *   E_OK          - UDS segment accepted; when a suppressed-response
 *                   TesterPresent is discarded by Dcm (BUFREQ_E_BUSY),
 *                   no PduR reception was started and State stays
 *                   DOIP_MSG_RX_UDS
 *   DOIP_E_NOT_OK - 0x8003 diagnostic negative ack built in msg->Res by
 *                   DoIP_ReplyDiagMsg()
 * On the first accepted UDS part, TargetAddressRef is saved and State
 * advances to DOIP_MSG_RX_UDS_ACTIVE; all other Rx state transitions are
 * owned by DoIP_SoAdTpCopyRxData(). The header length check is already done
 * there too. */
static Std_ReturnType DoIP_HandleDiagnosticMessage(PduIdType rxPduId, DoIP_MsgType *msg) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection =
    &config->TesterConnections[config->RxPduIdToConnectionMap[rxPduId]];
  DoIP_MessageContextType *msgCtx = &connection->Context->Msg;
  const DoIP_TargetAddressType *TargetAddressRef = NULL;
  uint8_t resCode = 0xFFu;
  PduIdType targetPduId = 0u;
  BufReq_ReturnType bufReq;
  PduInfoType pduInfo;
  PduLengthType bufferSize;
  boolean testerPresentDiscarded = FALSE;

  pduInfo.SduDataPtr = (uint8_t *)msg->Req;
  pduInfo.SduLength = msg->ReqLen;
  pduInfo.MetaDataPtr = NULL;

  /* Start PduR reception on the first UDS part. */
  if (DOIP_MSG_RX_UDS == msgCtx->State) {
    ret = DoIP_DiagCheckAddress(connection, &TargetAddressRef, &resCode);
    if (E_OK == ret) {
      bufReq = PduR_DoIPStartOfReception(TargetAddressRef->RxPduId, &pduInfo,
                                         msgCtx->PayloadLength - DOIP_DIAG_ADDR_LEN, &bufferSize);
      if (BUFREQ_E_BUSY == bufReq) {
        if ((DOIP_DIAG_PREFIX_STAGE_LEN == msgCtx->PayloadLength) &&
            (DOIP_DIAG_UDS_LOOKAHEAD == msg->ReqLen) && (0x3Eu == msg->Req[0]) &&
            (0x80u == msg->Req[1])) {
          /* @SWS_Dcm_00557/01145: Dcm refreshes S3Server and discards a
           * suppressed-response TesterPresent with BUFREQ_E_BUSY. No PduR
           * reception was started; DoIP_TpStreamUds() still sends the 0x8002
           * ack once Index reaches PayloadLength. */
          testerPresentDiscarded = TRUE;
        } else {
          resCode = DOIP_DIAG_TP_ERROR; /* @SWS_DoIP_00174 */
          ret = DOIP_E_NOT_OK;
        }
      } else if (BUFREQ_OK != bufReq) {
        resCode = DOIP_DIAG_TP_ERROR;
        ret = DOIP_E_NOT_OK;
      }
    }
  }

  if ((E_OK == ret) && (FALSE == testerPresentDiscarded)) {
    if (DOIP_MSG_RX_UDS == msgCtx->State) {
      targetPduId = TargetAddressRef->RxPduId;
    } else {
      targetPduId = msgCtx->TargetAddressRef->RxPduId;
    }
    bufReq = PduR_DoIPCopyRxData(targetPduId, &pduInfo, &bufferSize);
    if (BUFREQ_OK != bufReq) {
      PduR_DoIPRxIndication(targetPduId, E_NOT_OK);
      resCode = DOIP_DIAG_TP_ERROR;
      ret = DOIP_E_NOT_OK;
    } else if (DOIP_MSG_RX_UDS == msgCtx->State) {
      msgCtx->TargetAddressRef = TargetAddressRef;
      msgCtx->State = DOIP_MSG_RX_UDS_ACTIVE;
    } else {
      /* do nothing */
    }
  }

  if (DOIP_E_NOT_OK == ret) {
    DoIP_ReplyDiagMsg(connection, msg, resCode);
  }

  ASLOG(DOIP, ("[%d] handle Diagnostic Message\n", rxPduId));

  return ret;
}

static Std_ReturnType DoIP_HandleAliveCheckRequest(PduIdType rxPduId, DoIP_MsgType *msg,
                                                   uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;

  if (0u == msg->PayloadLength) {
    DoIP_FillHeader(msg->Res, DOIP_ALIVE_CHECK_RESPONSE, 2);
    msg->Res[DOIP_HEADER_LENGTH + 0u] = (config->LogicalAddress >> 8) & 0xFF;
    msg->Res[DOIP_HEADER_LENGTH + 1u] = config->LogicalAddress & 0xFF;
    msg->ResLen = DOIP_HEADER_LENGTH + 2;
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }

  ASLOG(DOIP, ("[%d] handle Alive Check Request\n", rxPduId));

  return ret;
}

static Std_ReturnType DoIP_HandleAliveCheckResponse(PduIdType rxPduId, DoIP_MsgType *msg,
                                                    uint8_t *nack) {
  Std_ReturnType ret = E_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection =
    &config->TesterConnections[config->RxPduIdToConnectionMap[rxPduId]];
  uint16_t sa;

  if (2 == msg->PayloadLength) {
    sa = ((uint16_t)msg->Req[0] << 8) + msg->Req[1];
    if ((NULL == connection->Context->TesterRef) ||
        (sa != connection->Context->TesterRef->TesterSA)) {
      /* @SWS_DoIP_00141 */
      ASLOG(
        DOIPE,
        ("sa %X not right, expected %X, close it\n", sa,
         (NULL != connection->Context->TesterRef) ? connection->Context->TesterRef->TesterSA : 0u));
      ret = DOIP_E_NOT_OK_SILENT;
      connection->Context->InactivityTimer = 1; /* close it the next MainFunction */
    } else {
      connection->Context->IsAlive = TRUE;
      connection->Context->AliveCheckResponseTimer = 0;
      msg->ResLen = 0; /* no response */
    }
  } else {
    *nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
    ret = E_NOT_OK;
  }

  ASLOG(DOIP, ("[%d] handle Alive Check Response\n", rxPduId));

  return ret;
}

static void DoIP_HandleInactivityTimer(void) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection;
  uint16_t i;

  for (i = 0; i < config->MaxTesterConnections; i++) {
    connection = &config->TesterConnections[i];
    if (DOIP_CON_CLOSED != connection->Context->State) {
      if (connection->Context->InactivityTimer > 0) {
        connection->Context->InactivityTimer--;
        if (0u == connection->Context->InactivityTimer) { /* @SWS_DoIP_00144 */
          ASLOG(DOIP, ("Tester SoCon %d InactivityTimer timeout\n", i));
          SoAd_CloseSoCon(connection->SoConId, TRUE);
          memset(connection->Context, 0, sizeof(DoIP_TesterConnectionContextType));
        }
      }
    }
  }
}

static void DoIP_HandleAliveCheckResponseTimer(void) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection;
  uint16_t i;

  for (i = 0; i < config->MaxTesterConnections; i++) {
    connection = &config->TesterConnections[i];
    if (DOIP_CON_CLOSED != connection->Context->State) {
      if (connection->Context->AliveCheckResponseTimer > 0) {
        connection->Context->AliveCheckResponseTimer--;
        if (0u == connection->Context->AliveCheckResponseTimer) {
          ASLOG(DOIP, ("Tester SoCon %d AliveCheckResponseTimer timeout\n", i));
          SoAd_CloseSoCon(connection->SoConId, TRUE);
          memset(connection->Context, 0, sizeof(DoIP_TesterConnectionContextType));
        }
      }
    }
  }
}

static void DoIP_HandleVehicleAnnouncement(void) {
  Std_ReturnType ret;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  uint16_t i;
  PduInfoType PduInfo;
  uint8_t logcamMsg[DOIP_SHORT_MSG_LOCAL_BUFFER_SIZE];

  for (i = 0; i < config->NumOfUdpVehicleAnnouncementConnections; i++) {
    if (DOIP_CON_CLOSED != config->UdpVehicleAnnouncementConnections[i].Context->State) {
      if (config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementTimer > 0) {
        config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementTimer--;
        if (0u == config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementTimer) {
          ASLOG(DOIP, ("Udp %d VehicleAnnouncement\n", i));
          PduInfo.SduLength = DoIP_SetupVehicleAnnouncementResponse(logcamMsg);
          PduInfo.SduDataPtr = logcamMsg;
          PduInfo.MetaDataPtr = NULL;
          ret = SoAd_IfTransmit(config->UdpVehicleAnnouncementConnections[i].SoAdTxPdu, &PduInfo);
          if (E_OK == ret) {
            config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementCounter++;
            if (config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementCounter <
                config->VehicleAnnouncementCount) {
              config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementTimer =
                config->VehicleAnnouncementInterval;
            }
          } else { /* retry the next time as maybe lwip netif not linked up */
            config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementTimer = 1;
          }
        }
      }
    }
  }
}

/* ================================ [ FUNCTIONS ] ==============================================
 */
void DoIP_Init(const DoIP_ConfigType *configPtr) {
  uint16_t i;
  uint16_t j;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  for (i = 0; i < config->NumOfUdpVehicleAnnouncementConnections; i++) {
    memset(config->UdpVehicleAnnouncementConnections[i].Context, 0,
           sizeof(DoIP_UdpVehicleAnnouncementConnectionContextType));
  }
  for (i = 0; i < config->MaxTesterConnections; i++) {
    memset(config->TesterConnections[i].Context, 0, sizeof(DoIP_TesterConnectionContextType));
  }

  for (i = 0; i < config->NumOfTargetAddresss; i++) {
    for (j = 0; j < config->TargetAddresss[i].NumTargetNodes; j++) {
      memset(config->TargetAddresss[i].TargetNodes[j].Context, 0,
             sizeof(DoIP_TargetNodeContextType));
    }
  }
}

void DoIP_ActivationLineSwitchActive(void) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  DoIP_ContextType *context = &DoIP_Context;
  uint16_t i;

  if (DOIP_ACTIVATION_LINE_INACTIVE == context->ActivationLineState) {
    ASLOG(DOIP, ("switch to active\n"));
    context->ActivationLineState = DOIP_ACTIVATION_LINE_ACTIVE;
    /* @SWS_DoIP_00204 @SWS_DoIP_00306 */
    for (i = 0; i < config->NumOfTcpConnections; i++) {
      if (config->TcpConnections[i].RequestAddressAssignment) {
        SoAd_OpenSoCon(config->TcpConnections[i].SoConId);
      }
    }
    for (i = 0; i < config->NumOfUdpConnections; i++) {
      if (config->UdpConnections[i].RequestAddressAssignment) {
        SoAd_OpenSoCon(config->UdpConnections[i].SoConId);
      }
    }
    for (i = 0; i < config->NumOfUdpVehicleAnnouncementConnections; i++) {
      if (config->UdpVehicleAnnouncementConnections[i].RequestAddressAssignment) {
        SoAd_OpenSoCon(config->UdpVehicleAnnouncementConnections[i].SoConId);
      }
    }
  }
}

void DoIP_ActivationLineSwitchInactive(void) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  DoIP_ContextType *context = &DoIP_Context;
  uint16_t i;
  if (DOIP_ACTIVATION_LINE_ACTIVE == context->ActivationLineState) {
    ASLOG(DOIP, ("switch to inactive\n")); /* @SWS_DoIP_00234 */
    for (i = 0; i < config->NumOfTcpConnections; i++) {
      if (config->TcpConnections[i].RequestAddressAssignment) {
        SoAd_CloseSoCon(config->TcpConnections[i].SoConId, TRUE);
      }
    }
    for (i = 0; i < config->NumOfUdpConnections; i++) {
      if (config->UdpConnections[i].RequestAddressAssignment) {
        SoAd_CloseSoCon(config->UdpConnections[i].SoConId, TRUE);
      }
    }
    for (i = 0; i < config->NumOfUdpVehicleAnnouncementConnections; i++) {
      if (config->UdpVehicleAnnouncementConnections[i].RequestAddressAssignment) {
        SoAd_CloseSoCon(config->UdpVehicleAnnouncementConnections[i].SoConId, TRUE);
        config->UdpVehicleAnnouncementConnections[i].Context->State = DOIP_CON_CLOSED;
      }
    }
    for (i = 0; i < config->MaxTesterConnections; i++) {
      if (DOIP_CON_CLOSED != config->TesterConnections[i].Context->State) {
        SoAd_CloseSoCon(config->TesterConnections[i].SoConId, TRUE);
        config->TesterConnections[i].Context->State = DOIP_CON_CLOSED;
      }
    }
    context->ActivationLineState = DOIP_ACTIVATION_LINE_INACTIVE;
  }
}

void DoIP_ActivationLineSwitch(uint8_t interfaceId, boolean *active) {
  DoIP_ContextType *context = &DoIP_Context;
  boolean bActive;

  DET_VALIDATE(0u == interfaceId, 0x0e, DOIP_E_INVALID_PARAMETER, return);
  DET_VALIDATE(NULL != active, 0x0e, DOIP_E_PARAM_POINTER, return);

  (void)interfaceId; /* only support 1 interface */
  if (DOIP_ACTIVATION_LINE_ACTIVE == context->ActivationLineState) {
    bActive = TRUE;
  } else {
    bActive = FALSE;
  }

  if (TRUE == *active) {
    DoIP_ActivationLineSwitchActive();
  } else {
    DoIP_ActivationLineSwitchInactive();
  }

  *active = bActive;
}

void DoIP_TriggerVehicleAnnouncement(uint8_t interfaceId) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  DoIP_ContextType *context = &DoIP_Context;

  DET_VALIDATE(0u == interfaceId, 0x0d, DOIP_E_INVALID_PARAMETER, return);

  if (DOIP_ACTIVATION_LINE_ACTIVE == context->ActivationLineState) {
    config->UdpVehicleAnnouncementConnections[0].Context->AnnouncementTimer =
      config->InitialVehicleAnnouncementTime;
    config->UdpVehicleAnnouncementConnections[0].Context->AnnouncementCounter = 0;
  }
}

void DoIP_SoConModeChg(SoAd_SoConIdType soConId, SoAd_SoConModeType mode) {
  Std_ReturnType ret = E_NOT_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  DoIP_ContextType *context = &DoIP_Context;
  const DoIP_TesterConnectionType *connection = NULL;
  const DoIP_TargetAddressType *targetAddressRef = NULL;
  const DoIP_TargetNodeType *targetNode = NULL;
  uint16_t i;
  uint16_t j;

  for (i = 0; i < config->NumOfTcpConnections; i++) {
    if (soConId == config->TcpConnections[i].SoConId) {
      ASLOG(DOIP, ("Tcp %d SoCon mode %d\n", i, mode));
      ret = E_OK;
      break;
    }
  }

  for (i = 0; (i < config->NumOfUdpConnections) && (E_NOT_OK == ret); i++) {
    if (soConId == config->UdpConnections[i].SoConId) {
      ASLOG(DOIP, ("Udp SoCon %d mode %d\n", i, mode));
      ret = E_OK;
    }
  }

  for (i = 0; i < config->NumOfUdpVehicleAnnouncementConnections; i++) {
    if (soConId == config->UdpVehicleAnnouncementConnections[i].SoConId) {
      if (SOAD_SOCON_ONLINE == mode) { /* @SWS_DoIP_00205 */
        asAssert(DOIP_ACTIVATION_LINE_ACTIVE == context->ActivationLineState);
        config->UdpVehicleAnnouncementConnections[i].Context->State = DOIP_CON_OPEN;
        config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementTimer =
          config->InitialVehicleAnnouncementTime;
        config->UdpVehicleAnnouncementConnections[i].Context->AnnouncementCounter = 0;
      }
      ASLOG(DOIP, ("UdpVehicleAnnouncement SoCon %d mode %d\n", i, mode));
      ret = E_OK;
      break;
    }
  }

  for (i = 0; (i < config->MaxTesterConnections) && (E_NOT_OK == ret); i++) {
    if (soConId == config->TesterConnections[i].SoConId) {
      if (SOAD_SOCON_ONLINE == mode) { /* @SWS_DoIP_00143 */
        asAssert(DOIP_ACTIVATION_LINE_ACTIVE == context->ActivationLineState);
        memset(config->TesterConnections[i].Context, 0, sizeof(DoIP_TesterConnectionContextType));
        DoIP_ResetFramedRx(&config->TesterConnections[i]);
        config->TesterConnections[i].Context->InactivityTimer = config->InitialInactivityTime;
        config->TesterConnections[i].Context->State = DOIP_CON_OPEN;
      } else if (SOAD_SOCON_OFFLINE == mode) {
        connection = &config->TesterConnections[i];
        targetAddressRef = connection->Context->Msg.TargetAddressRef;
        if (DOIP_MSG_RX_UDS_ACTIVE == connection->Context->Msg.State) {
          if (NULL != targetAddressRef) {
            PduR_DoIPRxIndication(targetAddressRef->RxPduId, E_NOT_OK);
          }
        }
        /* SoAd will not deliver TxConfirmation for the closed SoCon: abort any
         * in-flight/pending UDS response owned by this connection so the target
         * node TX state does not stay stuck in TX_ACTIVE/TX. */
        if (NULL != targetAddressRef) {
          for (j = 0u; j < targetAddressRef->NumTargetNodes; j++) {
            targetNode = &targetAddressRef->TargetNodes[j];
            if (DOIP_MSG_TX_ACTIVE == targetNode->Context->State) {
              PduR_DoIPTxConfirmation(targetNode->TxPduId, E_NOT_OK);
              targetNode->Context->State = DOIP_MSG_IDLE;
              targetNode->Context->TpSduLength = 0u;
              targetNode->Context->Index = 0u;
            } else if (DOIP_MSG_TX == targetNode->Context->State) {
              targetNode->Context->State = DOIP_MSG_IDLE;
              targetNode->Context->TpSduLength = 0u;
              targetNode->Context->Index = 0u;
            } else {
              /* do nothing */
            }
          }
        }
        memset(connection->Context, 0, sizeof(DoIP_TesterConnectionContextType));
        DoIP_ResetFramedRx(connection);
        connection->Context->State = DOIP_CON_CLOSED;
      }
      ASLOG(DOIP, ("Tester SoCon %d mode %d\n", i, mode));
      ret = E_OK;
    }
  }
}

void DoIP_SoAdIfRxIndication(PduIdType rxPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_OK;
  uint8_t nack = DOIP_INVALID_PROTOCOL_NACK;
  PduInfoType PduInfo;
  DoIP_ContextType *context = &DoIP_Context;
  DoIP_MsgType msg;
  uint8_t localMsg[DOIP_SHORT_MSG_LOCAL_BUFFER_SIZE];
  msg.Res = localMsg;
  msg.ResLen = sizeof(localMsg);

  if (rxPduId < DOIP_CONFIG->NumOfRxPduIds) {
    if (DOIP_ACTIVATION_LINE_INACTIVE == context->ActivationLineState) {
      /* @SWS_DoIP_00202 */
      ret = DOIP_E_NOT_OK_SILENT;
    }
  } else {
    ASLOG(DOIPE, ("IfRxInd with invalid RxPduId %d\n", rxPduId));
    ret = DOIP_E_NOT_OK_SILENT;
  }

  if (E_OK == ret) {
    ret = DoIP_DecodeMsg(pduInfoPtr, &msg);
    if ((E_OK == ret) && (msg.ReqLen < msg.PayloadLength)) {
      nack = DOIP_TOO_MUCH_PAYLOAD_NACK;
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    ret = DoIP_IfHandleMessage(rxPduId, &msg, &nack);
  }

  if (DOIP_E_NOT_OK_SILENT == ret) {
    /* slient as inactive or ... */
  } else {
    if (E_OK != ret) {
      DoIP_FillHeader(msg.Res, DOIP_GENERAL_HEADER_NEGATIVE_ACK, 1);
      msg.Res[8] = nack;
      msg.ResLen = 9;
    }

    PduInfo.SduDataPtr = msg.Res;
    PduInfo.MetaDataPtr = pduInfoPtr->MetaDataPtr;
    PduInfo.SduLength = msg.ResLen;
    /** @note Generally, only 1 UDP connections for DoIP */
    (void)SoAd_IfTransmit(DOIP_CONFIG->UdpConnections[0].SoAdTxPdu, &PduInfo);
  }
}

void DoIP_SoAdIfTxConfirmation(PduIdType txPduId, Std_ReturnType result) {
}

/* Handle one complete non-UDS message staged in the per-connection cache on a
 * TCP tester connection. msg->Req points at cache[9..] and the response is
 * built in the same cache with no extra memcpy. Diagnostic messages never enter
 * here: they are streamed through DoIP_TpStreamUds() -> DoIP_HandleDiagnosticMessage()
 * and finalized in DoIP_TpStreamUds().
 * Fills msg->Res with the response (or NACK code via *nack) for the caller to
 * send; no response or InactivityTimer handling is done here. */
static Std_ReturnType DoIP_TpHandleNonUds(const DoIP_TesterConnectionType *connection,
                                          PduIdType rxPduId, DoIP_MsgType *msg, uint8_t *nack) {
  Std_ReturnType r = E_OK;

  msg->Res = connection->CacheBuf;
  msg->ResLen = 0u;
  if (msg->ReqLen < msg->PayloadLength) {
    *nack = DOIP_TOO_MUCH_PAYLOAD_NACK;
    r = E_NOT_OK;
  } else {
    switch (msg->PayloadType) {
    case DOIP_ROUTING_ACTIVATION_REQUEST:
      r = DoIP_HandleRoutineActivation(rxPduId, msg, nack);
      break;
    case DOIP_ALIVE_CHECK_REQUEST:
      r = DoIP_HandleAliveCheckRequest(rxPduId, msg, nack);
      break;
    case DOIP_ALIVE_CHECK_RESPONSE:
      r = DoIP_HandleAliveCheckResponse(rxPduId, msg, nack);
      break;
    default:
      *nack = DOIP_UNKNOW_PAYLOAD_TYPE_NACK;
      r = E_NOT_OK;
      break;
    }
  }

  return r;
}

void DoIP_MainFunction(void) {
  DoIP_ContextType *context = &DoIP_Context;

  if (DOIP_ACTIVATION_LINE_ACTIVE == context->ActivationLineState) {
    DoIP_HandleInactivityTimer();
    DoIP_HandleAliveCheckResponseTimer();
    DoIP_HandleVehicleAnnouncement();
    DoIP_FlushPendingTx();
    DoIP_HandleRoutineActivationMain();
  }
}

static Std_ReturnType DoIP_FindDiagTarget(PduIdType txPduId,
                                          const DoIP_TesterConnectionType **connPtr,
                                          const DoIP_TargetNodeType **nodePtr) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection = NULL;
  const DoIP_TargetAddressType *targetAddressRef;
  const DoIP_TargetNodeType *targetNode = NULL;
  Std_ReturnType ret = E_NOT_OK;
  uint16_t i;
  uint16_t j;

  if (DOIP_ACTIVATION_LINE_ACTIVE == DoIP_Context.ActivationLineState) {
    for (i = 0u; (NULL == connection) && (i < config->MaxTesterConnections); i++) {
      if (DOIP_CON_CLOSED != config->TesterConnections[i].Context->State) {
        targetAddressRef = config->TesterConnections[i].Context->Msg.TargetAddressRef;
        if (NULL != targetAddressRef) {
          for (j = 0u; (NULL == connection) && (j < targetAddressRef->NumTargetNodes); j++) {
            if (targetAddressRef->TargetNodes[j].DoipTxPduId == txPduId) {
              connection = &config->TesterConnections[i];
              targetNode = &targetAddressRef->TargetNodes[j];
              ret = E_OK;
            }
          }
        }
      }
    }
  }
  if (E_OK == ret) {
    *connPtr = connection;
    *nodePtr = targetNode;
  }

  return ret;
}

Std_ReturnType DoIP_TpTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret;
  const DoIP_TesterConnectionType *connection = NULL;
  const DoIP_TargetNodeType *targetNode = NULL;

  /* the payload is pulled from the upper layer through PduR_DoIPCopyTxData(),
   * so a NULL SduDataPtr (e.g. the Dcm NRC 0x78 response-pending PDU) is valid,
   * only the PduInfo pointer and the length are required here. */
  DET_VALIDATE((NULL != pduInfoPtr) && (pduInfoPtr->SduLength > 0u), 0x53, DOIP_E_PARAM_POINTER,
               return E_NOT_OK);

  ret = DoIP_FindDiagTarget(txPduId, &connection, &targetNode);
  if (E_OK == ret) {
    /* RX (Msg.State) and TX (targetNode->Context->State) are independent: a
     * UDS response must not be blocked by an in-flight reception. One tester
     * connection has a single SoAdTxPdu, whose "one transmit at a time" busy
     * gate serializes multiple target nodes: a losing caller is parked in
     * DOIP_MSG_TX and flushed by DoIP_FlushPendingTx() on TxConfirmation. */
    if (DOIP_MSG_IDLE != targetNode->Context->State) {
      ASLOG(DOIPE,
            ("[%d] UDS response when state is %d\n", txPduId, targetNode->Context->State));
      ret = E_NOT_OK;
    }
  } else {
    ASLOG(DOIPE, ("[%d] no UDS request\n", txPduId));
  }

  if (E_OK == ret) {
    ASLOG(DOIP, ("[%d] UDS response, len = %d, PduR Tx %u\n", txPduId, pduInfoPtr->SduLength,
                 targetNode->TxPduId));
    /* @SWS_DoIP_00284: let SoAd/TLS pull header + payload chunk by chunk in
     * DoIP_SoAdTpCopyTxData(); no whole-message buffer on either stack version.
     * The active state must be set before calling it because the callback is
     * queried synchronously inside SoAd_TpTransmit()/TLS_IfTransmit(). */
    targetNode->Context->State = DOIP_MSG_TX_ACTIVE;
    targetNode->Context->TpSduLength = pduInfoPtr->SduLength;
    targetNode->Context->Index = 0u;
    ret = doipTpSendResponse(connection, NULL, DOIP_HEADER_LENGTH + 4u + pduInfoPtr->SduLength);
    if (E_OK != ret) {
      /* @SWS_DoIP_00230: TP busy -> keep the request pending and retry from
       * DoIP_SoAdTpTxConfirmation() or DoIP_MainFunction(). */
      targetNode->Context->State = DOIP_MSG_TX;
      ret = E_OK;
    }
  }

  return ret;
}

/* @SWS_DoIP_00031: find the diagnostic message in the requested Tx state. */
static boolean DoIP_FindTcpTxTarget(PduIdType id, DoIP_MessageStateType state,
                                    const DoIP_TesterConnectionType **connPtr,
                                    const DoIP_TargetNodeType **nodePtr) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection = NULL;
  const DoIP_TargetAddressType *targetAddressRef;
  const DoIP_TargetNodeType *targetNode = NULL;
  uint16_t i;
  uint16_t j;
  boolean found = FALSE;

  for (i = 0u; (i < config->MaxTesterConnections) && (FALSE == found); i++) {
    connection = &config->TesterConnections[i];
    if ((DOIP_CON_CLOSED != connection->Context->State) && (id == connection->SoAdTxPdu) &&
        (NULL != connection->Context->Msg.TargetAddressRef)) {
      targetAddressRef = connection->Context->Msg.TargetAddressRef;
      for (j = 0u; j < targetAddressRef->NumTargetNodes; j++) {
        if (state == targetAddressRef->TargetNodes[j].Context->State) {
          targetNode = &targetAddressRef->TargetNodes[j];
          found = TRUE;
          break;
        }
      }
    }
  }
  if (TRUE == found) {
    *connPtr = connection;
    *nodePtr = targetNode;
  }

  return found;
}

BufReq_ReturnType DoIP_SoAdTpCopyTxData(PduIdType id, const PduInfoType *info,
                                        const RetryInfoType *retry,
                                        PduLengthType *availableDataPtr) {
  const DoIP_TesterConnectionType *connection = NULL;
  const DoIP_TargetNodeType *targetNode = NULL;
  PduInfoType pduInfo;
  PduLengthType totalLen;
  PduLengthType offset;
  PduLengthType want;
  PduLengthType prefixCopy;
  PduLengthType payloadWant;
  PduLengthType left = 0u;
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;
  uint16_t sa;
  uint16_t ta;
  boolean found;

  DET_VALIDATE(NULL != DOIP_CONFIG, 0x43, DOIP_E_UNINIT, return BUFREQ_E_NOT_OK);
  DET_VALIDATE((NULL != info) && (NULL != availableDataPtr), 0x43, DOIP_E_PARAM_POINTER,
               return BUFREQ_E_NOT_OK);
  /* @SWS_DoIP_00031: SoAd passes retry == NULL because TcpIpV2 keeps the
   * copied bytes in its TCP TxBuffer until the peer ACKs them; TCP-level
   * retransmission never re-invokes this callback (TP_DATARETRY). */
  (void)retry;

  found = DoIP_FindTcpTxTarget(id, DOIP_MSG_TX_ACTIVE, &connection, &targetNode);
  if (TRUE == found) {
    totalLen = DOIP_HEADER_LENGTH + 4u + targetNode->Context->TpSduLength;
    offset = targetNode->Context->Index;
    if (0u == info->SduLength) {
      /* @SWS_DoIP_00224/00231: query remaining bytes of the DoIP message. */
      *availableDataPtr = (offset < totalLen) ? (totalLen - offset) : 0u;
      ret = BUFREQ_OK;
    } else if (offset < totalLen) {
      want = info->SduLength;
      if (want > (totalLen - offset)) {
        want = totalLen - offset;
      }
      prefixCopy = 0u;
      ret = BUFREQ_OK;
      if (offset < (DOIP_HEADER_LENGTH + 4u)) {
        /* TCPIP_TCP_TX_BUFFER_SIZE >= DOIP_HEADER_LENGTH + 4, so the header
         * and SA/TA are never split across chunks: setup them directly in
         * info->SduDataPtr without a local prefix buffer or memcpy. */
        if ((0u != offset) || (want < (DOIP_HEADER_LENGTH + 4u))) {
          ret = BUFREQ_E_NOT_OK;
        } else {
          sa = targetNode->TargetAddress;
          ta = connection->Context->TesterRef->TesterSA;
          DoIP_FillHeader(info->SduDataPtr, DOIP_DIAGNOSTIC_MESSAGE,
                          4u + targetNode->Context->TpSduLength);
          info->SduDataPtr[DOIP_HEADER_LENGTH + 0u] = (sa >> 8) & 0xFF;
          info->SduDataPtr[DOIP_HEADER_LENGTH + 1u] = sa & 0xFF;
          info->SduDataPtr[DOIP_HEADER_LENGTH + 2u] = (ta >> 8) & 0xFF;
          info->SduDataPtr[DOIP_HEADER_LENGTH + 3u] = ta & 0xFF;
          prefixCopy = DOIP_HEADER_LENGTH + 4u;
        }
      }
      payloadWant = (BUFREQ_OK == ret) ? (want - prefixCopy) : 0u;
      if ((BUFREQ_OK == ret) && (payloadWant > 0u)) {
        pduInfo.SduDataPtr = &info->SduDataPtr[prefixCopy];
        pduInfo.SduLength = payloadWant;
        pduInfo.MetaDataPtr = NULL;
        /* @SWS_DoIP_00233: forward payload pull to PduR (Dcm) directly. */
        ret = PduR_DoIPCopyTxData(targetNode->TxPduId, &pduInfo, NULL, &left);
        if (BUFREQ_OK == ret) {
          prefixCopy += pduInfo.SduLength;
        }
      }
      if (BUFREQ_OK == ret) {
        targetNode->Context->Index = offset + prefixCopy;
        *availableDataPtr =
          (targetNode->Context->Index < totalLen) ? (totalLen - targetNode->Context->Index) : 0u;
      }
    } else {
      *availableDataPtr = 0u;
      ret = BUFREQ_OK;
    }
  }

  return ret;
}

/* @SWS_DoIP_00230: start a diagnostic response that was deferred while the
 * SoAd TCP connection was busy with another transmit. */
static void DoIP_FlushPendingTx(void) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection;
  const DoIP_TargetAddressType *targetAddressRef;
  const DoIP_TargetNodeType *targetNode;
  Std_ReturnType ret;
  uint16_t i;
  uint16_t j;

  for (i = 0u; i < config->MaxTesterConnections; i++) {
    connection = &config->TesterConnections[i];
    if ((DOIP_CON_CLOSED != connection->Context->State) &&
        (NULL != connection->Context->Msg.TargetAddressRef)) {
      targetAddressRef = connection->Context->Msg.TargetAddressRef;
      for (j = 0u; j < targetAddressRef->NumTargetNodes; j++) {
        targetNode = &targetAddressRef->TargetNodes[j];
        if (DOIP_MSG_TX == targetNode->Context->State) {
          targetNode->Context->State = DOIP_MSG_TX_ACTIVE;
          ret = doipTpSendResponse(connection, NULL,
                                   DOIP_HEADER_LENGTH + 4u + targetNode->Context->TpSduLength);
          if (E_OK != ret) {
            targetNode->Context->State = DOIP_MSG_TX;
          }
          break;
        }
      }
    }
  }
}

void DoIP_SoAdTpTxConfirmation(PduIdType id, Std_ReturnType result) {
  const DoIP_TesterConnectionType *connection = NULL;
  const DoIP_TargetNodeType *targetNode = NULL;
  boolean found;

  DET_VALIDATE(NULL != DOIP_CONFIG, 0x48, DOIP_E_UNINIT, return);

  found = DoIP_FindTcpTxTarget(id, DOIP_MSG_TX_ACTIVE, &connection, &targetNode);
  if (TRUE == found) {
    /* @SWS_DoIP_00229/00233: release the streaming TX state and forward the
     * confirmation to PduR. */
    targetNode->Context->State = DOIP_MSG_IDLE;
    PduR_DoIPTxConfirmation(targetNode->TxPduId, result);
    if (E_OK == result) {
      ASLOG(DOIP, ("[%d] send UDS response done\n", id));
    }
  }
  /* SoAd TxPduId has been released before this callback; a deferred DoIP
   * diagnostic response can now be started. */
  DoIP_FlushPendingTx();
}

/* UDP IF Rx: complete datagram; TLS ciphertext is consumed by TLS itself and
 * DoIP-over-TLS plaintext arrives via the standard TP callbacks below. */
void DoIP_RxIndication(PduIdType rxPduId, const PduInfoType *info) {
  DoIP_SoAdIfRxIndication(rxPduId, info);
}

/* ======================== Standard TP Rx over SoAd ========================= */
/* @SWS_DoIP_00207: optional connection-level TP start; only validates
 * activation line and RxPduId mapping (@SWS_DoIP_00202/00101). */
BufReq_ReturnType DoIP_SoAdTpStartOfReception(PduIdType rxPduId, const PduInfoType *info,
                                              PduLengthType tpSduLength,
                                              PduLengthType *bufferSizePtr) {
  BufReq_ReturnType ret = BUFREQ_OK;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  DoIP_ContextType *context = &DoIP_Context;

  if (rxPduId < DOIP_CONFIG->NumOfRxPduIds) {
    if (DOIP_ACTIVATION_LINE_INACTIVE == context->ActivationLineState) {
      /* @SWS_DoIP_00202 */
      ret = BUFREQ_E_NOT_OK;
    } else {
      if (DOIP_CONFIG->RxPduIdToConnectionMap[rxPduId] >= config->MaxTesterConnections) {
        /* @SWS_DoIP_00101 */
        ret = BUFREQ_E_NOT_OK;
        ASLOG(DOIPE, ("rxPduId %d get invalid connection map\n", rxPduId));
      }
    }
  } else {
    ASLOG(DOIPE, ("TpStartOfReception with invalid rxPduId %d\n", rxPduId));
    ret = BUFREQ_E_NOT_OK;
  }

  return ret;
}

static const DoIP_TesterConnectionType *DoIP_TpFindConnection(PduIdType rxPduId) {
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection = NULL;
  uint16_t connIdx;

  if ((rxPduId < config->NumOfRxPduIds) &&
      (DOIP_ACTIVATION_LINE_ACTIVE == DoIP_Context.ActivationLineState)) {
    connIdx = config->RxPduIdToConnectionMap[rxPduId];
    if (connIdx < config->MaxTesterConnections) {
      connection = &config->TesterConnections[connIdx];
    }
  }

  return connection;
}

/* Abort an in-flight PduR reception and reset framed Rx state: called when a
 * new frame starts before the previous one ended. */
static void DoIP_TpAbortFramedRx(const DoIP_TesterConnectionType *connection) {
  DoIP_MessageContextType *msgCtx = &connection->Context->Msg;

  if (DOIP_MSG_RX_UDS_ACTIVE == msgCtx->State) {
    if (NULL != msgCtx->TargetAddressRef) {
      PduR_DoIPRxIndication(msgCtx->TargetAddressRef->RxPduId, E_NOT_OK);
    }
  }
  DoIP_ResetFramedRx(connection);
}

/* @SWS_DoIP_00212/00218/00221/00259: forward UDS bytes to PduR as Index grows.
 * Called only once SA/TA + UDS lookahead are staged. SA/TA are skipped by the
 * payload offset; cached UDS bytes go first, then the tail beyond CacheSize
 * from SoAd's Rx slice. Index is owned by DoIP_SoAdTpCopyRxData(); on
 * completion this function builds the 0x8002 ack in msg->Res and commits
 * PduR_DoIPRxIndication(E_OK), otherwise it propagates the return code of
 * DoIP_HandleDiagnosticMessage(). */
static Std_ReturnType DoIP_TpStreamUds(const DoIP_TesterConnectionType *connection,
                                       PduIdType rxPduId, const uint8_t *data, PduLengthType len,
                                       DoIP_MsgType *msg) {
  DoIP_MessageContextType *msgCtx = &connection->Context->Msg;
  PduLengthType end = msgCtx->Index;
  PduLengthType prev = end - len;
  PduLengthType staged = (PduLengthType)(connection->CacheSize - DOIP_CACHE_DATA_OFFSET);
  PduLengthType pos = DOIP_DIAG_ADDR_LEN;
  Std_ReturnType r = E_OK;

  if (end < staged) {
    staged = end;
  }
  if (prev > pos) {
    pos = prev;
  }
  msg->Res = connection->CacheBuf;
  msg->ResLen = 0u;

  /* step 1: UDS bytes cached from this or earlier DoIP_SoAdTpCopyRxData calls */
  if (pos < staged) {
    msg->Req = &connection->CacheBuf[DOIP_CACHE_DATA_OFFSET + pos];
    msg->ReqLen = staged - pos;
    r = DoIP_HandleDiagnosticMessage(rxPduId, msg);
  }

  /* step 2: UDS bytes beyond the cache in the current SoAd Rx slice */
  if ((E_OK == r) && (staged < end)) {
    if (pos < staged) {
      pos = staged;
    }
    msg->Req = &data[pos - prev];
    msg->ReqLen = end - pos;
    r = DoIP_HandleDiagnosticMessage(rxPduId, msg);
  }

  if (E_OK == r) {
    if (msgCtx->Index >= msgCtx->PayloadLength) {
      DoIP_ReplyDiagMsg(connection, msg, 0x0u);
      if ((DOIP_MSG_RX_UDS_ACTIVE == msgCtx->State) &&
          (NULL != msgCtx->TargetAddressRef)) {
        /* TargetAddressRef stays for the asynchronous Dcm response; TX is
         * gated by targetNode->Context->State, not by this Rx state. */
        PduR_DoIPRxIndication(msgCtx->TargetAddressRef->RxPduId, E_OK);
      }
    } else {
      r = DOIP_E_PENDING;
    }
  }

  return r;
}

/* @SWS_DoIP_00208/00214/00218/00259: SoAd owns message begin/end and stages
 * exactly HeaderLen bytes, then streams only that message's payload here.
 * SduLength == 0 is the start of a new frame: decode/classify the header
 * directly from SoAd's staged bytes. Index always grows by each payload slice;
 * unless in DROP, the leading bytes are staged into CacheBuf[9 + Index] while
 * Index < CacheSize - 9, and the cache serves both the UDS ack and short
 * responses as their Tx buffer without a second copy.
 * Return-code contract at the unified exit below:
 *   E_OK                 - normal reply set up in msg.Res; send it
 *   E_NOT_OK             - general header nack pending in nack; build and send it
 *   DOIP_E_NOT_OK        - error reply set up in msg.Res by UDS/non-UDS handler
 *   DOIP_E_PENDING       - frame not drained yet; no reply, refresh timer
 *   DOIP_E_NOT_OK_SILENT - silent reject; no reply
 * Rx state transitions happen here, in DoIP_HandleDiagnosticMessage(),
 * in DoIP_TpStreamUds() and in DoIP_ResetFramedRx().
 * A bad protocol version rejects the frame immediately; all other replies are
 * sent at the unified exit as soon as they are built, while the rest of the
 * frame is still drained until Index reaches PayloadLength. */
BufReq_ReturnType DoIP_SoAdTpCopyRxData(PduIdType rxPduId, const PduInfoType *pduInfoPtr,
                                        PduLengthType *bufferSizePtr) {
  BufReq_ReturnType ret = BUFREQ_OK;
  Std_ReturnType r = DOIP_E_NOT_OK_SILENT;
  const DoIP_ConfigType *config = DOIP_CONFIG;
  const DoIP_TesterConnectionType *connection = NULL;
  DoIP_MessageContextType *msgCtx = NULL;
  DoIP_MsgType msg;
  PduInfoType hdrInfo;
  PduLengthType len = 0u;
  PduLengthType left = 0u;
  PduLengthType cacheCap = 0u;
  uint8_t nack = DOIP_NO_NACK;

  msg.Res = NULL;
  msg.ResLen = 0u;

  /* step 1: DET validation: lower layer (SoAd) always calls header with
   * SduLength == 0, SduDataPtr != NULL and *bufferSizePtr == DOIP_HEADER_LENGTH;
   * any violation is a developer error, not a protocol nack. DET_VALIDATE
   * expands to no code in release builds. */
  DET_VALIDATE(NULL != config, 0x44, DOIP_E_UNINIT, return BUFREQ_E_NOT_OK);
  DET_VALIDATE(rxPduId < config->NumOfRxPduIds, 0x44, DOIP_E_INVALID_PDU_SDU_ID,
               return BUFREQ_E_NOT_OK);
  DET_VALIDATE((NULL != pduInfoPtr) && (NULL != bufferSizePtr), 0x44, DOIP_E_PARAM_POINTER,
               return BUFREQ_E_NOT_OK);
  DET_VALIDATE((0u == pduInfoPtr->SduLength) || (NULL != pduInfoPtr->SduDataPtr), 0x44,
               DOIP_E_PARAM_POINTER, return BUFREQ_E_NOT_OK);
  DET_VALIDATE((0u != pduInfoPtr->SduLength) ||
                 ((NULL != pduInfoPtr->SduDataPtr) && (DOIP_HEADER_LENGTH == *bufferSizePtr)),
               0x44, DOIP_E_INVALID_PARAMETER, return BUFREQ_E_NOT_OK);
  *bufferSizePtr = 0u;
  /* Activation line may be switched off: no tester connection, silent reject. */
  connection = DoIP_TpFindConnection(rxPduId);
  if (NULL == connection) {
    r = DOIP_E_NOT_OK_SILENT;
    ret = BUFREQ_E_NOT_OK;
  } else {
    msgCtx = &connection->Context->Msg;
    cacheCap = (PduLengthType)(connection->CacheSize - DOIP_CACHE_DATA_OFFSET);
    msg.Res = connection->CacheBuf;
    msg.PayloadLength = msgCtx->PayloadLength;
    msg.PayloadType = msgCtx->PayloadType;
    r = E_OK;
  }

  /* step 2: frame start: abort any in-flight reception, decode and classify header */
  if ((NULL != msgCtx) && (0u == pduInfoPtr->SduLength)) {
    DoIP_TpAbortFramedRx(connection);
    memcpy(connection->CacheBuf, pduInfoPtr->SduDataPtr, DOIP_HEADER_LENGTH);
    hdrInfo.SduDataPtr = connection->CacheBuf;
    hdrInfo.SduLength = DOIP_HEADER_LENGTH;
    hdrInfo.MetaDataPtr = NULL;
    r = DoIP_DecodeMsg(&hdrInfo, &msg);
    if (E_OK != r) {
      /* Bad protocol version: PayloadLength cannot be trusted, send the general
       * header NACK immediately and reject the frame instead of draining it. */
      nack = DOIP_INVALID_PROTOCOL_NACK;
      ret = BUFREQ_E_NOT_OK;
      r = E_NOT_OK;
    } else {
      msgCtx->PayloadType = msg.PayloadType;
      msgCtx->PayloadLength = msg.PayloadLength;
      if (DOIP_DIAGNOSTIC_MESSAGE == msg.PayloadType) {
        /* UDS: staged prefix + streamed slice by slice to PduR */
        if (msg.PayloadLength < DOIP_DIAG_PREFIX_LENGTH) {
          nack = DOIP_INVALID_PAYLOAD_LENGTH_NACK;
          msgCtx->State = DOIP_MSG_RX_DROP;
          r = E_NOT_OK;
        } else {
          msgCtx->State = DOIP_MSG_RX_UDS;
        }
      } else if ((DOIP_ROUTING_ACTIVATION_REQUEST != msg.PayloadType) &&
                 (DOIP_ALIVE_CHECK_REQUEST != msg.PayloadType) &&
                 (DOIP_ALIVE_CHECK_RESPONSE != msg.PayloadType)) {
        /* @SWS_DoIP_00016: unknown payload type takes precedence over size. */
        nack = DOIP_UNKNOW_PAYLOAD_TYPE_NACK;
        msgCtx->State = DOIP_MSG_RX_DROP;
        r = E_NOT_OK;
      } else if (msg.PayloadLength > cacheCap) {
        /* non-UDS: short control message staged in the cache */
        nack = DOIP_TOO_MUCH_PAYLOAD_NACK;
        msgCtx->State = DOIP_MSG_RX_DROP;
        r = E_NOT_OK;
      } else {
        msgCtx->State = DOIP_MSG_RX_SHORT;
      }
    }
  } else if ((NULL != msgCtx) && (DOIP_MSG_RX_DROP == msgCtx->State)) {
    /* @SWS_DoIP_00214: drop the frame silently until the next header */
    r = DOIP_E_NOT_OK_SILENT;
  } else {
    /* OK */
  }

  /* step 3: payload slice: always grow Index and stage into CacheBuf[9 + Index] */
  if ((NULL != msgCtx) && (0u != pduInfoPtr->SduLength)) {
    left = 0u;
    if (msgCtx->Index < msgCtx->PayloadLength) {
      left = msgCtx->PayloadLength - msgCtx->Index;
    }
    len = left;
    if (pduInfoPtr->SduLength < left) {
      len = pduInfoPtr->SduLength;
    }
    if (DOIP_MSG_RX_DROP != msgCtx->State) {
      /* Do not touch the cache once the drop nack has been built there. */
      if (msgCtx->Index < cacheCap) {
        left = cacheCap - msgCtx->Index;
        if (left > len) {
          left = len;
        }
        memcpy(&connection->CacheBuf[DOIP_CACHE_DATA_OFFSET + msgCtx->Index], pduInfoPtr->SduDataPtr,
               (size_t)left);
      }
    }
    msgCtx->Index = msgCtx->Index + len;
    if ((0u != len) && ((DOIP_MSG_RX_UDS == msgCtx->State) ||
                        (DOIP_MSG_RX_UDS_ACTIVE == msgCtx->State))) {
      /* Stage until SA/TA + UDS bytes are in the cache (payload Index >=
       * prefix, i.e. cache offset > 8B header + SA/TA), so DoIP_TpStreamUds()
       * starts with SA/TA ready and UDS bytes to copy to PduR. A 3E 80 message
       * needs the 2-byte UDS lookahead. */
      left = DOIP_DIAG_PREFIX_LENGTH;
      if (DOIP_DIAG_PREFIX_STAGE_LEN <= msgCtx->PayloadLength) {
        left = DOIP_DIAG_PREFIX_STAGE_LEN;
      }
      if (msgCtx->Index >= left) {
        r = DoIP_TpStreamUds(connection, rxPduId, pduInfoPtr->SduDataPtr, len, &msg);
        if (DOIP_E_NOT_OK == r) {
          msgCtx->State = DOIP_MSG_RX_DROP;
        } else {
          /* do nothing */
        }
      }
    }
  }

  /* step 4: dispatch a completed short non-UDS message (including header-only) */
  if (E_OK == r) {
    if (DOIP_MSG_RX_SHORT == msgCtx->State) {
      if (msgCtx->Index >= msgCtx->PayloadLength) {
        msg.Req = &connection->CacheBuf[DOIP_CACHE_DATA_OFFSET];
        msg.ReqLen = msgCtx->Index;
        r = DoIP_TpHandleNonUds(connection, rxPduId, &msg, &nack);
      } else { /* continue to wait all message to be received */
        r = DOIP_E_PENDING;
      }
    }
  }

  if (E_NOT_OK == r) {
    DoIP_FillHeader(msg.Res, DOIP_GENERAL_HEADER_NEGATIVE_ACK, 1);
    msg.Res[DOIP_HEADER_LENGTH] = nack;
    msg.ResLen = DOIP_HEADER_LENGTH + 1;
  }

  /* step 5: unified return-code check and single reply setup */
  if (DOIP_E_NOT_OK_SILENT == r) {
    /* silent */
  } else if (DOIP_E_PENDING == r) {
    connection->Context->InactivityTimer = config->GeneralInactivityTime;
  } else {
    /* no matter OK or NOT OK, the response is already built in msg.Res --> CacheBuf */
    (void)doipTpSendResponse(connection, msg.Res, msg.ResLen);
    /* DOIP_E_NOT_OK may have armed a 1-tick close (e.g. failed RA): keep it. */
    if (DOIP_E_NOT_OK != r) {
      connection->Context->InactivityTimer = config->GeneralInactivityTime;
    }
  }

  if (BUFREQ_OK == ret) {
    left = 0u;
    if (msgCtx->PayloadLength > msgCtx->Index) {
      left = msgCtx->PayloadLength - msgCtx->Index;
    }
    if (0u == left) {
      DoIP_ResetFramedRx(connection);
    }
    *bufferSizePtr = left;
  } else {
    if (NULL != connection) {
      DoIP_ResetFramedRx(connection);
    }
    *bufferSizePtr = 0u;
  }

  return ret;
}

/* @SWS_DoIP_00200, @SWS_SoAd_00641: connection-level event only (once on
 * socket close). Framed Rx abort/reset is owned by DoIP_SoAdTpCopyRxData() and
 * DoIP_SoConModeChg(), so nothing to do here. */
void DoIP_SoAdTpRxIndication(PduIdType rxPduId, Std_ReturnType result) {
  (void)rxPduId;
  (void)result;
}

void DoIP_GetVersionInfo(Std_VersionInfoType *versionInfo) {
  DET_VALIDATE(NULL != versionInfo, 0x00, DOIP_E_PARAM_POINTER, return);

  versionInfo->VendorId = STD_VENDOR_ID_AS;
  versionInfo->ModuleId = MODULE_ID_DOIP;
  versionInfo->SwMajorVersion = 4;
  versionInfo->SwMinorVersion = 0;
  versionInfo->SwPatchVersion = 5;
}

/** @brief release notes
 * - 4.0.1: Fix assignment instead of comparison in protocol check issue.
 * - 4.0.2: Support optional OEM for routing activation response.
 * - 4.0.3: Fix memory leak issue during socket close.
 * - 4.0.4: Add target address config check and diag message error handling.
 * - 4.0.5: Allow NULL SduDataPtr in DoIP_TpTransmit (payload pulled via PduR_DoIPCopyTxData).
 */
