/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Socket Adaptor AUTOSAR CP R23-11 (Document ID 416)
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "SoAd_Priv.h"
#include "TcpIpV2_Cfg.h"
#include "NetMem.h"
#include <string.h>
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static const SoAd_SocketConnectionConfigType *SoAd_FindSoCon(uint16_t soConId);
static SoAd_SocketContextType *SoAd_FindContext(uint16_t soConId);
static const SoAd_PduRouteConfigType *SoAd_FindPduRoute(PduIdType txPduId);
static uint16_t SoAd_FindRouteSoCon(const SoAd_PduRouteConfigType *route);
static uint8_t SoAd_ScoreSoCon(TcpIp_SocketIdType socketId, uint16_t soConId, uint32_t remoteAddr,
                               uint16_t remotePort);
static uint16_t SoAd_FindSocketSoCon(TcpIp_SocketIdType socketId,
                                     const TcpIp_SockAddrType *remoteAddrPtr);
static void SoAd_SetMode(uint16_t soConId, SoAd_SoConModeType mode);
static uint8_t SoAd_GetOpenRef(const SoAd_SocketContextType *context);
static boolean SoAd_IsClosePending(const SoAd_SocketContextType *context);
static void SoAd_AddOpenRef(SoAd_SocketContextType *context);
static void SoAd_RemoveOpenRef(SoAd_SocketContextType *context);
static void SoAd_LatchClose(SoAd_SocketContextType *context);
static void SoAd_ClearClosePending(SoAd_SocketContextType *context);
static void SoAd_EndTpRx(uint16_t soConId, Std_ReturnType result);
static Std_ReturnType SoAd_DoIfTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr);
static Std_ReturnType SoAd_DoTpTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr);
static void SoAd_ContinueTpTx(uint16_t soConId);
static Std_ReturnType SoAd_TransmitPdu(uint16_t soConId);
static void SoAd_DeferTxConfirmation(uint16_t soConId, PduIdType txPduId, boolean isIf,
                                     Std_ReturnType result);
static void SoAd_CancelTxConfirmation(uint16_t soConId, PduIdType txPduId);
static Std_ReturnType SoAd_AllocSocket(TcpIp_DomainType domain, TcpIp_ProtocolType protocol,
                                       TcpIp_SocketIdType *sockIdPtr);
static uint16_t SoAd_FindNextSoConOnSocket(TcpIp_SocketIdType socketId, uint16_t startIdx);
static uint16_t SoAd_FindGroupBySocket(TcpIp_SocketIdType socketId);
static TcpIp_SocketIdType SoAd_GetGroupSocket(uint16_t groupIdx);
static void SoAd_SetGroupSocket(uint16_t groupIdx, TcpIp_SocketIdType sockId);
static void SoAd_HandleLocalIpAddrState(uint16_t gi, TcpIp_IpAddrStateType State);
static void SoAd_AbortSocket(TcpIp_SocketIdType socketId);
static boolean SoAd_IsGroupSocketRequired(uint16_t groupIdx);
static void SoAd_ReleaseGroupSocket(uint16_t groupIdx);
static void SoAd_RxUdpPduHeader(uint16_t soConId, const SoAd_SocketRouteConfigType *route,
                                const SoAd_UpperLayerCallbacksType *upper,
                                const PduInfoType *pduInfo);
static void SoAd_RxUdp(uint16_t soConId, const SoAd_SocketRouteConfigType *route,
                       const SoAd_UpperLayerCallbacksType *upper,
                       const SoAd_SocketConnectionGroupConfigType *group,
                       const PduInfoType *pduInfo);
static void SoAd_DispatchRx(TcpIp_SocketIdType SocketId, uint16_t soConId,
                            const TcpIp_SockAddrType *RemoteAddrPtr, const uint8_t *BufPtr,
                            uint16_t Length);
static void SoAd_ResetTcpFrame(SoAd_SocketContextType *context);
static boolean SoAd_IsPduHeaderIdValid(uint16_t soConId, uint32_t headerId);
static void SoAd_RxTcpPduHeader(TcpIp_SocketIdType SocketId, uint16_t soConId,
                                const SoAd_SocketRouteConfigType *route,
                                const SoAd_UpperLayerCallbacksType *upper,
                                SoAd_SocketContextType *context, const PduInfoType *pduInfo);
static void SoAd_RxTcpFramed(TcpIp_SocketIdType SocketId, uint16_t soConId,
                             const SoAd_SocketRouteConfigType *route,
                             const SoAd_UpperLayerCallbacksType *upper,
                             const SoAd_SocketConnectionGroupConfigType *group,
                             SoAd_SocketContextType *context, const PduInfoType *pduInfo);
static void SoAd_RxTcpTpStream(TcpIp_SocketIdType SocketId, uint16_t soConId,
                               const SoAd_SocketRouteConfigType *route,
                               const SoAd_UpperLayerCallbacksType *upper,
                               SoAd_SocketContextType *context, const PduInfoType *pduInfo);
static void SoAd_RxTcpDirect(TcpIp_SocketIdType SocketId, const SoAd_SocketRouteConfigType *route,
                             const SoAd_UpperLayerCallbacksType *upper,
                             SoAd_SocketContextType *context, const PduInfoType *pduInfo);
static Std_ReturnType SoAd_TransmitRoutingGroup(SoAd_RoutingGroupIdType id, uint16_t onlySoConId);
static void SoAd_RxConfirm(TcpIp_SocketIdType SocketId, uint16_t Length);
static void SoAd_RxDrop(TcpIp_SocketIdType SocketId, uint16_t Length);
static void SoAd_GetUdpRemoteAddr(const SoAd_SocketContextType *context, const uint8_t *metaDataPtr,
                                  TcpIp_SockAddrType *remoteAddrPtr);
static Std_ReturnType SoAd_StartTx(uint16_t soConId, PduIdType txPduId,
                                   const PduInfoType *pduInfoPtr,
                                   const SoAd_PduRouteConfigType *route, boolean isIf);
static void SoAd_WriteTxHeader(uint8_t *BufPtr, uint32_t headerId, PduLengthType payloadLen);
static BufReq_ReturnType SoAd_PullTxData(SoAd_SocketContextType *context,
                                         const SoAd_UpperLayerCallbacksType *upper, uint8_t *BufPtr,
                                         PduLengthType *BufLengthPtr);
static Std_ReturnType SoAd_AcceptOnGroup(uint16_t gi, TcpIp_SocketIdType SocketId,
                                         TcpIp_SocketIdType SocketIdConnected,
                                         const TcpIp_SockAddrType *RemoteAddrPtr);
Std_ReturnType SoAd_CloseSoCon(SoAd_SoConIdType soConId, boolean abort);
/* ================================ [ DATAS     ] ============================================== */
static const SoAd_ConfigType *soAdConfig = NULL;
static uint32_t soAdMeasDropTcp;
static uint32_t soAdMeasDropUdp;
/* ================================ [ LOCALS    ] ============================================== */
static const SoAd_SocketConnectionConfigType *SoAd_FindSoCon(uint16_t soConId) {
  const SoAd_SocketConnectionConfigType *soCon = NULL;

  if ((NULL != soAdConfig) && (soConId < soAdConfig->NumOfSoCons)) {
    soCon = &soAdConfig->SoCons[soConId];
  }

  return soCon;
}

static SoAd_SocketContextType *SoAd_FindContext(uint16_t soConId) {
  SoAd_SocketContextType *context = NULL;

  if ((NULL != soAdConfig) && (soConId < soAdConfig->NumOfSoCons)) {
    context = &soAdConfig->Contexts[soConId];
  }

  return context;
}

static const SoAd_PduRouteConfigType *SoAd_FindPduRoute(PduIdType txPduId) {
  const SoAd_PduRouteConfigType *route = NULL;

  if ((NULL != soAdConfig) && (txPduId < soAdConfig->PduIdMapSize)) {
    uint16_t idx = soAdConfig->PduIdToRouteIdxMap[txPduId];
    if (SOAD_IDX_INVALID != idx) {
      route = &soAdConfig->PduRoutes[idx];
    }
  }

  return route;
}

static const SoAd_SocketRouteConfigType *SoAd_FindSocketRoute(uint16_t rxPduId, uint16_t soConId) {
  const SoAd_SocketRouteConfigType *route = NULL;
  uint16_t idx;

  if ((NULL != soAdConfig) && (rxPduId < soAdConfig->RxPduIdMapSize)) {
    /* RxPduId namespaces are per upper layer (DoIP, SD, SOME/IP, UdpNm),
     * so several routes may share one RxPduId; walk the static chain and
     * match the resolved SoConId as well. */
    idx = soAdConfig->RxPduIdToSocketRouteIdxMap[rxPduId];
    while (SOAD_IDX_INVALID != idx) {
      if (soAdConfig->SocketRoutes[idx].SoConId == soConId) {
        route = &soAdConfig->SocketRoutes[idx];
        break;
      }
      idx = soAdConfig->SocketRouteNextOnRxPduId[idx];
    }
  }

  return route;
}

static boolean SoAd_IsRoutingEnabled(uint16_t routingGroupIdx) {
  boolean enabled = FALSE;

  if ((NULL != soAdConfig) && (routingGroupIdx < soAdConfig->NumOfRoutingGroups)) {
    enabled = soAdConfig->RoutingGroupStates[routingGroupIdx];
  }

  return enabled;
}

static const SoAd_UpperLayerCallbacksType *SoAd_GetUpperLayer(uint16_t groupIdx) {
  const SoAd_UpperLayerCallbacksType *upper = NULL;

  if ((NULL != soAdConfig) && (groupIdx < soAdConfig->NumOfGroups)) {
    upper = soAdConfig->Groups[groupIdx].UpperLayer;
  }

  return upper;
}

static void SoAd_SetMode(uint16_t soConId, SoAd_SoConModeType mode) {
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  const SoAd_UpperLayerCallbacksType *upper = NULL;

  if ((NULL != context) && (NULL != soCon)) {
    SchM_Enter_SoAd_SOAD_DATA();
    if (context->Mode != (uint8_t)mode) {
      context->Mode = (uint8_t)mode;
      upper = SoAd_GetUpperLayer(soCon->GroupIdx);
    }
    SchM_Exit_SoAd_SOAD_DATA();
    if ((NULL != upper) && (NULL != upper->SoConModeChg)) {
      upper->SoConModeChg((SoAd_SoConIdType)soConId, mode);
    }
  }
}

static uint8_t SoAd_GetOpenRef(const SoAd_SocketContextType *context) {
  return (uint8_t)(context->OpenRefCnt & SOAD_OPENREF_MASK);
}

static boolean SoAd_IsClosePending(const SoAd_SocketContextType *context) {
  boolean pending = FALSE;

  if (0u != (context->OpenRefCnt & SOAD_CLOSE_PENDING)) {
    pending = TRUE;
  }

  return pending;
}

static void SoAd_AddOpenRef(SoAd_SocketContextType *context) {
  uint8_t ref;

  SchM_Enter_SoAd_SOAD_DATA();
  ref = SoAd_GetOpenRef(context);
  if (ref < SOAD_OPENREF_MASK) {
    ref++;
  }
  context->OpenRefCnt = (uint8_t)((context->OpenRefCnt & SOAD_CLOSE_PENDING) | ref);
  SchM_Exit_SoAd_SOAD_DATA();
}

static void SoAd_RemoveOpenRef(SoAd_SocketContextType *context) {
  uint8_t ref;

  SchM_Enter_SoAd_SOAD_DATA();
  ref = SoAd_GetOpenRef(context);
  if (ref > 0u) {
    ref--;
  }
  context->OpenRefCnt = (uint8_t)((context->OpenRefCnt & SOAD_CLOSE_PENDING) | ref);
  SchM_Exit_SoAd_SOAD_DATA();
}

static void SoAd_LatchClose(SoAd_SocketContextType *context) {
  SchM_Enter_SoAd_SOAD_DATA();
  context->OpenRefCnt |= SOAD_CLOSE_PENDING;
  SchM_Exit_SoAd_SOAD_DATA();
}

static void SoAd_ClearClosePending(SoAd_SocketContextType *context) {
  SchM_Enter_SoAd_SOAD_DATA();
  context->OpenRefCnt &= (uint8_t)(~SOAD_CLOSE_PENDING);
  SchM_Exit_SoAd_SOAD_DATA();
}

/* @SWS_SoAd_00641, @SWS_DoIP_00200: TpRxIndication is a connection-level event,
 * called once when the socket is closed (or TP reception cancelled), never per
 * upper-layer message. */
static void SoAd_EndTpRx(uint16_t soConId, Std_ReturnType result) {
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  const SoAd_UpperLayerCallbacksType *upper = NULL;

  if ((NULL != soCon) && (NULL != context)) {
    SoAd_ResetTcpFrame(context);
    if (TRUE == context->RxTpActive) {
      context->RxTpActive = FALSE;
      upper = SoAd_GetUpperLayer(soCon->GroupIdx);
      if ((NULL != upper) && (NULL != upper->TpRxIndication) &&
          (SOAD_INVALID_PDU_ID != soCon->RxPduId)) {
        upper->TpRxIndication(soCon->RxPduId, result);
      }
    }
  }
}

static uint16_t SoAd_FindRouteSoCon(const SoAd_PduRouteConfigType *route) {
  uint16_t soConId;

  if (SOAD_INVALID_PDU_ID != route->DestSoConId) {
    soConId = route->DestSoConId;
  } else {
    soConId = (uint16_t)(soAdConfig->Groups[route->GroupIdx].SoConBase);
  }

  return soConId;
}

static uint8_t SoAd_ScoreSoCon(TcpIp_SocketIdType socketId, uint16_t soConId, uint32_t remoteAddr,
                               uint16_t remotePort) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[soCon->GroupIdx];
  boolean filterEnabled = group->MsgAcceptanceFilterEnabled;
  boolean ipSet = soCon->RemoteAddrSet;
  boolean portSet = soCon->RemotePortSet;
  boolean ipMatch = ipSet && ((0u == soCon->RemoteAddr) || (soCon->RemoteAddr == remoteAddr));
  boolean portMatch = portSet && ((0u == soCon->RemotePort) || (soCon->RemotePort == remotePort));
  boolean ipExact = ipSet && (0u != soCon->RemoteAddr) && (soCon->RemoteAddr == remoteAddr);
  boolean portExact = portSet && (0u != soCon->RemotePort) && (soCon->RemotePort == remotePort);
  uint8_t score = 0u;

  /* SWS_SoAd_00680 step 1 + SWS_SoAd_00635 */
  if ((FALSE == filterEnabled) || ipSet || portSet) {
    /* Dynamic TCP accepted socket has a single bound SoCon (SWS_SoAd_00636). */
    if ((FALSE == filterEnabled) && (soAdConfig->Contexts[soConId].SocketId == socketId)) {
      score = 0xFFu; /* exact bound socket: immediate match */
    } else if (ipExact && portExact) {
      /* SWS_SoAd_00680 step 2 priority: (a) IP&Port > (b) IP > (c) Port > (d) wildcards */
      score = 4u;
    } else if (ipExact) {
      score = 3u;
    } else if (portExact) {
      score = 2u;
    } else if (ipMatch || portMatch || (FALSE == filterEnabled)) {
      score = 1u;
    } else {
      score = 0u;
    }
  }

  return score;
}

/* Runtime lookup by scanning Contexts[].SocketId: this is the single source of
 * truth, so no reverse SocketId map can become stale. */
static uint16_t SoAd_FindNextSoConOnSocket(TcpIp_SocketIdType socketId, uint16_t startIdx) {
  uint16_t soConId = SOAD_IDX_INVALID;
  uint16_t i;

  if ((NULL != soAdConfig) && (TCPIP_SOCKETID_INVALID != socketId)) {
    for (i = startIdx; i < soAdConfig->NumOfSoCons; i++) {
      if (soAdConfig->Contexts[i].SocketId == socketId) {
        soConId = i;
        break;
      }
    }
  }

  return soConId;
}

static uint16_t SoAd_FindGroupBySocket(TcpIp_SocketIdType socketId) {
  uint16_t gi = SOAD_IDX_INVALID;
  uint16_t i;
  uint16_t soConId;

  if ((NULL != soAdConfig) && (TCPIP_SOCKETID_INVALID != socketId)) {
    /* The group socket (shared UDP socket or TCP listen socket) is owned by
     * GroupContexts[], not by any particular SoCon. */
    for (i = 0u; i < soAdConfig->NumOfGroups; i++) {
      if (soAdConfig->GroupContexts[i].SocketId == socketId) {
        gi = i;
        break;
      }
    }
    if (SOAD_IDX_INVALID == gi) {
      /* Accepted TCP / client sockets are stored on their SoCon context. */
      soConId = SoAd_FindNextSoConOnSocket(socketId, 0u);
      if (SOAD_IDX_INVALID != soConId) {
        gi = soAdConfig->SoCons[soConId].GroupIdx;
      }
    }
  }

  return gi;
}

/* The group socket (shared UDP socket or TCP listen socket) is owned by the
 * group context, not by any particular SoCon. */
static TcpIp_SocketIdType SoAd_GetGroupSocket(uint16_t groupIdx) {
  return soAdConfig->GroupContexts[groupIdx].SocketId;
}

static void SoAd_SetGroupSocket(uint16_t groupIdx, TcpIp_SocketIdType sockId) {
  soAdConfig->GroupContexts[groupIdx].SocketId = sockId;
}

static void SoAd_HandleLocalIpAddrState(uint16_t gi, TcpIp_IpAddrStateType State) {
  uint16_t j;
  uint16_t soConId;
  SoAd_SocketContextType *context;

  if (TCPIP_IPADDR_STATE_ASSIGNED == State) {
    /* Nothing to reset: the group owns no payload buffers. */
  } else {
    TcpIp_SocketIdType groupSock = SoAd_GetGroupSocket(gi);

    if (TCPIP_SOCKETID_INVALID != groupSock) {
      SoAd_AbortSocket(groupSock);
      SoAd_SetGroupSocket(gi, TCPIP_SOCKETID_INVALID);
    }
    for (j = 0u; j < soAdConfig->Groups[gi].NumOfSoCons; j++) {
      soConId = (uint16_t)(soAdConfig->Groups[gi].SoConBase + j);
      context = &soAdConfig->Contexts[soConId];
      if (TCPIP_SOCKETID_INVALID != context->SocketId) {
        if (context->SocketId != groupSock) {
          SoAd_AbortSocket(context->SocketId);
        }
        context->SocketId = TCPIP_SOCKETID_INVALID;
      }
      SoAd_SetMode(soConId, SOAD_SOCON_OFFLINE);
    }
  }
}

/* SWS_SoAd_00680: best match of remote IP address and port.
 * Only SoCons bound to this socket at runtime are visited. */
static uint16_t SoAd_FindSocketSoCon(TcpIp_SocketIdType socketId,
                                     const TcpIp_SockAddrType *remoteAddrPtr) {
  uint16_t i = SoAd_FindNextSoConOnSocket(socketId, 0u);
  uint16_t best = SOAD_IDX_INVALID;
  uint8_t bestScore = 0u;
  uint8_t score;

  if (NULL == remoteAddrPtr) {
    /* CopyTxData / TxConfirmation: first SoCon bound to this socket. */
    best = i;
  } else {
    while (SOAD_IDX_INVALID != i) {
      score = SoAd_ScoreSoCon(socketId, i, SoAdRead32(remoteAddrPtr->Addr), remoteAddrPtr->Port);
      if (0xFFu == score) {
        best = i;
        break;
      }
      if (score > bestScore) {
        bestScore = score;
        best = i;
      }
      i = SoAd_FindNextSoConOnSocket(socketId, (uint16_t)(i + 1u));
    }
  }

  return best;
}

/* @SWS_SoAd_00197, @SWS_SoAd_00198: write the PDU header in-place immediately
 * before the PDU payload in the caller-provided (EthIf Tx) buffer. */
static void SoAd_WriteTxHeader(uint8_t *BufPtr, uint32_t headerId, PduLengthType payloadLen) {
  SoAdWrite32(&BufPtr[0], headerId);
  SoAdWrite32(&BufPtr[4], payloadLen);
}

static Std_ReturnType SoAd_AllocSocket(TcpIp_DomainType domain, TcpIp_ProtocolType protocol,
                                       TcpIp_SocketIdType *sockIdPtr) {
  return TcpIpV2_SoAdGetSocket(domain, protocol, sockIdPtr);
}

static void SoAd_ResetSocketSoCons(TcpIp_SocketIdType SocketId) {
  uint16_t i = SoAd_FindNextSoConOnSocket(SocketId, 0u);

  while (SOAD_IDX_INVALID != i) {
    SoAd_CancelTxConfirmation(i, SOAD_INVALID_PDU_ID);
    soAdConfig->Contexts[i].SocketId = TCPIP_SOCKETID_INVALID;
    SoAd_EndTpRx(i, E_NOT_OK);
    SoAd_SetMode(i, SOAD_SOCON_OFFLINE);
    i = SoAd_FindNextSoConOnSocket(SocketId, (uint16_t)(i + 1u));
  }
}

static void SoAd_AbortSocket(TcpIp_SocketIdType socketId) {
  Std_ReturnType ret = TcpIpV2_Close(socketId, TRUE);

  if (E_OK != ret) {
    /* Close failure while aborting a discarded socket (teardown, bind failure
     * or stale configuration): the next SoAd_MainFunction() re-acquires a
     * socket or reports the SoCon offline, so no further recovery is possible
     * at this call site. */
  }
}

static void SoAd_ResetTx(SoAd_SocketContextType *context) {
  SchM_Enter_SoAd_SOAD_DATA();
  context->TxPduId = SOAD_INVALID_PDU_ID;
  context->TxDataPtr = NULL;
  context->TxLen = 0u;
  context->TxIsIf = FALSE;
  context->TxHeaderEnable = FALSE;
  context->TpTxWait = FALSE;
  context->TxHeaderId = 0u;
  SchM_Exit_SoAd_SOAD_DATA();
}

/* @SWS_SoAd_00650/00653: only one TCP transmit (TP or IF) is ongoing per SoCon,
 * because TcpIpV2_TcpPullAndSend() keeps a single per-socket TxBuffer until the
 * peer ACKs. The busy window is held until the upper layer TxConfirmation() is
 * issued (on TCP peer ACK or from SoAd_MainFunction() for deferred confirms),
 * so a single deferred confirmation slot per SoCon can never overflow. UDP IF
 * transmits are synchronous and need no gate (@SWS_SoAd_00653 Note). */
static boolean SoAd_IsTxReady(const SoAd_SocketContextType *context) {
  boolean ready = FALSE;

  SchM_Enter_SoAd_SOAD_DATA();
  if (SOAD_SOCON_ONLINE != context->Mode) {
    ready = FALSE;
  } else if (SOAD_INVALID_PDU_ID != context->TxPduId) {
    ready = FALSE;
  } else if (SOAD_INVALID_PDU_ID != context->TxConfirmPduId) {
    ready = FALSE;
  } else {
    ready = TRUE;
  }
  SchM_Exit_SoAd_SOAD_DATA();

  return ready;
}

/* Single outlet for upper-layer Tx confirmation (IF or TP) on the TCP peer-ACK
 * path and deferred confirms. Clear the Tx state before invoking the callback
 * so the upper layer may immediately request a new transmit from within
 * TxConfirmation(). */
static void SoAd_DeliverTxConfirmation(uint16_t soConId, PduIdType txPduId, boolean isIf,
                                       Std_ReturnType result) {
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  const SoAd_UpperLayerCallbacksType *upper = NULL;

  if (NULL != context) {
    SoAd_ResetTx(context);
  }
  if (NULL != soCon) {
    upper = SoAd_GetUpperLayer(soCon->GroupIdx);
    if (NULL != upper) {
      if (TRUE == isIf) {
        if (NULL != upper->IfTxConfirmation) {
          upper->IfTxConfirmation(txPduId, result);
        }
      } else {
        if (NULL != upper->TpTxConfirmation) {
          upper->TpTxConfirmation(txPduId, result);
        }
      }
    }
  }
}

static void SoAd_ConfirmTx(uint16_t soConId, Std_ReturnType result) {
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  PduIdType txPduId;
  boolean isIf = FALSE;

  if (NULL != context) {
    if (SOAD_INVALID_PDU_ID != context->TxPduId) {
      txPduId = context->TxPduId;
      isIf = context->TxIsIf;
      /* Drop any deferred confirmation for this PDU so a peer-ACK path never
       * produces a second confirmation in SoAd_MainFunction(). */
      SchM_Enter_SoAd_SOAD_DATA();
      context->TxConfirmPduId = SOAD_INVALID_PDU_ID;
      context->TxConfirmInfo = 0u;
      SchM_Exit_SoAd_SOAD_DATA();
      SoAd_DeliverTxConfirmation(soConId, txPduId, isIf, result);
    }
  }
}

/* Record the single deferred TCP confirmation for SoAd_MainFunction(); isIf
 * chooses the upper callback, result carries E_OK or E_NOT_OK. TxPduId stays
 * busy until delivered. */
static void SoAd_DeferTxConfirmation(uint16_t soConId, PduIdType txPduId, boolean isIf,
                                     Std_ReturnType result) {
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  SchM_Enter_SoAd_SOAD_DATA();
  if (NULL != context) {
    context->TxConfirmPduId = txPduId;
    context->TxConfirmInfo = (uint8_t)((TRUE == isIf) ? 1u : 0u) | ((E_OK == result) ? 0u : 2u);
  }
  SchM_Exit_SoAd_SOAD_DATA();
}

/* Cancel the current transmission and defer its E_NOT_OK confirmation to
 * SoAd_MainFunction(). If the transmit already completed and only awaits its
 * confirmation, override that confirmation instead of generating a second one. */
static void SoAd_CancelTxConfirmation(uint16_t soConId, PduIdType txPduId) {
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  if (NULL != context) {
    if (SOAD_INVALID_PDU_ID != context->TxPduId) {
      SoAd_DeferTxConfirmation(soConId, context->TxPduId, context->TxIsIf, E_NOT_OK);
    } else if ((SOAD_INVALID_PDU_ID != context->TxConfirmPduId) &&
               (txPduId == context->TxConfirmPduId)) {
      SchM_Enter_SoAd_SOAD_DATA();
      context->TxConfirmInfo |= 2u;
      SchM_Exit_SoAd_SOAD_DATA();
    }
  }
}

/* @SWS_SoAd_00552/00554/00558: on peer ACK the previous chunk is gone from
 * TxBuffer; ask the upper layer how much TP data is left and transmit the next
 * chunk. Confirm the PDU only when all its bytes have been confirmed. */
static void SoAd_ContinueTpTx(uint16_t soConId) {
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  const SoAd_UpperLayerCallbacksType *upper = NULL;
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  PduInfoType info;
  PduLengthType available = 0u;
  uint32_t chunkCap;
  BufReq_ReturnType bufRet = BUFREQ_E_NOT_OK;
  Std_ReturnType ret = E_NOT_OK;

  if ((NULL != soCon) && (NULL != context)) {
    upper = SoAd_GetUpperLayer(soCon->GroupIdx);
    info.SduDataPtr = NULL;
    info.SduLength = 0u;
    info.MetaDataPtr = NULL;
    if ((NULL != upper) && (NULL != upper->TpCopyTxData)) {
      bufRet = upper->TpCopyTxData(context->TxPduId, &info, NULL, &available);
    }
    if (BUFREQ_OK == bufRet) {
      context->TpTxWait = FALSE;
      if (0u < available) {
        chunkCap = TCPIP_TCP_TX_BUFFER_SIZE;
        if (TRUE == context->TxHeaderEnable) {
          chunkCap -= SOAD_PDU_HEADER_LENGTH;
        }
        context->TxLen = (available > chunkCap) ? chunkCap : available;
        ret = SoAd_TransmitPdu(soConId);
      } else {
        SoAd_ConfirmTx(soConId, E_OK);
        ret = E_OK;
      }
    } else if (BUFREQ_E_BUSY == bufRet) {
      context->TpTxWait = TRUE;
      ret = E_OK;
    }
    if (E_OK != ret) {
      SoAd_CancelTxConfirmation(soConId, SOAD_INVALID_PDU_ID);
    }
  }
}

static void SoAd_ProcessPendingTxConfirmations(void) {
  SoAd_SocketContextType *context;
  PduIdType txPduId;
  Std_ReturnType result;
  boolean isIf;
  uint16_t soConId;
  uint8_t info;

  for (soConId = 0u; soConId < soAdConfig->NumOfSoCons; soConId++) {
    context = &soAdConfig->Contexts[soConId];
    SchM_Enter_SoAd_SOAD_DATA();
    txPduId = context->TxConfirmPduId;
    info = context->TxConfirmInfo;
    context->TxConfirmPduId = SOAD_INVALID_PDU_ID;
    context->TxConfirmInfo = 0u;
    SchM_Exit_SoAd_SOAD_DATA();
    if (SOAD_INVALID_PDU_ID != txPduId) {
      isIf = (0u != (info & 1u)) ? TRUE : FALSE;
      result = (0u != (info & 2u)) ? E_NOT_OK : E_OK;
      SoAd_DeliverTxConfirmation(soConId, txPduId, isIf, result);
    }
  }
}

static void SoAd_GetUdpRemoteAddr(const SoAd_SocketContextType *context, const uint8_t *metaDataPtr,
                                  TcpIp_SockAddrType *remoteAddrPtr) {
  remoteAddrPtr->Domain = TCPIP_AF_INET;
  if (NULL != metaDataPtr) {
    *remoteAddrPtr = *(const TcpIp_SockAddrType *)metaDataPtr;
    remoteAddrPtr->Domain = TCPIP_AF_INET;
  } else {
    SoAdWrite32(remoteAddrPtr->Addr, context->RemoteAddr);
    remoteAddrPtr->Port = context->RemotePort;
  }
}

/* SWS_Tcplp_00025, SWS_SoAd_00542: DataPtr == NULL makes TcpIp acquire the
 * EthIf Tx buffer and pull the PDU (header + payload) via SoAd_CopyTxData(),
 * so SoAd holds no Tx payload buffer of its own. */
static Std_ReturnType SoAd_TransmitPdu(uint16_t soConId) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[soCon->GroupIdx];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  TcpIp_SockAddrType remoteAddr;
  PduLengthType availableLength;
  boolean forceRetrieve;
  Std_ReturnType ret;

  if (TCPIP_IPPROTO_UDP == group->Protocol) {
    remoteAddr.Domain = TCPIP_AF_INET;
    SoAdWrite32(remoteAddr.Addr, context->TxRemoteAddr);
    remoteAddr.Port = context->TxRemotePort;
    ret = TcpIpV2_UdpTransmit(context->SocketId, NULL, &remoteAddr, 0u);
  } else {
    availableLength = context->TxLen;
    if (TRUE == context->TxHeaderEnable) {
      availableLength += SOAD_PDU_HEADER_LENGTH;
    }
    /* @SWS_SoAd_00542 (IF): ForceRetrieve=TRUE; @SWS_SoAd_00554 (TP): FALSE. */
    forceRetrieve = (TRUE == context->TxIsIf) ? TRUE : FALSE;
    ret = TcpIpV2_TcpTransmit(context->SocketId, NULL, availableLength, forceRetrieve);
  }

  return ret;
}

/* Determine the length of the chunk to submit. For a TCP TP pull session the
 * authoritative value comes from <Up>_SoAdTpCopyTxData(SduLength=0)
 * (@SWS_SoAd_00552/00554), capped to one TcpIp TxBuffer; all other paths use
 * the requested SduLength directly. */
static BufReq_ReturnType SoAd_PrepareTxLen(PduIdType txPduId, const PduInfoType *pduInfoPtr,
                                           const SoAd_SocketConnectionGroupConfigType *group,
                                           boolean isIf, PduLengthType *txLenPtr,
                                           boolean *allSentPtr) {
  const SoAd_UpperLayerCallbacksType *upper = group->UpperLayer;
  PduInfoType info;
  PduLengthType available = 0u;
  PduLengthType chunkCap;
  boolean hasTpCopyTx;
  boolean tpPull;
  BufReq_ReturnType ret = BUFREQ_OK;

  *txLenPtr = pduInfoPtr->SduLength;
  *allSentPtr = TRUE;
  hasTpCopyTx = ((NULL != upper) && (NULL != upper->TpCopyTxData)) ? TRUE : FALSE;
  tpPull = ((TCPIP_IPPROTO_TCP == group->Protocol) && (FALSE == isIf) &&
            (NULL == pduInfoPtr->SduDataPtr) && (TRUE == hasTpCopyTx))
             ? TRUE
             : FALSE;
  if (TRUE == tpPull) {
    info.SduDataPtr = NULL;
    info.SduLength = 0u;
    info.MetaDataPtr = NULL;
    ret = upper->TpCopyTxData(txPduId, &info, NULL, &available);
    if (BUFREQ_OK == ret) {
      chunkCap = TCPIP_TCP_TX_BUFFER_SIZE;
      if (TRUE == group->PduHeaderEnable) {
        chunkCap -= SOAD_PDU_HEADER_LENGTH;
      }
      *allSentPtr = (available <= chunkCap) ? TRUE : FALSE;
      *txLenPtr = (available > chunkCap) ? chunkCap : available;
    }
  }

  return ret;
}

static Std_ReturnType SoAd_SubmitTx(uint16_t soConId, PduIdType txPduId,
                                    const PduInfoType *pduInfoPtr,
                                    const SoAd_PduRouteConfigType *route, boolean isIf,
                                    PduLengthType txLen) {
  const SoAd_SocketConnectionGroupConfigType *group =
    &soAdConfig->Groups[soAdConfig->SoCons[soConId].GroupIdx];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  TcpIp_SockAddrType remoteAddr;
  Std_ReturnType ret;

  SoAd_GetUdpRemoteAddr(context, pduInfoPtr->MetaDataPtr, &remoteAddr);
  SchM_Enter_SoAd_SOAD_DATA();
  context->TxPduId = txPduId;
  context->TxIsIf = isIf;
  context->TxHeaderEnable = group->PduHeaderEnable;
  context->TpTxWait = FALSE;
  context->TxHeaderId = route->HeaderId;
  context->TxDataPtr = pduInfoPtr->SduDataPtr;
  context->TxLen = txLen;
  context->TxRemoteAddr = SoAdRead32(remoteAddr.Addr);
  context->TxRemotePort = remoteAddr.Port;
  SchM_Exit_SoAd_SOAD_DATA();

  ret = SoAd_TransmitPdu(soConId);

  return ret;
}

/* UDP IF has no TxConfirmation (@SWS_SoAd_00653 Note): its payload is pulled
 * synchronously into the EthIf Tx buffer, whose slot count bounds concurrent
 * sends. TCP IF/TP defers an immediate confirmation (@SWS_SoAd_00667) or a
 * failure (@SWS_SoAd_00670); otherwise successful TCP sends are confirmed on
 * peer ACK via SoAd_TxConfirmation(). */
static void SoAd_HandleTxResult(uint16_t soConId, PduIdType txPduId,
                                const SoAd_SocketConnectionGroupConfigType *group, boolean isIf,
                                Std_ReturnType ret, boolean allSent) {
  boolean deferConfirm = FALSE;
  Std_ReturnType result = E_NOT_OK;

  if ((TCPIP_IPPROTO_UDP == group->Protocol) && (TRUE == isIf)) {
    SoAd_ResetTx(&soAdConfig->Contexts[soConId]);
  } else {
    if (E_OK == ret) {
      if ((TRUE == group->TcpImmediateTpTxConfirmation) && (TRUE == allSent)) {
        deferConfirm = TRUE;
        result = E_OK;
      }
    } else {
      deferConfirm = TRUE;
    }
    if (TRUE == deferConfirm) {
      SoAd_DeferTxConfirmation(soConId, txPduId, isIf, result);
    }
  }
}

/* isIf == TRUE for SoAd_IfTransmit(), FALSE for SoAd_TpTransmit(); it selects
 * IfTriggerTransmit vs TpCopyTxData and IfTxConfirmation vs TpTxConfirmation. */
static Std_ReturnType SoAd_StartTx(uint16_t soConId, PduIdType txPduId,
                                   const PduInfoType *pduInfoPtr,
                                   const SoAd_PduRouteConfigType *route, boolean isIf) {
  const SoAd_SocketConnectionGroupConfigType *group =
    &soAdConfig->Groups[soAdConfig->SoCons[soConId].GroupIdx];
  PduLengthType txLen = 0u;
  boolean allSent = TRUE;
  BufReq_ReturnType prepRet = BUFREQ_E_NOT_OK;
  Std_ReturnType ret = E_NOT_OK;

  prepRet = SoAd_PrepareTxLen(txPduId, pduInfoPtr, group, isIf, &txLen, &allSent);
  if (BUFREQ_OK == prepRet) {
    ret = SoAd_SubmitTx(soConId, txPduId, pduInfoPtr, route, isIf, txLen);
    SoAd_HandleTxResult(soConId, txPduId, group, isIf, ret, allSent);
  }

  return ret;
}

static Std_ReturnType SoAd_DoIfTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_PduRouteConfigType *route = SoAd_FindPduRoute(txPduId);
  const SoAd_SocketConnectionConfigType *soCon = NULL;
  const SoAd_SocketConnectionGroupConfigType *group = NULL;
  SoAd_SocketContextType *context = NULL;
  PduLengthType maxLen;
  uint16_t soConId;
  boolean routingEnabled;
  boolean txReady;
  boolean lengthOk;

  if (NULL != route) {
    soConId = SoAd_FindRouteSoCon(route);
    soCon = SoAd_FindSoCon(soConId);
    if (NULL != soCon) {
      group = &soAdConfig->Groups[soCon->GroupIdx];
      context = SoAd_FindContext(soConId);
      routingEnabled = SoAd_IsRoutingEnabled(route->RoutingGroupIdx);
      if ((TRUE == routingEnabled) && (TRUE == context->SpecificRoutingEnabled)) {
        if (TCPIP_IPPROTO_UDP == group->Protocol) {
          /* @SWS_SoAd_00653 Note: UDP IF transmit ends when this API returns;
           * EthIf_ProvideTxBuffer() bounds concurrent sends by real Tx buffer
           * availability, returning E_NOT_OK when all buffers are busy. */
          ret = SoAd_StartTx(soConId, txPduId, pduInfoPtr, route, TRUE /* isIf */);
        } else {
          /* @SWS_SoAd_00542: TCP IF pulls the whole PDU (plus optional header)
           * into one TcpIp TxBuffer with ForceRetrieve=TRUE, so only one
           * transmit may be in flight and the PDU must fit that buffer. */
          maxLen = TCPIP_TCP_TX_BUFFER_SIZE;
          if (TRUE == group->PduHeaderEnable) {
            maxLen -= SOAD_PDU_HEADER_LENGTH;
          }
          lengthOk =
            (0u < pduInfoPtr->SduLength) && (pduInfoPtr->SduLength <= maxLen) ? TRUE : FALSE;
          txReady = SoAd_IsTxReady(context);
          if ((TRUE == txReady) && (TRUE == lengthOk)) {
            ret = SoAd_StartTx(soConId, txPduId, pduInfoPtr, route, TRUE /* isIf */);
          }
        }
      }
    }
  }

  return ret;
}

static Std_ReturnType SoAd_DoTpTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_PduRouteConfigType *route = SoAd_FindPduRoute(txPduId);
  const SoAd_SocketConnectionConfigType *soCon = NULL;
  SoAd_SocketContextType *context = NULL;
  uint16_t soConId;
  boolean routingEnabled;
  boolean txReady;

  if (NULL != route) {
    soConId = SoAd_FindRouteSoCon(route);
    soCon = SoAd_FindSoCon(soConId);
    if (NULL != soCon) {
      context = SoAd_FindContext(soConId);
      routingEnabled = SoAd_IsRoutingEnabled(route->RoutingGroupIdx);
      if ((TRUE == routingEnabled) && (TRUE == context->SpecificRoutingEnabled)) {
        /* Trigger transmit carries SduDataPtr == NULL / SduLength == 0;
         * normal TP transmit carries SduLength > 0. */
        if ((NULL == pduInfoPtr->SduDataPtr) || (pduInfoPtr->SduLength > 0u)) {
          /* @SWS_SoAd_00650: one transmit at a time, busy returns E_NOT_OK. */
          txReady = SoAd_IsTxReady(context);
          if (TRUE == txReady) {
            ret = SoAd_StartTx(soConId, txPduId, pduInfoPtr, route, FALSE /* isIf */);
          }
        }
      }
    }
  }

  return ret;
}

/* Pull one PDU into the EthIf Tx buffer provided by TcpIp. With PDU Header
 * enabled (SWS_SoAd_00197), write HeaderId+length immediately before payload. */
static BufReq_ReturnType SoAd_PullTxData(SoAd_SocketContextType *context,
                                         const SoAd_UpperLayerCallbacksType *upper, uint8_t *BufPtr,
                                         PduLengthType *BufLengthPtr) {
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;
  PduLengthType cap = *BufLengthPtr;
  PduLengthType headerLen = 0u;
  PduLengthType payloadCap;
  PduLengthType want;
  PduLengthType payloadLen = 0u;
  PduInfoType info;
  Std_ReturnType stdRet;
  PduLengthType available = 0u;

  if (TRUE == context->TxHeaderEnable) {
    headerLen = SOAD_PDU_HEADER_LENGTH;
  }
  if (cap <= headerLen) {
    *BufLengthPtr = headerLen + context->TxLen;
    ret = BUFREQ_E_OVFL;
  } else {
    payloadCap = cap - headerLen;
    want = context->TxLen;
    if (want > payloadCap) {
      want = payloadCap;
    }
    info.SduDataPtr = &BufPtr[headerLen];
    info.SduLength = want;
    info.MetaDataPtr = NULL;
    if (TRUE == context->TxIsIf) {
      if (NULL == context->TxDataPtr) {
        if ((NULL != upper) && (NULL != upper->IfTriggerTransmit)) {
          /* @SWS_SoAd_00731, @SWS_SoAd_00732 */
          stdRet = upper->IfTriggerTransmit(context->TxPduId, &info);
          if (E_OK == stdRet) {
            payloadLen = info.SduLength;
            ret = BUFREQ_OK;
          }
        }
      } else if (NULL != context->TxDataPtr) {
        memcpy(info.SduDataPtr, context->TxDataPtr, want);
        payloadLen = want;
        ret = BUFREQ_OK;
      }
    } else {
      if (NULL == context->TxDataPtr) {
        if ((NULL != upper) && (NULL != upper->TpCopyTxData)) {
          ret = upper->TpCopyTxData(context->TxPduId, &info, NULL, &available);
          if (BUFREQ_OK == ret) {
            payloadLen = info.SduLength;
          } else if (BUFREQ_E_BUSY == ret) {
            /* Upper layer temporarily has no data: let SoAd_MainFunction()
             * re-drive the pull instead of stalling the open TP transmit. */
            context->TpTxWait = TRUE;
          }
        }
      } else if (NULL != context->TxDataPtr) {
        memcpy(info.SduDataPtr, context->TxDataPtr, want);
        payloadLen = want;
        ret = BUFREQ_OK;
      }
    }
    if (BUFREQ_OK == ret) {
      if (payloadLen > payloadCap) {
        *BufLengthPtr = headerLen + context->TxLen;
        ret = BUFREQ_E_OVFL;
      } else {
        /* IfTriggerTransmit may return a pointer to the app's own buffer. */
        if ((info.SduDataPtr != &BufPtr[headerLen]) && (0u < payloadLen)) {
          memcpy(&BufPtr[headerLen], info.SduDataPtr, payloadLen);
        }
        if (headerLen > 0u) {
          SoAd_WriteTxHeader(BufPtr, context->TxHeaderId, context->TxLen);
        }
        *BufLengthPtr = headerLen + payloadLen;
      }
    }
  }

  return ret;
}

static void SoAd_BindUdpGroupSocket(uint16_t groupIdx) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  TcpIp_SocketIdType sockId = TCPIP_SOCKETID_INVALID;
  TcpIp_SockAddrType addr;
  Std_ReturnType ret;
  uint16_t port;

  ret = SoAd_AllocSocket(group->Domain, TCPIP_IPPROTO_UDP, &sockId);
  if (E_OK == ret) {
    port = group->LocalPort;
    ret = TcpIpV2_Bind(sockId, group->LocalAddrId, &port);
    if (E_OK == ret) {
      SoAd_SetGroupSocket(groupIdx, sockId);
      if (0u != group->RemoteAddr) {
        /* SWS_TCPIP_00080: register the multicast MAC address filter */
        addr.Domain = TCPIP_AF_INET;
        SoAdWrite32(addr.Addr, group->RemoteAddr);
        ret = TcpIpV2_RequestIpAddrAssignment(group->LocalAddrId, TCPIP_IPADDR_ASSIGNMENT_STATIC,
                                              &addr, 0u, NULL);
        if (E_OK != ret) {
          /* SWS_TCPIP_00080: multicast MAC filter registration failed; release
           * the UDP socket and retry acquisition on the next MainFunction. */
          SoAd_AbortSocket(sockId);
          SoAd_SetGroupSocket(groupIdx, TCPIP_SOCKETID_INVALID);
        }
      }
    } else {
      SoAd_AbortSocket(sockId);
    }
  }
}

static void SoAd_BindTcpListenSocket(uint16_t groupIdx) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  TcpIp_SocketIdType sockId = TCPIP_SOCKETID_INVALID;
  Std_ReturnType ret;
  uint16_t port;

  ret = SoAd_AllocSocket(group->Domain, TCPIP_IPPROTO_TCP, &sockId);
  if (E_OK == ret) {
    port = group->LocalPort;
    ret = TcpIpV2_Bind(sockId, group->LocalAddrId, &port);
    if (E_OK == ret) {
      ret = TcpIpV2_TcpListen(sockId, group->NumOfSoCons);
      if (E_OK == ret) {
        SoAd_SetGroupSocket(groupIdx, sockId);
      } else {
        SoAd_AbortSocket(sockId);
      }
    } else {
      SoAd_AbortSocket(sockId);
    }
  }
}

static void SoAd_AcquireGroupSocket(uint16_t groupIdx) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  TcpIp_SocketIdType groupSock = SoAd_GetGroupSocket(groupIdx);

  /* SWS_SoAd_00657: UDP socket connections of a group share one UDP socket;
   * TCP server socket connections share one listen socket. Called only when the
   * group's main SoCon needs to open; TCP client groups do nothing here. */
  if (TCPIP_SOCKETID_INVALID == groupSock) {
    if (TCPIP_IPPROTO_UDP == group->Protocol) {
      SoAd_BindUdpGroupSocket(groupIdx);
    } else if (FALSE == group->TcpInitiate) {
      SoAd_BindTcpListenSocket(groupIdx);
    }
  }
}

static void SoAd_ConnectTcpSoCon(uint16_t groupIdx, uint16_t soConId) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  TcpIp_SocketIdType sockId = TCPIP_SOCKETID_INVALID;
  TcpIp_SockAddrType addr;
  Std_ReturnType ret;
  uint16_t port;

  /* SWS_SoAd_00586: reestablish socket connection in RECONNECT state */
  if (TCPIP_SOCKETID_INVALID == context->SocketId) {
    ret = SoAd_AllocSocket(group->Domain, TCPIP_IPPROTO_TCP, &sockId);
    if (E_OK == ret) {
      port = group->LocalPort;
      ret = TcpIpV2_Bind(sockId, group->LocalAddrId, &port);
      if (E_OK == ret) {
        addr.Domain = TCPIP_AF_INET;
        SoAdWrite32(addr.Addr, context->RemoteAddr);
        addr.Port = context->RemotePort;
        ret = TcpIpV2_TcpConnect(sockId, &addr);
        if (E_OK == ret) {
          context->SocketId = sockId;
          SoAd_SetMode(soConId, SOAD_SOCON_RECONNECT);
        } else {
          /* @SWS_SoAd_00759: automatic TCP connect failures are runtime errors */
          DET_REPORT_RUNTIME_ERROR(SOAD_SID_OPEN_SOCON, SOAD_E_TCP_AUTOCONNECT_FAILED);
          SoAd_AbortSocket(sockId);
        }
      } else {
        SoAd_AbortSocket(sockId);
      }
    }
  }
}

static void SoAd_CloseSoConNow(uint16_t soConId) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  TcpIp_SocketIdType sockId = context->SocketId;
  TcpIp_SocketIdType groupSock = SoAd_GetGroupSocket(soCon->GroupIdx);

  context->SocketId = TCPIP_SOCKETID_INVALID;
  context->TxPduId = SOAD_INVALID_PDU_ID;
  context->TxIsIf = FALSE;
  context->TxLen = 0u;
  /* @SWS_SoAd_00641, @SWS_DoIP_00200: notify TP upper layer once on disconnect. */
  SoAd_EndTpRx(soConId, E_NOT_OK);
  /* A shared UDP socket / TCP listen socket belongs to the group context;
   * a SoCon holding that ID only drops its reference (SWS_SoAd_00642(b)).
   * Dedicated TCP client / accepted sockets are closed here. */
  if ((TCPIP_SOCKETID_INVALID != sockId) && (sockId != groupSock)) {
    SoAd_AbortSocket(sockId);
  }
  if (SOAD_SOCON_OFFLINE != context->Mode) {
    SoAd_SetMode(soConId, SOAD_SOCON_OFFLINE);
  }
}

static void SoAd_OpenUdpSoCon(uint16_t groupIdx, uint16_t soConId) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  TcpIp_SocketIdType groupSock = SoAd_GetGroupSocket(groupIdx);

  if (TCPIP_SOCKETID_INVALID != groupSock) {
    /* All UDP SoCons of the group share the group's UDP socket (SWS_SoAd_00657). */
    context->SocketId = groupSock;
    context->RemoteAddr = soCon->RemoteAddr;
    context->RemotePort = soCon->RemotePort;
    SoAd_SetMode(soConId, SOAD_SOCON_ONLINE);
  }
}

static void SoAd_OpenSoConNow(uint16_t groupIdx, uint16_t soConId) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  TcpIp_SocketIdType groupSock = SoAd_GetGroupSocket(groupIdx);

  if (TCPIP_IPPROTO_UDP == group->Protocol) {
    SoAd_OpenUdpSoCon(groupIdx, soConId);
  } else if (TRUE == group->TcpInitiate) {
    SoAd_ConnectTcpSoCon(groupIdx, soConId);
  } else if ((soConId == group->SoConBase) && (TCPIP_SOCKETID_INVALID != groupSock)) {
    /* TCP server listen socket is owned by the group; accept slots become
     * ONLINE in SoAd_AcceptOnGroup() when a connection is accepted. */
    SoAd_SetMode(soConId, SOAD_SOCON_ONLINE);
  }
}

static void SoAd_MainGroupSoCon(uint16_t groupIdx, uint16_t soConId) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  boolean closePending = SoAd_IsClosePending(context);
  boolean routingEnabled = SoAd_IsRoutingEnabled(group->RoutingGroupIdx);
  uint8_t openRef = SoAd_GetOpenRef(context);

  if (FALSE == routingEnabled) {
    SoAd_CloseSoConNow(soConId);
  } else if (TRUE == closePending) {
    /* SWS_SoAd_00588 / 7.1.3: close wins over an Open issued before
     * MainFunction; keep openRef so a later cycle can re-open. */
    SoAd_ClearClosePending(context);
    SoAd_CloseSoConNow(soConId);
  } else if ((0u < openRef) || (TRUE == group->AutomaticSoConSetup)) {
    if (SOAD_SOCON_OFFLINE == context->Mode) {
      SoAd_OpenSoConNow(groupIdx, soConId);
    }
  }
}

static boolean SoAd_IsGroupSocketRequired(uint16_t groupIdx) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  boolean routingEnabled = SoAd_IsRoutingEnabled(group->RoutingGroupIdx);
  boolean required = FALSE;
  uint8_t openRef;
  uint16_t i;
  uint16_t soConId;

  if (TRUE == routingEnabled) {
    required = group->AutomaticSoConSetup;
    for (i = 0u; (i < group->NumOfSoCons) && (FALSE == required); i++) {
      soConId = (uint16_t)(group->SoConBase + i);
      openRef = SoAd_GetOpenRef(&soAdConfig->Contexts[soConId]);
      if ((0u < openRef) || (SOAD_SOCON_OFFLINE != soAdConfig->Contexts[soConId].Mode)) {
        required = TRUE;
      }
    }
  }

  return required;
}

static void SoAd_ReleaseGroupSocket(uint16_t groupIdx) {
  TcpIp_SocketIdType sockId = SoAd_GetGroupSocket(groupIdx);

  if (TCPIP_SOCKETID_INVALID != sockId) {
    SoAd_AbortSocket(sockId);
    /* SWS_SoAd_00643: remove the socket assignment from all SoCons of the
     * group before the socket ID can be reused by TcpIpV2. */
    SoAd_ResetSocketSoCons(sockId);
    SoAd_SetGroupSocket(groupIdx, TCPIP_SOCKETID_INVALID);
  }
}

/* Group-first state machine: acquire the group socket if any SoCon of the
 * group needs it, drive every SoCon of the group, then release the socket once
 * no SoCon needs it any more (SWS_SoAd_00642(b), SWS_SoAd_00643). */
static void SoAd_MainGroup(uint16_t groupIdx) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[groupIdx];
  boolean required;
  uint16_t i;
  uint16_t soConId;

  required = SoAd_IsGroupSocketRequired(groupIdx);
  if (TRUE == required) {
    SoAd_AcquireGroupSocket(groupIdx);
  }
  for (i = 0u; i < group->NumOfSoCons; i++) {
    soConId = (uint16_t)(group->SoConBase + i);
    SoAd_MainGroupSoCon(groupIdx, soConId);
  }
  required = SoAd_IsGroupSocketRequired(groupIdx);
  if (FALSE == required) {
    SoAd_ReleaseGroupSocket(groupIdx);
  }
}

static void SoAd_UpdateUdpPeer(uint16_t soConId, const TcpIp_SockAddrType *remoteAddrPtr) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];

  /* For wildcard UDP server SoCons, remember the last peer so that upper layers
   * may reply without providing explicit MetaDataPtr (e.g. SOME/IP responses). */
  if ((0u == soCon->RemoteAddr) && (0u == soCon->RemotePort)) {
    context->RemoteAddr = SoAdRead32(remoteAddrPtr->Addr);
    context->RemotePort = remoteAddrPtr->Port;
  }
}

/* @SWS_SoAd_00559, @SWS_SoAd_00197, @SWS_SoAd_00198: UDP Rx with the AUTOSAR
 * PDU Header option. One UDP datagram may contain several [8B PDU Header + PDU]
 * items; SoAd validates the HeaderId, checks the length field, strips the
 * header and forwards each inner PDU. Independent from the TCP TP stream. */
static void SoAd_RxUdpPduHeader(uint16_t soConId, const SoAd_SocketRouteConfigType *route,
                                const SoAd_UpperLayerCallbacksType *upper,
                                const PduInfoType *pduInfo) {
  PduInfoType info;
  uint32_t headerId;
  uint32_t payloadLength;
  uint32_t offset = 0u;
  uint32_t datagramLen = (uint32_t)pduInfo->SduLength;
  boolean headerIdOk;
  boolean failed = FALSE;

  if ((NULL == upper) || (NULL == upper->IfRxIndication)) {
    soAdMeasDropUdp++;
  } else {
    while ((FALSE == failed) && ((offset + SOAD_PDU_HEADER_LENGTH) <= datagramLen)) {
      headerId = SoAdRead32(&pduInfo->SduDataPtr[offset]);
      payloadLength = SoAdRead32(&pduInfo->SduDataPtr[offset + 4u]);
      headerIdOk = SoAd_IsPduHeaderIdValid(soConId, headerId);
      if ((FALSE == headerIdOk) ||
          (payloadLength > (datagramLen - offset - SOAD_PDU_HEADER_LENGTH))) {
        soAdMeasDropUdp++;
        DET_REPORT_RUNTIME_ERROR(SOAD_SID_RX_INDICATION, SOAD_E_INV_PDUHEADER_ID);
        failed = TRUE;
      } else {
        /* @SWS_SoAd_00562: an empty IF PDU is still forwarded. */
        info.SduDataPtr = (0u < payloadLength)
                            ? (uint8_t *)&pduInfo->SduDataPtr[offset + SOAD_PDU_HEADER_LENGTH]
                            : NULL;
        info.SduLength = (PduLengthType)payloadLength;
        info.MetaDataPtr = pduInfo->MetaDataPtr;
        upper->IfRxIndication(route->RxPduId, &info);
        offset += SOAD_PDU_HEADER_LENGTH + payloadLength;
      }
    }
    /* @SWS_SoAd_00559: a trailing remainder shorter than a PDU Header is
     * silently ignored; lower-layer framing is TCP only. */
    if ((FALSE == failed) && (offset < datagramLen)) {
      soAdMeasDropUdp++;
    }
  }
}

static void SoAd_RxUdp(uint16_t soConId, const SoAd_SocketRouteConfigType *route,
                       const SoAd_UpperLayerCallbacksType *upper,
                       const SoAd_SocketConnectionGroupConfigType *group,
                       const PduInfoType *pduInfo) {
  if (NULL != upper) {
    if (TRUE == group->PduHeaderEnable) {
      SoAd_RxUdpPduHeader(soConId, route, upper, pduInfo);
    } else if (NULL != upper->IfRxIndication) {
      /* A UDP datagram is atomic: the upper layer parses its own protocol
       * header inside IfRxIndication(). */
      upper->IfRxIndication(route->RxPduId, pduInfo);
    }
  }
}

static void SoAd_ResetTcpFrame(SoAd_SocketContextType *context) {
  context->RxLen = 0u;
  context->RxExpected = 0u;
  context->RxStageLen = 0u;
  context->RxFrameActive = FALSE;
}

/* @SWS_SoAd_00771 step 4: validate a received SoAd PDU Header ID against the
 * configured TxPduHeaderId values of this SoCon's PDU routes. If no non-zero
 * HeaderId is configured for the SoCon (single PDU per socket), accept any ID. */
static boolean SoAd_IsPduHeaderIdValid(uint16_t soConId, uint32_t headerId) {
  boolean valid = TRUE;
  boolean hasConfiguredId = FALSE;
  uint16_t i;

  if (NULL != soAdConfig) {
    for (i = 0u; i < soAdConfig->NumOfPduRoutes; i++) {
      if (soAdConfig->PduRoutes[i].DestSoConId == soConId) {
        if (0u != soAdConfig->PduRoutes[i].HeaderId) {
          hasConfiguredId = TRUE;
          if (soAdConfig->PduRoutes[i].HeaderId == headerId) {
            valid = TRUE;
            break;
          } else {
            valid = FALSE;
          }
        }
      }
    }
  }
  if (FALSE == hasConfiguredId) {
    valid = TRUE;
  }

  return valid;
}

/* @SWS_SoAd_00771: TCP Rx with the AUTOSAR PDU Header option enabled. SoAd
 * owns the 8B (HeaderId + length) header: stage it across TCP segments,
 * validate the HeaderId, strip the header and deliver the inner PDU payload
 * directly from the Eth Rx buffer. Mutually exclusive with the TP stream
 * (@SWS_SoAd_00563). */
static void SoAd_RxTcpPduHeader(TcpIp_SocketIdType SocketId, uint16_t soConId,
                                const SoAd_SocketRouteConfigType *route,
                                const SoAd_UpperLayerCallbacksType *upper,
                                SoAd_SocketContextType *context, const PduInfoType *pduInfo) {
  uint16_t offset = 0u;
  uint16_t take;
  uint32_t headerId = 0u;
  uint32_t payloadLength = 0u;
  PduInfoType info;
  Std_ReturnType ret = E_OK;
  Std_ReturnType closeRet;
  boolean headerIdOk;
  boolean lengthOk;
  boolean valid;

  valid = ((NULL != upper) && (NULL != upper->IfRxIndication) &&
           (SOAD_PDU_HEADER_LENGTH <= sizeof(context->RxStage)));
  if (FALSE == valid) {
    SoAd_ResetTcpFrame(context);
  } else {
    while ((offset < pduInfo->SduLength) && (E_OK == ret)) {
      if (FALSE == context->RxFrameActive) {
        take = (uint16_t)(SOAD_PDU_HEADER_LENGTH - context->RxLen);
        if (take > (uint16_t)(pduInfo->SduLength - offset)) {
          take = (uint16_t)(pduInfo->SduLength - offset);
        }
        memcpy(&context->RxStage[context->RxLen], &pduInfo->SduDataPtr[offset], take);
        context->RxLen = (uint16_t)(context->RxLen + take);
        offset = (uint16_t)(offset + take);
        if (context->RxLen == SOAD_PDU_HEADER_LENGTH) {
          headerId = SoAdRead32(&context->RxStage[0]);
          payloadLength = SoAdRead32(&context->RxStage[4]);
          headerIdOk = SoAd_IsPduHeaderIdValid(soConId, headerId);
          lengthOk = (payloadLength <= 0xFFFFu) ? TRUE : FALSE;
          ret = ((TRUE == headerIdOk) && (TRUE == lengthOk)) ? E_OK : E_NOT_OK;
          if (E_OK == ret) {
            context->RxExpected = (uint16_t)payloadLength;
            context->RxLen = 0u;
            context->RxFrameActive = TRUE;
            if (0u == context->RxExpected) {
              /* @SWS_SoAd_00562: with PDU header enabled, empty IF PDU is forwarded. */
              info.SduDataPtr = NULL;
              info.SduLength = 0u;
              info.MetaDataPtr = pduInfo->MetaDataPtr;
              upper->IfRxIndication(route->RxPduId, &info);
              SoAd_ResetTcpFrame(context);
            }
          }
        } else {
          break;
        }
      }
      if ((TRUE == context->RxFrameActive) && (E_OK == ret) && (offset < pduInfo->SduLength)) {
        take = (uint16_t)(context->RxExpected - context->RxLen);
        if (take > (uint16_t)(pduInfo->SduLength - offset)) {
          take = (uint16_t)(pduInfo->SduLength - offset);
        }
        info.SduDataPtr = (uint8_t *)&pduInfo->SduDataPtr[offset];
        info.SduLength = take;
        info.MetaDataPtr = pduInfo->MetaDataPtr;
        upper->IfRxIndication(route->RxPduId, &info);
        offset = (uint16_t)(offset + take);
        context->RxLen = (uint16_t)(context->RxLen + take);
        if (context->RxLen >= context->RxExpected) {
          SoAd_ResetTcpFrame(context);
        }
      }
    }
    if (E_OK != ret) {
      soAdMeasDropTcp++;
      DET_REPORT_RUNTIME_ERROR(SOAD_SID_RX_INDICATION, SOAD_E_INV_PDUHEADER_ID);
      SoAd_ResetTcpFrame(context);
      /* @SWS_SoAd_00742: stream out of sync, close the socket connection */
      closeRet = SoAd_CloseSoCon(soConId, TRUE);
      if (E_OK != closeRet) {
        soAdMeasDropTcp++;
      }
    }
  }
  /* @SWS_SoAd_00564: confirm the whole segment to release the Rx window. */
  ret = TcpIpV2_TcpReceived(SocketId, pduInfo->SduLength);
  if (E_OK != ret) {
    soAdMeasDropTcp++;
  }
}

/* @SWS_SoAd_00563(2), @SWS_SoAd_00568, @SWS_SoAd_00570,
 * @SWS_DoIP_00207/00208/00259/00200: lower-layer HeaderLen framed TCP Rx.
 * TpStartOfReception(TpSduLength=0) has been called once at connection setup;
 * TpRxIndication() is issued once by SoAd_EndTpRx() when the socket closes.
 * SoAd stages only HeaderLen bytes (RxStage/RxStageLen, may span segments).
 * Once HeaderLen bytes have been staged (even if the TCP segment ends exactly
 * at the header boundary), SoAd passes the staged header with
 * TpCopyRxData(info.SduDataPtr=RxStage, SduLength=0, *avail=HeaderLen) so DoIP
 * parses the DoIP header and returns via bufferSizePtr the parsed payload
 * length; SoAd then streams the payload in-place until avail == 0. */
static void SoAd_RxTcpFramed(TcpIp_SocketIdType SocketId, uint16_t soConId,
                             const SoAd_SocketRouteConfigType *route,
                             const SoAd_UpperLayerCallbacksType *upper,
                             const SoAd_SocketConnectionGroupConfigType *group,
                             SoAd_SocketContextType *context, const PduInfoType *pduInfo) {
  PduInfoType info;
  uint16_t offset = 0u;
  uint16_t headerLen = group->HeaderLen;
  uint16_t take;
  PduLengthType avail = 0u;
  Std_ReturnType ret = E_OK;
  Std_ReturnType closeRet;
  BufReq_ReturnType bufRet = BUFREQ_OK;
  boolean valid;

  valid = ((NULL != upper) && (NULL != upper->TpCopyRxData) && (TRUE == context->RxTpActive) &&
           (0u != headerLen) && (headerLen <= SOAD_HEADER_MAX_LEN) &&
           (headerLen <= sizeof(context->RxStage)));
  if (FALSE == valid) {
    soAdMeasDropTcp++;
    closeRet = SoAd_CloseSoCon(soConId, TRUE);
    if (E_OK != closeRet) {
      soAdMeasDropTcp++;
    }
  } else {
    info.MetaDataPtr = pduInfo->MetaDataPtr;
    while ((offset < pduInfo->SduLength) && (E_OK == ret)) {
      /* (a) HEADER staging: only at message boundaries, accumulate exactly
       * HeaderLen bytes across segments. */
      if ((0u == context->RxExpected) && (context->RxStageLen < headerLen)) {
        take = (uint16_t)(headerLen - context->RxStageLen);
        if (take > (uint16_t)(pduInfo->SduLength - offset)) {
          take = (uint16_t)(pduInfo->SduLength - offset);
        }
        memcpy(&context->RxStage[context->RxStageLen], &pduInfo->SduDataPtr[offset], take);
        context->RxStageLen = (uint8_t)(context->RxStageLen + take);
        offset = (uint16_t)(offset + take);
      }
      /* (b) HeaderLen bytes staged: start of a new message. This also fires
       * when offset == SduLength (segment ends exactly at the header boundary).
       * Pass the staged HeaderLen bytes with SduLength=0 and *avail=HeaderLen;
       * DoIP parses the header and returns the parsed payload size in *avail
       * (@SWS_DoIP_00208). */
      if ((context->RxStageLen == headerLen) && (0u == context->RxExpected)) {
        info.SduDataPtr = context->RxStage;
        info.SduLength = 0u;
        avail = headerLen;
        bufRet = upper->TpCopyRxData(route->RxPduId, &info, &avail);
        if (BUFREQ_OK == bufRet) {
          context->RxStageLen = 0u;
          context->RxExpected = avail;
        } else {
          ret = E_NOT_OK;
        }
      }
      /* (c) PAYLOAD streaming: deliver at most RxExpected bytes per call. */
      if ((E_OK == ret) && (offset < pduInfo->SduLength) && (0u != context->RxExpected)) {
        take = (uint16_t)(pduInfo->SduLength - offset);
        if ((PduLengthType)take > context->RxExpected) {
          take = (uint16_t)context->RxExpected;
        }
        info.SduDataPtr = (uint8_t *)&pduInfo->SduDataPtr[offset];
        info.SduLength = take;
        bufRet = upper->TpCopyRxData(route->RxPduId, &info, &avail);
        if (BUFREQ_OK == bufRet) {
          offset = (uint16_t)(offset + take);
          context->RxExpected = avail;
        } else {
          ret = E_NOT_OK;
        }
      }
    }
    if (E_OK != ret) {
      soAdMeasDropTcp++;
      DET_REPORT_RUNTIME_ERROR(SOAD_SID_RX_INDICATION, SOAD_E_INV_PDUHEADER_ID);
      SoAd_ResetTcpFrame(context);
      /* @SWS_SoAd_00570: disable further reception and close the socket
       * connection; SoAd_EndTpRx() issues the single TpRxIndication(). */
      closeRet = SoAd_CloseSoCon(soConId, TRUE);
      if (E_OK != closeRet) {
        soAdMeasDropTcp++;
      }
    }
  }
  /* @SWS_SoAd_00564: confirm the whole segment delivered by TcpIp so the Rx
   * window is released. */
  ret = TcpIpV2_TcpReceived(SocketId, pduInfo->SduLength);
  if (E_OK != ret) {
    soAdMeasDropTcp++;
  }
}

/* Fallback for TP TCP groups without HeaderLen: no header staging, direct
 * CopyRxData stream. @SWS_SoAd_00568 / @SWS_SoAd_00570 */
static void SoAd_RxTcpTpStream(TcpIp_SocketIdType SocketId, uint16_t soConId,
                               const SoAd_SocketRouteConfigType *route,
                               const SoAd_UpperLayerCallbacksType *upper,
                               SoAd_SocketContextType *context, const PduInfoType *pduInfo) {
  PduInfoType info;
  uint16_t offset = 0u;
  PduLengthType take;
  PduLengthType avail = 0u;
  Std_ReturnType ret = E_OK;
  Std_ReturnType closeRet;
  BufReq_ReturnType bufRet = BUFREQ_OK;
  boolean valid;

  valid = ((NULL != upper) && (NULL != upper->TpCopyRxData) && (TRUE == context->RxTpActive));
  if (FALSE == valid) {
    soAdMeasDropTcp++;
    closeRet = SoAd_CloseSoCon(soConId, TRUE);
    if (E_OK != closeRet) {
      soAdMeasDropTcp++;
    }
  } else {
    info.MetaDataPtr = pduInfo->MetaDataPtr;
    while ((offset < pduInfo->SduLength) && (E_OK == ret) && (TRUE == context->RxTpActive)) {
      if (0u == context->RxExpected) {
        info.SduDataPtr = NULL;
        info.SduLength = 0u;
        bufRet = upper->TpCopyRxData(route->RxPduId, &info, &avail);
        if (BUFREQ_OK == bufRet) {
          context->RxExpected = avail;
        }
      }
      if (BUFREQ_OK != bufRet) {
        ret = E_NOT_OK;
      } else if (0u == context->RxExpected) {
        ret = E_NOT_OK;
      } else {
        take = (PduLengthType)(pduInfo->SduLength - offset);
        if (take > context->RxExpected) {
          take = context->RxExpected;
        }
        info.SduDataPtr = (uint8_t *)&pduInfo->SduDataPtr[offset];
        info.SduLength = take;
        bufRet = upper->TpCopyRxData(route->RxPduId, &info, &avail);
        if (BUFREQ_OK == bufRet) {
          offset = (uint16_t)(offset + (uint16_t)take);
          context->RxExpected = avail;
        } else {
          ret = E_NOT_OK;
        }
      }
    }
    if (E_OK != ret) {
      soAdMeasDropTcp++;
      closeRet = SoAd_CloseSoCon(soConId, TRUE);
      if (E_OK != closeRet) {
        soAdMeasDropTcp++;
      }
    }
  }
  ret = TcpIpV2_TcpReceived(SocketId, pduInfo->SduLength);
  if (E_OK != ret) {
    soAdMeasDropTcp++;
  }
}

static void SoAd_RxTcpDirect(TcpIp_SocketIdType SocketId, const SoAd_SocketRouteConfigType *route,
                             const SoAd_UpperLayerCallbacksType *upper,
                             SoAd_SocketContextType *context, const PduInfoType *pduInfo) {
  Std_ReturnType ret;
  BufReq_ReturnType bufRet = BUFREQ_E_NOT_OK;
  PduLengthType available = 0u;

  if (NULL != upper) {
    if (NULL != upper->IfRxIndication) {
      upper->IfRxIndication(route->RxPduId, pduInfo);
    } else if ((NULL != upper->TpStartOfReception) && (NULL != upper->TpCopyRxData) &&
               (NULL != upper->TpRxIndication)) {
      /* @SWS_SoAd: complete TP receive state machine for unframed TCP PDUs:
       * TpStartOfReception() -> TpCopyRxData() -> TpRxIndication(). */
      context->RxTpActive = TRUE;
      bufRet = upper->TpStartOfReception(route->RxPduId, pduInfo, pduInfo->SduLength, &available);
      if (BUFREQ_OK == bufRet) {
        bufRet = upper->TpCopyRxData(route->RxPduId, pduInfo, &available);
      }
      if (BUFREQ_OK == bufRet) {
        upper->TpRxIndication(route->RxPduId, E_OK);
      } else {
        upper->TpRxIndication(route->RxPduId, E_NOT_OK);
        soAdMeasDropTcp++;
      }
      context->RxTpActive = FALSE;
    } else if (NULL != upper->TpCopyRxData) {
      bufRet = upper->TpCopyRxData(route->RxPduId, pduInfo, &available);
      if (BUFREQ_OK != bufRet) {
        soAdMeasDropTcp++;
      }
    }
  }
  /* @SWS_SoAd_00564: confirm consumed TCP bytes to release the Rx window */
  ret = TcpIpV2_TcpReceived(SocketId, pduInfo->SduLength);
  if (E_OK != ret) {
    soAdMeasDropTcp++;
  }
}

/* @SWS_SoAd_00656, @SWS_SoAd_00711: trigger IF transmission for every PDU
 * route of the routing group via IfTriggerTransmit(SduDataPtr == NULL). */
static Std_ReturnType SoAd_TransmitRoutingGroup(SoAd_RoutingGroupIdType id, uint16_t onlySoConId) {
  Std_ReturnType ret = E_NOT_OK;
  Std_ReturnType routeRet;
  PduInfoType info;
  uint16_t i;
  uint16_t soConId;

  info.SduDataPtr = NULL;
  info.SduLength = 0u;
  info.MetaDataPtr = NULL;
  for (i = 0u; i < soAdConfig->NumOfPduRoutes; i++) {
    if (soAdConfig->PduRoutes[i].RoutingGroupIdx == id) {
      soConId = SoAd_FindRouteSoCon(&soAdConfig->PduRoutes[i]);
      if ((SOAD_IDX_INVALID == onlySoConId) || (soConId == onlySoConId)) {
        routeRet = SoAd_DoIfTransmit(soAdConfig->PduRoutes[i].TxPduId, &info);
        if (E_OK == routeRet) {
          ret = E_OK;
        }
      }
    }
  }

  return ret;
}

static void SoAd_RxConfirm(TcpIp_SocketIdType SocketId, uint16_t Length) {
  Std_ReturnType ret = TcpIpV2_TcpReceived(SocketId, Length);

  if (E_OK != ret) {
    soAdMeasDropTcp++;
  }
}

static void SoAd_RxDrop(TcpIp_SocketIdType SocketId, uint16_t Length) {
  uint16_t gi = SoAd_FindGroupBySocket(SocketId);
  if (SOAD_IDX_INVALID != gi) {
    if (TCPIP_IPPROTO_UDP == soAdConfig->Groups[gi].Protocol) {
      soAdMeasDropUdp++;
    } else {
      soAdMeasDropTcp++;
      /* @SWS_SoAd_00564: confirm discarded TCP data to release the Rx window */
      SoAd_RxConfirm(SocketId, Length);
    }
  }
}

/* @SWS_SoAd_00595, @SWS_DoIP_00207: with PDU Header disabled and a TP upper
 * layer, call TpStartOfReception(TpSduLength = 0) once at the end of connection
 * setup so the upper layer locks its receive buffer for the whole connection.
 * All subsequent data is transferred via TpCopyRxData() (@SWS_DoIP_00208). */
static Std_ReturnType SoAd_TpStartOnConnect(uint16_t soConId) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[soCon->GroupIdx];
  const SoAd_UpperLayerCallbacksType *upper = group->UpperLayer;
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  PduLengthType available = 0u;
  BufReq_ReturnType bufRet = BUFREQ_E_NOT_OK;
  Std_ReturnType ret = E_OK;

  if ((TRUE == group->TpRxEnable) && (FALSE == context->RxTpActive)) {
    if ((NULL != upper) && (NULL != upper->TpStartOfReception) && (NULL != upper->TpCopyRxData) &&
        (NULL != upper->TpRxIndication) && (SOAD_INVALID_PDU_ID != soCon->RxPduId)) {
      bufRet = upper->TpStartOfReception(soCon->RxPduId, NULL, 0u, &available);
    }
    if (BUFREQ_OK == bufRet) {
      context->RxTpActive = TRUE;
      SoAd_ResetTcpFrame(context);
    } else {
      ret = E_NOT_OK;
    }
  }

  return ret;
}

static Std_ReturnType SoAd_AcceptOnGroup(uint16_t gi, TcpIp_SocketIdType SocketId,
                                         TcpIp_SocketIdType SocketIdConnected,
                                         const TcpIp_SockAddrType *RemoteAddrPtr) {
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[gi];
  SoAd_SocketContextType *context = NULL;
  Std_ReturnType ret = E_NOT_OK;
  boolean routingEnabled = SoAd_IsRoutingEnabled(group->RoutingGroupIdx);
  uint16_t i;
  uint16_t soConId;

  (void)SocketId;
  if ((TCPIP_IPPROTO_TCP == group->Protocol) && (TRUE == routingEnabled)) {
    /* SWS_SoAd_00527: assign the accepted socket to a free dynamic SocketConnection
     * of this group (skipping SoConBase, the main listen SoCon). */
    for (i = 1u; i < group->NumOfSoCons; i++) {
      soConId = (uint16_t)(group->SoConBase + i);
      context = SoAd_FindContext(soConId);
      if ((NULL != context) && (TCPIP_SOCKETID_INVALID == context->SocketId) &&
          (SOAD_INVALID_PDU_ID != soAdConfig->SoCons[soConId].RxPduId)) {
        ret = SoAd_TpStartOnConnect(soConId);
        if (E_OK == ret) {
          context->SocketId = SocketIdConnected;
          context->RemoteAddr = SoAdRead32(RemoteAddrPtr->Addr);
          context->RemotePort = RemoteAddrPtr->Port;
          SoAd_SetMode(soConId, SOAD_SOCON_ONLINE);
        } else {
          context->SocketId = TCPIP_SOCKETID_INVALID;
          SoAd_AbortSocket(SocketIdConnected);
        }
        break;
      }
    }
  }

  return ret;
}

/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_SoAd_00096 */
void SoAd_GetVersionInfo(Std_VersionInfoType *versioninfo) {
  DET_VALIDATE(NULL != versioninfo, SOAD_SID_GET_VERSION_INFO, SOAD_E_PARAM_POINTER, return);

  versioninfo->VendorId = STD_VENDOR_ID_AS;
  versioninfo->ModuleId = MODULE_ID_SOAD;
  versioninfo->SwMajorVersion = 1;
  versioninfo->SwMinorVersion = 0;
  versioninfo->SwPatchVersion = 0;
}

/* @SWS_SoAd_00093 */
void SoAd_Init(const SoAd_ConfigType *SoAdConfigPtr) {
  uint16_t i;

  DET_VALIDATE(NULL != SoAdConfigPtr, SOAD_SID_INIT, SOAD_E_INIT_FAILED, return);

  Net_MemInit();
  soAdConfig = SoAdConfigPtr;
  soAdMeasDropTcp = 0u;
  soAdMeasDropUdp = 0u;
  for (i = 0u; i < SoAdConfigPtr->NumOfSoCons; i++) {
    SoAd_SocketContextType *context = &SoAdConfigPtr->Contexts[i];
    context->Mode = SOAD_SOCON_OFFLINE;
    context->SocketId = TCPIP_SOCKETID_INVALID;
    context->RemoteAddr = SoAdConfigPtr->SoCons[i].RemoteAddr;
    context->RemotePort = SoAdConfigPtr->SoCons[i].RemotePort;
    context->OpenRefCnt = 0u;
    context->TxRemoteAddr = context->RemoteAddr;
    context->TxRemotePort = context->RemotePort;
    context->TxConfirmPduId = SOAD_INVALID_PDU_ID;
    context->TxConfirmInfo = 0u;
    context->SpecificRoutingEnabled = TRUE;
    context->RxTpActive = FALSE;
    SoAd_ResetTx(context);
    SoAd_ResetTcpFrame(context);
  }
  for (i = 0u; i < SoAdConfigPtr->NumOfGroups; i++) {
    SoAdConfigPtr->GroupContexts[i].SocketId = TCPIP_SOCKETID_INVALID;
  }
  for (i = 0u; i < SoAdConfigPtr->NumOfRoutingGroups; i++) {
    SoAdConfigPtr->RoutingGroupStates[i] = SoAdConfigPtr->RoutingGroups[i].Enabled;
  }
}

/* @SWS_SoAd_00091 */
Std_ReturnType SoAd_IfTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_PduRouteConfigType *route = SoAd_FindPduRoute(txPduId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_IF_TRANSMIT, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != pduInfoPtr, SOAD_SID_IF_TRANSMIT, SOAD_E_PARAM_POINTER, return E_NOT_OK);
  DET_VALIDATE(NULL != route, SOAD_SID_IF_TRANSMIT, SOAD_E_INV_PDUID, return E_NOT_OK);
  (void)route;

  ret = SoAd_DoIfTransmit(txPduId, pduInfoPtr);

  return ret;
}

/* @SWS_SoAd_00656 */
Std_ReturnType SoAd_IfRoutingGroupTransmit(SoAd_RoutingGroupIdType id) {
  Std_ReturnType ret = E_NOT_OK;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_IF_ROUTING_GROUP_TRANSMIT, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(id < soAdConfig->NumOfRoutingGroups, SOAD_SID_IF_ROUTING_GROUP_TRANSMIT,
               SOAD_E_INV_ARG, return E_NOT_OK);

  ret = SoAd_TransmitRoutingGroup(id, SOAD_IDX_INVALID);

  return ret;
}

/* @SWS_SoAd_00711 */
Std_ReturnType SoAd_IfSpecificRoutingGroupTransmit(SoAd_RoutingGroupIdType id,
                                                   SoAd_SoConIdType soConId) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_IF_SPECIFIC_ROUTING_GROUP_TRANSMIT, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(id < soAdConfig->NumOfRoutingGroups, SOAD_SID_IF_SPECIFIC_ROUTING_GROUP_TRANSMIT,
               SOAD_E_INV_ARG, return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_IF_SPECIFIC_ROUTING_GROUP_TRANSMIT, SOAD_E_INV_SOCKETID,
               return E_NOT_OK);

  if (id == soAdConfig->Groups[soCon->GroupIdx].RoutingGroupIdx) {
    ret = SoAd_TransmitRoutingGroup(id, soConId);
  }

  return ret;
}

/* @SWS_SoAd_00105 */
Std_ReturnType SoAd_TpTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_PduRouteConfigType *route = SoAd_FindPduRoute(txPduId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TP_TRANSMIT, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != pduInfoPtr, SOAD_SID_TP_TRANSMIT, SOAD_E_PARAM_POINTER, return E_NOT_OK);
  DET_VALIDATE(NULL != route, SOAD_SID_TP_TRANSMIT, SOAD_E_INV_PDUID, return E_NOT_OK);
  (void)route;

  ret = SoAd_DoTpTransmit(txPduId, pduInfoPtr);

  return ret;
}

/* @SWS_SoAd_00522 */
Std_ReturnType SoAd_TpCancelTransmit(PduIdType txPduId) {
  Std_ReturnType ret = E_NOT_OK;
  uint16_t soConId;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TP_CANCEL_TRANSMIT, SOAD_E_UNINIT, return E_NOT_OK);

  if ((txPduId < soAdConfig->PduIdMapSize) &&
      (SOAD_IDX_INVALID != soAdConfig->TxPduIdToSoConIdxMap[txPduId])) {
    soConId = soAdConfig->TxPduIdToSoConIdxMap[txPduId];
    SoAd_CancelTxConfirmation(soConId, txPduId);
    ret = E_OK;
  }

  return ret;
}

/* @SWS_SoAd_00521: RxPduId is a PDU ID in the PduR namespace, not a
 * routing group ID; resolve it through the configured socket routes. */
Std_ReturnType SoAd_TpCancelReceive(PduIdType rxPduId) {
  Std_ReturnType ret = E_NOT_OK;
  SoAd_SocketContextType *context;
  uint16_t i;
  uint16_t soConId;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TP_CANCEL_RECEIVE, SOAD_E_UNINIT, return E_NOT_OK);
  for (i = 0u; i < soAdConfig->NumOfSocketRoutes; i++) {
    if (soAdConfig->SocketRoutes[i].RxPduId == rxPduId) {
      soConId = soAdConfig->SocketRoutes[i].SoConId;
      context = SoAd_FindContext(soConId);
      if (NULL != context) {
        SoAd_EndTpRx(soConId, E_NOT_OK);
      }
      ret = E_OK;
    }
  }

  return ret;
}

/* @SWS_SoAd_00509 */
Std_ReturnType SoAd_GetSoConId(PduIdType txPduId, SoAd_SoConIdType *soConIdPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_PduRouteConfigType *route = SoAd_FindPduRoute(txPduId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_GET_SOCON_ID, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != soConIdPtr, SOAD_SID_GET_SOCON_ID, SOAD_E_PARAM_POINTER, return E_NOT_OK);
  DET_VALIDATE(NULL != route, SOAD_SID_GET_SOCON_ID, SOAD_E_INV_PDUID, return E_NOT_OK);

  if (SOAD_INVALID_PDU_ID != route->DestSoConId) {
    *soConIdPtr = route->DestSoConId;
  } else {
    *soConIdPtr = soAdConfig->Groups[route->GroupIdx].SoConBase;
  }
  ret = E_OK;

  return ret;
}

/* @SWS_SoAd_00510 */
Std_ReturnType SoAd_OpenSoCon(SoAd_SoConIdType soConId) {
  Std_ReturnType ret = E_NOT_OK;
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  uint8_t ref;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_OPEN_SOCON, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != context, SOAD_SID_OPEN_SOCON, SOAD_E_INV_SOCKETID, return E_NOT_OK);

  /* SWS_SoAd_00588: store the request only; MainFunction performs the setup.
   * A latched close is preserved so close wins until OFFLINE is reached. */
  ref = SoAd_GetOpenRef(context);
  if (SOAD_OPENREF_MASK == ref) {
    /* Reference counter exhausted: too many concurrent upper-layer requests. */
    ret = E_NOT_OK;
  } else {
    SoAd_AddOpenRef(context);
    ret = E_OK;
  }

  return ret;
}

/* @SWS_SoAd_00511 */
Std_ReturnType SoAd_CloseSoCon(SoAd_SoConIdType soConId, boolean abort) {
  Std_ReturnType ret = E_NOT_OK;
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  boolean autoSetup = FALSE;
  uint8_t ref;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_CLOSE_SOCON, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != context, SOAD_SID_CLOSE_SOCON, SOAD_E_INV_SOCKETID, return E_NOT_OK);

  if (NULL != soCon) {
    autoSetup = soAdConfig->Groups[soCon->GroupIdx].AutomaticSoConSetup;
  }
  if (TRUE == abort) {
    /* SWS_SoAd_00511/00604: abort overrides all outstanding open references. */
    context->OpenRefCnt = SOAD_CLOSE_PENDING;
  } else {
    SoAd_RemoveOpenRef(context);
    ref = SoAd_GetOpenRef(context);
    if ((0u == ref) && (FALSE == autoSetup)) {
      SoAd_LatchClose(context);
    }
  }
  ret = E_OK;

  return ret;
}

/* @SWS_SoAd_91001 */
void SoAd_GetSoConMode(SoAd_SoConIdType soConId, SoAd_SoConModeType *modePtr) {
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_GET_SOCON_MODE, SOAD_E_UNINIT, return);
  DET_VALIDATE(NULL != modePtr, SOAD_SID_GET_SOCON_MODE, SOAD_E_PARAM_POINTER, return);
  DET_VALIDATE(NULL != context, SOAD_SID_GET_SOCON_MODE, SOAD_E_INV_SOCKETID, return);

  *modePtr = context->Mode;
}

/* @SWS_SoAd_00520 */
Std_ReturnType SoAd_RequestIpAddrAssignment(SoAd_SoConIdType soConId,
                                            TcpIp_IpAddrAssignmentType type,
                                            const TcpIp_SockAddrType *localIpAddrPtr,
                                            uint8_t netmask,
                                            const TcpIp_SockAddrType *defaultRouterPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);

  /* netmask/defaultRouterPtr unused: static IPv4 /24 with no gateway in this
   * low-RAM stack; soConId/type are used below. */
  (void)netmask;
  (void)defaultRouterPtr;
  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_REQUEST_IP_ADDR_ASSIGNMENT, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_REQUEST_IP_ADDR_ASSIGNMENT, SOAD_E_INV_SOCKETID,
               return E_NOT_OK);
  DET_VALIDATE(NULL != localIpAddrPtr, SOAD_SID_REQUEST_IP_ADDR_ASSIGNMENT, SOAD_E_PARAM_POINTER,
               return E_NOT_OK);

  ret = TcpIpV2_RequestIpAddrAssignment(soAdConfig->Groups[soCon->GroupIdx].LocalAddrId, type,
                                        localIpAddrPtr, netmask, defaultRouterPtr);

  return ret;
}

/* @SWS_SoAd_00536 */
Std_ReturnType SoAd_ReleaseIpAddrAssignment(SoAd_SoConIdType soConId) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_RELEASE_IP_ADDR_ASSIGNMENT, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_RELEASE_IP_ADDR_ASSIGNMENT, SOAD_E_INV_SOCKETID,
               return E_NOT_OK);

  ret = TcpIpV2_ReleaseIpAddrAssignment(soAdConfig->Groups[soCon->GroupIdx].LocalAddrId);

  return ret;
}

/* @SWS_SoAd_00506 */
Std_ReturnType SoAd_GetLocalAddr(SoAd_SoConIdType soConId, TcpIp_SockAddrType *localAddrPtr,
                                 uint8_t *netmaskPtr, TcpIp_SockAddrType *defaultRouterPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_GET_LOCAL_ADDR, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_GET_LOCAL_ADDR, SOAD_E_INV_SOCKETID, return E_NOT_OK);

  ret = TcpIpV2_GetIpAddr(soAdConfig->Groups[soCon->GroupIdx].LocalAddrId, localAddrPtr, netmaskPtr,
                          defaultRouterPtr);
  if (E_OK == ret) {
    /* @SWS_SoAd_00506: SOME/IP-SD uses the local port to advertise its endpoint. */
    localAddrPtr->Port = soAdConfig->Groups[soCon->GroupIdx].LocalPort;
  }

  return ret;
}

/* @SWS_SoAd_00507 */
Std_ReturnType SoAd_GetPhysAddr(SoAd_SoConIdType soConId, uint8_t *physAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_GET_PHYS_ADDR, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_GET_PHYS_ADDR, SOAD_E_INV_SOCKETID, return E_NOT_OK);

  ret = TcpIpV2_GetPhysAddr(soAdConfig->Groups[soCon->GroupIdx].LocalAddrId, physAddrPtr);

  return ret;
}

/* @SWS_SoAd_00655 */
Std_ReturnType SoAd_GetRemoteAddr(SoAd_SoConIdType soConId, TcpIp_SockAddrType *ipAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_GET_REMOTE_ADDR, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != context, SOAD_SID_GET_REMOTE_ADDR, SOAD_E_INV_SOCKETID, return E_NOT_OK);
  DET_VALIDATE(NULL != ipAddrPtr, SOAD_SID_GET_REMOTE_ADDR, SOAD_E_PARAM_POINTER, return E_NOT_OK);

  ipAddrPtr->Domain = TCPIP_AF_INET;
  SoAdWrite32(ipAddrPtr->Addr, context->RemoteAddr);
  ipAddrPtr->Port = context->RemotePort;
  ret = E_OK;

  return ret;
}

/* @SWS_SoAd_00098 */
Std_ReturnType SoAd_EnableRouting(SoAd_RoutingGroupIdType id) {
  Std_ReturnType ret = E_NOT_OK;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_ENABLE_ROUTING, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(id < soAdConfig->NumOfRoutingGroups, SOAD_SID_ENABLE_ROUTING, SOAD_E_INV_ARG,
               return E_NOT_OK);

  soAdConfig->RoutingGroupStates[id] = TRUE;
  ret = E_OK;

  return ret;
}

/* @SWS_SoAd_00714: enable routing for one SoCon, not the whole group */
Std_ReturnType SoAd_EnableSpecificRouting(SoAd_RoutingGroupIdType id, SoAd_SoConIdType soConId) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_ENABLE_SPECIFIC_ROUTING, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(id < soAdConfig->NumOfRoutingGroups, SOAD_SID_ENABLE_SPECIFIC_ROUTING,
               SOAD_E_INV_ARG, return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_ENABLE_SPECIFIC_ROUTING, SOAD_E_INV_SOCKETID,
               return E_NOT_OK);

  if (NULL != context) {
    if (id == soAdConfig->Groups[soCon->GroupIdx].RoutingGroupIdx) {
      soAdConfig->RoutingGroupStates[id] = TRUE;
      context->SpecificRoutingEnabled = TRUE;
      ret = E_OK;
    }
  }

  return ret;
}

/* @SWS_SoAd_00099 */
Std_ReturnType SoAd_DisableRouting(SoAd_RoutingGroupIdType id) {
  Std_ReturnType ret = E_NOT_OK;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_DISABLE_ROUTING, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(id < soAdConfig->NumOfRoutingGroups, SOAD_SID_DISABLE_ROUTING, SOAD_E_INV_ARG,
               return E_NOT_OK);

  soAdConfig->RoutingGroupStates[id] = FALSE;
  ret = E_OK;

  return ret;
}

/* @SWS_SoAd_00715: disable routing for one SoCon only */
Std_ReturnType SoAd_DisableSpecificRouting(SoAd_RoutingGroupIdType id, SoAd_SoConIdType soConId) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_DISABLE_SPECIFIC_ROUTING, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(id < soAdConfig->NumOfRoutingGroups, SOAD_SID_DISABLE_SPECIFIC_ROUTING,
               SOAD_E_INV_ARG, return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_DISABLE_SPECIFIC_ROUTING, SOAD_E_INV_SOCKETID,
               return E_NOT_OK);

  if (NULL != context) {
    if (id == soAdConfig->Groups[soCon->GroupIdx].RoutingGroupIdx) {
      context->SpecificRoutingEnabled = FALSE;
      ret = E_OK;
    }
  }

  return ret;
}

/* @SWS_SoAd_00515 */
Std_ReturnType SoAd_SetRemoteAddr(SoAd_SoConIdType soConId,
                                  const TcpIp_SockAddrType *remoteAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_SET_REMOTE_ADDR, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != context, SOAD_SID_SET_REMOTE_ADDR, SOAD_E_INV_SOCKETID, return E_NOT_OK);
  DET_VALIDATE(NULL != remoteAddrPtr, SOAD_SID_SET_REMOTE_ADDR, SOAD_E_PARAM_POINTER,
               return E_NOT_OK);

  if (SOAD_SOCON_OFFLINE == context->Mode) {
    context->RemoteAddr = SoAdRead32(remoteAddrPtr->Addr);
    context->RemotePort = remoteAddrPtr->Port;
    SoAd_AddOpenRef(context);
    ret = E_OK;
  }

  return ret;
}

/* @SWS_SoAd_00716 */
Std_ReturnType SoAd_SetUniqueRemoteAddr(SoAd_SoConIdType soConId,
                                        const TcpIp_SockAddrType *remoteAddrPtr,
                                        SoAd_SoConIdType *assignedSoConIdPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);
  uint16_t i;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_SET_UNIQUE_REMOTE_ADDR, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != soCon, SOAD_SID_SET_UNIQUE_REMOTE_ADDR, SOAD_E_INV_SOCKETID,
               return E_NOT_OK);
  (void)soCon;
  DET_VALIDATE((NULL != remoteAddrPtr) && (NULL != assignedSoConIdPtr),
               SOAD_SID_SET_UNIQUE_REMOTE_ADDR, SOAD_E_PARAM_POINTER, return E_NOT_OK);

  for (i = 0u; i < soAdConfig->NumOfSoCons; i++) {
    if (SOAD_SOCON_OFFLINE == soAdConfig->Contexts[i].Mode) {
      soAdConfig->Contexts[i].RemoteAddr = SoAdRead32(remoteAddrPtr->Addr);
      soAdConfig->Contexts[i].RemotePort = remoteAddrPtr->Port;
      SoAd_AddOpenRef(&soAdConfig->Contexts[i]);
      *assignedSoConIdPtr = i;
      ret = E_OK;
      break;
    }
  }

  return ret;
}

/* @SWS_SoAd_00717 */
void SoAd_ReleaseRemoteAddr(SoAd_SoConIdType soConId) {
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);
  const SoAd_SocketConnectionConfigType *soCon = SoAd_FindSoCon(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_RELEASE_REMOTE_ADDR, SOAD_E_UNINIT, return);
  DET_VALIDATE((NULL != context) && (NULL != soCon), SOAD_SID_RELEASE_REMOTE_ADDR,
               SOAD_E_INV_SOCKETID, return);

  context->RemoteAddr = soCon->RemoteAddr;
  context->RemotePort = soCon->RemotePort;
  SoAd_RemoveOpenRef(context);
}

/* TP parameter reconfiguration is not supported (SWS_SoAd_00523). */
/* @SWS_SoAd_00523 */
Std_ReturnType SoAd_TpChangeParameter(PduIdType id, TPParameterType parameter, uint16_t value) {
  (void)id;
  (void)parameter;
  (void)value;
  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TP_CHANGE_PARAMETER, SOAD_E_UNINIT, return E_NOT_OK);
  return E_NOT_OK;
}

/* DHCP host-name option is not supported by this low-RAM stack
 * (SWS_SoAd_00517/00518). */
/* @SWS_SoAd_00517 */
Std_ReturnType SoAd_ReadDhcpHostNameOption(SoAd_SoConIdType soConId, uint8_t *length,
                                           uint8_t *data) {
  (void)soConId;
  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_READ_DHCP_HOST_NAME_OPTION, SOAD_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE((NULL != length) && (NULL != data), SOAD_SID_READ_DHCP_HOST_NAME_OPTION,
               SOAD_E_PARAM_POINTER, return E_NOT_OK);
  *length = 0u;
  return E_NOT_OK;
}

/* @SWS_SoAd_00518 */
Std_ReturnType SoAd_WriteDhcpHostNameOption(SoAd_SoConIdType soConId, uint8_t length,
                                            const uint8_t *data) {
  (void)soConId;
  (void)length;
  (void)data;
  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_WRITE_DHCP_HOST_NAME_OPTION, SOAD_E_UNINIT,
               return E_NOT_OK);
  return E_NOT_OK;
}

/* @SWS_SoAd_91009, @SWS_SoAd_00755 */
Std_ReturnType SoAd_GetAndResetMeasurementData(SoAd_MeasurementIdxType MeasurementIdx,
                                               boolean MeasurementResetNeeded,
                                               uint32_t *MeasurementDataPtr) {
  Std_ReturnType ret = E_NOT_OK;
  uint32_t data = 0u;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_GET_AND_RESET_MEASUREMENT_DATA, SOAD_E_UNINIT,
               return E_NOT_OK);

  if (SOAD_MEAS_DROP_TCP == MeasurementIdx) {
    data = soAdMeasDropTcp;
    if (TRUE == MeasurementResetNeeded) {
      soAdMeasDropTcp = 0u;
    }
    ret = E_OK;
  } else if (SOAD_MEAS_DROP_UDP == MeasurementIdx) {
    data = soAdMeasDropUdp;
    if (TRUE == MeasurementResetNeeded) {
      soAdMeasDropUdp = 0u;
    }
    ret = E_OK;
  } else if (SOAD_MEAS_ALL == MeasurementIdx) {
    data = soAdMeasDropTcp + soAdMeasDropUdp;
    if (TRUE == MeasurementResetNeeded) {
      soAdMeasDropTcp = 0u;
      soAdMeasDropUdp = 0u;
    }
    ret = E_OK;
  } else {
    /* @SWS_SoAd_00751: unsupported measurement index */
  }

  if ((NULL != MeasurementDataPtr) && (E_OK == ret)) {
    *MeasurementDataPtr = data;
  }

  return ret;
}

/* @SWS_SoAd_00647 */
TcpIp_ReturnType SoAd_IsConnectionReady(SoAd_SoConIdType soConId,
                                        const TcpIp_SockAddrType *RemoteAddrPtr) {
  TcpIp_ReturnType ret = TCPIP_E_NOT_OK;
  SoAd_SocketContextType *context = SoAd_FindContext(soConId);

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_IS_CONNECTION_READY, SOAD_E_UNINIT,
               return TCPIP_E_NOT_OK);
  DET_VALIDATE(NULL != context, SOAD_SID_IS_CONNECTION_READY, SOAD_E_INV_SOCKETID,
               return TCPIP_E_NOT_OK);

  if (NULL != RemoteAddrPtr) {
    uint32_t remoteAddr = SoAdRead32(RemoteAddrPtr->Addr);
    /* @SWS_SoAd_00647: verify the requested remote endpoint matches the SoCon. */
    if (((0u != remoteAddr) && (remoteAddr != context->RemoteAddr)) ||
        ((0u != RemoteAddrPtr->Port) && (RemoteAddrPtr->Port != context->RemotePort))) {
      context = NULL;
    }
  }
  if (NULL == context) {
    ret = TCPIP_E_NOT_OK;
  } else if (SOAD_SOCON_ONLINE == context->Mode) {
    ret = TCPIP_E_OK;
  } else if (SOAD_SOCON_RECONNECT == context->Mode) {
    ret = TCPIP_E_PENDING;
  } else {
    ret = TCPIP_E_NOT_OK;
  }

  return ret;
}

static void SoAd_DispatchRx(TcpIp_SocketIdType SocketId, uint16_t soConId,
                            const TcpIp_SockAddrType *RemoteAddrPtr, const uint8_t *BufPtr,
                            uint16_t Length) {
  const SoAd_SocketConnectionConfigType *soCon = &soAdConfig->SoCons[soConId];
  const SoAd_SocketConnectionGroupConfigType *group = &soAdConfig->Groups[soCon->GroupIdx];
  SoAd_SocketContextType *context = &soAdConfig->Contexts[soConId];
  const SoAd_UpperLayerCallbacksType *upper = group->UpperLayer;
  const SoAd_SocketRouteConfigType *route = SoAd_FindSocketRoute(soCon->RxPduId, soConId);
  PduInfoType pduInfo;
  boolean routingEnabled;

  pduInfo.SduDataPtr = (uint8_t *)BufPtr;
  pduInfo.SduLength = Length;
  pduInfo.MetaDataPtr = (uint8_t *)RemoteAddrPtr;
  routingEnabled = SoAd_IsRoutingEnabled(group->RoutingGroupIdx);
  if ((NULL != route) && (TRUE == routingEnabled) && (TRUE == context->SpecificRoutingEnabled)) {
    /* UDP: atomic datagram, either AUTOSAR PDU Header option (@SWS_SoAd_00559)
     * or direct 1:1 delivery.
     * TCP: four mutually exclusive Rx paths:
     * 1. AUTOSAR PDU Header option (@SWS_SoAd_00771)
     * 2. Lower-layer HeaderLen + CopyRxData(SduLength=0) (@SWS_DoIP_00208)
     * 3. Unframed connection-level TP stream (@SWS_SoAd_00568)
     * 4. Direct 1:1 segment-to-PDU delivery */
    if (TCPIP_IPPROTO_UDP == group->Protocol) {
      SoAd_UpdateUdpPeer(soConId, RemoteAddrPtr);
      SoAd_RxUdp(soConId, route, upper, group, &pduInfo);
    } else if (TRUE == group->PduHeaderEnable) {
      SoAd_RxTcpPduHeader(SocketId, soConId, route, upper, context, &pduInfo);
    } else if ((TRUE == group->TpRxEnable) && (0u != group->HeaderLen)) {
      SoAd_RxTcpFramed(SocketId, soConId, route, upper, group, context, &pduInfo);
    } else if (TRUE == group->TpRxEnable) {
      SoAd_RxTcpTpStream(SocketId, soConId, route, upper, context, &pduInfo);
    } else {
      SoAd_RxTcpDirect(SocketId, route, upper, context, &pduInfo);
    }
  } else {
    SoAd_RxDrop(SocketId, Length);
  }
}

/* @SWS_SoAd_00524 */
void SoAd_RxIndication(TcpIp_SocketIdType SocketId, const TcpIp_SockAddrType *RemoteAddrPtr,
                       const uint8_t *BufPtr, uint16_t Length) {
  uint16_t soConId;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_RX_INDICATION, SOAD_E_UNINIT, return);
  DET_VALIDATE((NULL != RemoteAddrPtr) && (NULL != BufPtr), SOAD_SID_RX_INDICATION,
               SOAD_E_PARAM_POINTER, return);

  soConId = SoAd_FindSocketSoCon(SocketId, RemoteAddrPtr);
  if (SOAD_IDX_INVALID != soConId) {
    SoAd_DispatchRx(SocketId, soConId, RemoteAddrPtr, BufPtr, Length);
  }
}

/* @SWS_SoAd_00525, @SWS_Tcplp_00025, @SWS_SoAd_00542: TcpIp hands the EthIf
 * Tx buffer (or the TCP retransmit buffer) to SoAd and SoAd pulls the PDU
 * header plus payload straight into it. */
BufReq_ReturnType SoAd_CopyTxData(TcpIp_SocketIdType SocketId, uint8_t *BufPtr,
                                  PduLengthType *BufLengthPtr) {
  BufReq_ReturnType ret = BUFREQ_E_NOT_OK;
  uint16_t soConId;
  const SoAd_SocketConnectionConfigType *soCon = NULL;
  SoAd_SocketContextType *context = NULL;
  const SoAd_UpperLayerCallbacksType *upper = NULL;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_COPY_TX_DATA, SOAD_E_UNINIT, return BUFREQ_E_NOT_OK);
  DET_VALIDATE((NULL != BufPtr) && (NULL != BufLengthPtr) && (0u < *BufLengthPtr),
               SOAD_SID_COPY_TX_DATA, SOAD_E_PARAM_POINTER, return BUFREQ_E_NOT_OK);

  soConId = SoAd_FindSocketSoCon(SocketId, NULL);
  if (SOAD_IDX_INVALID != soConId) {
    soCon = &soAdConfig->SoCons[soConId];
    context = &soAdConfig->Contexts[soConId];
    upper = SoAd_GetUpperLayer(soCon->GroupIdx);
    if (SOAD_INVALID_PDU_ID != context->TxPduId) {
      ret = SoAd_PullTxData(context, upper, BufPtr, BufLengthPtr);
    }
  }

  return ret;
}

/* @SWS_SoAd_00526, @SWS_SoAd_00545, @SWS_SoAd_00558: TcpIp calls this only
 * after all TCP data of the current chunk has been acknowledged by the peer
 * (@SWS_TCPIP_00225). For a TCP TP pull session, drive the next chunk here;
 * otherwise confirm the IF or TP PDU. UDP has no TxConfirmation. */
void SoAd_TxConfirmation(TcpIp_SocketIdType SocketId, uint16_t Length) {
  uint16_t soConId;
  SoAd_SocketContextType *context = NULL;

  /* Length unused: Tx confirmation is per SoCon, not per byte count. */
  (void)Length;
  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TX_CONFIRMATION, SOAD_E_UNINIT, return);

  soConId = SoAd_FindSocketSoCon(SocketId, NULL);
  if (SOAD_IDX_INVALID != soConId) {
    context = &soAdConfig->Contexts[soConId];
    if (SOAD_INVALID_PDU_ID != context->TxPduId) {
      if ((FALSE == context->TxIsIf) && (NULL == context->TxDataPtr)) {
        SoAd_ContinueTpTx(soConId);
      } else {
        SoAd_ConfirmTx(soConId, E_OK);
      }
    }
  }
}

/* @SWS_SoAd_00527 */
Std_ReturnType SoAd_TcpAccepted(TcpIp_SocketIdType SocketId, TcpIp_SocketIdType SocketIdConnected,
                                const TcpIp_SockAddrType *RemoteAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  uint16_t gi;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TCP_ACCEPTED, SOAD_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != RemoteAddrPtr, SOAD_SID_TCP_ACCEPTED, SOAD_E_PARAM_POINTER, return E_NOT_OK);

  gi = SoAd_FindGroupBySocket(SocketId);
  if (SOAD_IDX_INVALID != gi) {
    ret = SoAd_AcceptOnGroup(gi, SocketId, SocketIdConnected, RemoteAddrPtr);
  }

  return ret;
}

/* @SWS_SoAd_00528 */
void SoAd_TcpConnected(TcpIp_SocketIdType SocketId) {
  uint16_t soConId;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TCP_CONNECTED, SOAD_E_UNINIT, return);

  soConId = SoAd_FindNextSoConOnSocket(SocketId, 0u);
  if (SOAD_IDX_INVALID != soConId) {
    if (E_OK == SoAd_TpStartOnConnect(soConId)) {
      SoAd_SetMode(soConId, SOAD_SOCON_ONLINE);
    } else {
      (void)SoAd_CloseSoCon(soConId, TRUE);
    }
  }
}

/* @SWS_SoAd_00529 */
void SoAd_TcpIpEvent(TcpIp_SocketIdType SocketId, TcpIp_EventType Event) {
  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_TCPIP_EVENT, SOAD_E_UNINIT, return);

  if ((TCPIP_TCP_RESET == Event) || (TCPIP_TCP_CLOSED == Event) ||
      (TCPIP_TCP_FIN_RECEIVED == Event) || (TCPIP_UDP_CLOSED == Event)) {
    if (TCPIP_TCP_RESET == Event) {
      uint16_t gi = SoAd_FindGroupBySocket(SocketId);
      if ((SOAD_IDX_INVALID != gi) && (TRUE == soAdConfig->Groups[gi].TcpInitiate)) {
        DET_REPORT_RUNTIME_ERROR(SOAD_SID_OPEN_SOCON, SOAD_E_TCP_AUTOCONNECT_FAILED);
      }
    }
    SoAd_ResetSocketSoCons(SocketId);
  }
}

/* @SWS_SoAd_00530 */
void SoAd_LocalIpAddrAssignmentChg(TcpIp_LocalAddrIdType IpAddrId, TcpIp_IpAddrStateType State) {
  uint16_t gi;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_LOCAL_IP_ADDR_ASSIGNMENT_CHG, SOAD_E_UNINIT, return);

  for (gi = 0u; gi < soAdConfig->NumOfGroups; gi++) {
    if (soAdConfig->Groups[gi].LocalAddrId == IpAddrId) {
      SoAd_HandleLocalIpAddrState(gi, State);
    }
  }
}

/* @SWS_SoAd_00121, @SWS_SoAd_00642 */
void SoAd_MainFunction(void) {
  uint16_t groupIdx;
  uint16_t soConId;

  DET_VALIDATE(NULL != soAdConfig, SOAD_SID_MAIN_FUNCTION, SOAD_E_UNINIT, return);

  SoAd_ProcessPendingTxConfirmations();
  for (soConId = 0u; soConId < soAdConfig->NumOfSoCons; soConId++) {
    if (TRUE == soAdConfig->Contexts[soConId].TpTxWait) {
      SoAd_ContinueTpTx(soConId);
    }
  }
  for (groupIdx = 0u; groupIdx < soAdConfig->NumOfGroups; groupIdx++) {
    SoAd_MainGroup(groupIdx);
  }
}
