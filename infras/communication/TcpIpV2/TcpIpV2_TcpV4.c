/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617); RFC 793
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIpV2_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP 0
#define AS_LOG_TCPIPI 1
#define AS_LOG_TCPIPE 2
#define TCPIP_TCP_INITIAL_ISN 0x00001000u
/* Type-checked access to the private TCP connection context of a socket. */
#define TCPIP_TCP_CTX(sock) ((TcpIpV2_TcpConnCtxType *)(sock)->Private)
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint32_t Seq;
  uint32_t Ack;
  uint16_t SrcPort;
  uint16_t DstPort;
  uint16_t Wnd;
  uint8_t Flags;
  uint8_t HdrLen;
} TcpIpV2_TcpHeaderType;
/* ================================ [ DECLARES  ] ============================================== */
static Std_ReturnType TcpIpV2_TcpParseHeader(const uint8_t *data, uint16_t len,
                                             TcpIpV2_TcpHeaderType *hdr);
static uint16_t TcpIpV2_FindTcpByIdentity(uint16_t localPort, uint16_t remotePort, uint32_t remoteAddr);
static uint16_t TcpIpV2_FindListenSocket(uint16_t localPort);
static uint16_t TcpIpV2_FindSocketIdx(const TcpIp_SocketContextType *sock);
static uint32_t TcpIpV2_GenerateIsn(uint16_t localPort, uint16_t remotePort, uint32_t remoteAddr);
static uint16_t TcpIpV2_TcpRxWindow(const TcpIp_SocketContextType *sock);
static void TcpIpV2_TcpBuildHeader(uint8_t *seg, const TcpIp_SocketContextType *sock, uint8_t flags,
                                  uint32_t seq, uint32_t ack);
static void TcpIpV2_TcpUpdateRetry(TcpIp_SocketContextType *sock, Std_ReturnType sendRet,
                                   uint8_t flags, uint32_t seq, uint32_t ack, PduLengthType len,
                                   boolean hasData);
static Std_ReturnType TcpIpV2_TcpSendSegment(uint16_t sockIdx, uint8_t flags, uint32_t seq, uint32_t ack,
                                           const uint8_t *data, PduLengthType len);
static Std_ReturnType TcpIpV2_TcpSendSegmentUnlocked(uint16_t sockIdx, uint8_t flags, uint32_t seq,
                                                   uint32_t ack, const uint8_t *data, PduLengthType len);
static void TcpIpV2_TcpSendAck(uint16_t sockIdx);
static boolean TcpIpV2_TcpShiftTxBuffer(uint16_t sockIdx, uint32_t shift, uint16_t *confirmed);
static void TcpIpV2_TcpAdvanceTx(uint16_t sockIdx, uint32_t ack, uint16_t wnd);
static Std_ReturnType TcpIpV2_TcpHandshakeAck(uint16_t sockIdx, uint32_t seq);
static void TcpIpV2_TcpProcessInOrder(uint16_t sockIdx, const uint8_t *data, uint16_t len);
static void TcpIpV2_TcpStoreOoo(uint16_t sockIdx, uint32_t seq, const uint8_t *data, uint16_t len);
static void TcpIpV2_TcpReceiveData(uint16_t sockIdx, uint32_t seq, const uint8_t *data,
                                   uint16_t len, boolean *sendAck);
static void TcpIpV2_TcpHandleFin(uint16_t sockIdx);
static void TcpIpV2_TcpHandleNonRst(uint16_t sockIdx, uint32_t seq, uint32_t ack, uint8_t flags,
                                    uint16_t wnd, const uint8_t *data, uint16_t len);
static void TcpIpV2_TcpProcessSegment(uint16_t sockIdx, uint32_t seq, uint32_t ack, uint8_t flags,
                                    uint16_t wnd, const uint8_t *data, uint16_t len);
static void TcpIpV2_TcpDrainOoo(uint16_t sockIdx);
static uint16_t TcpIpV2_TcpFindOooSlot(uint16_t sockIdx, uint32_t seq);
static uint16_t TcpIpV2_TcpAllocOooSlot(uint16_t sockIdx);
static void TcpIpV2_TcpDeliver(uint16_t sockIdx, const uint8_t *data, uint16_t len);
static void TcpIpV2_TcpNotifyConnected(uint16_t sockIdx);
static void TcpIpV2_TcpInitAcceptedSocket(TcpIp_SocketContextType *sock, uint8_t ctrlIdx,
                                          uint16_t listenIdx, uint16_t dstPort, uint16_t srcPort,
                                          uint32_t srcAddr, uint16_t wnd, uint32_t seq);
static Std_ReturnType TcpIpV2_TcpCompleteAccept(uint16_t sockIdx, uint16_t listenIdx,
                                                const TcpIp_UpperCallbacksType *callbacks,
                                                const TcpIp_SockAddrType *remoteAddr);
static Std_ReturnType TcpIpV2_TcpAcceptConnection(uint8_t ctrlIdx, uint16_t listenIdx,
                                                  uint16_t dstPort, uint16_t srcPort,
                                                  uint32_t srcAddr, uint16_t wnd, uint32_t seq,
                                                  const TcpIp_UpperCallbacksType *callbacks);
static void TcpIpV2_TcpAgeOooSlots(void);
static void TcpIpV2_TcpShortRetry(uint16_t sockIdx);
static void TcpIpV2_TcpRtoRetransmit(uint16_t sockIdx);
static void TcpIpV2_TcpZeroWndProbe(uint16_t sockIdx);
/* ================================ [ DATAS     ] ============================================== */
/* RFC 6528: keyed ISN generator state, seeded from the controller MAC at Init. */
static uint32_t tcpIpV2IsnSecret = TCPIP_TCP_INITIAL_ISN;
static uint32_t tcpIpV2IsnCounter = 0u;
/* ================================ [ LOCALS    ] ============================================== */
static uint16_t TcpIpV2_FindTcpByIdentity(uint16_t localPort, uint16_t remotePort, uint32_t remoteAddr) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t i;
  uint16_t found = TCPIP_SOCKETID_INVALID;
  TcpIp_SocketContextType *sock = NULL;
  TcpIpV2_TcpConnCtxType *conn = NULL;

  if (NULL != cfg) {
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      sock = cfg->Sockets[i].Context;
      conn = TcpIpV2_GetTcpConnCtx(sock);
      if ((NULL != conn) &&
          ((TCPIP_SOCK_CONNECTED == sock->State) || (TCPIP_SOCK_CONNECTING == sock->State)) &&
          (localPort == sock->LocalPort) && (remotePort == conn->RemotePort) &&
          (remoteAddr == conn->RemoteAddr)) {
        found = i;
        break;
      }
    }
  }

  return found;
}

static uint16_t TcpIpV2_FindListenSocket(uint16_t localPort) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t i;
  uint16_t found = TCPIP_SOCKETID_INVALID;
  TcpIp_SocketContextType *sock = NULL;

  if (NULL != cfg) {
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      sock = cfg->Sockets[i].Context;
      if ((TCPIP_SOCKET_TYPE_TCP_LISTEN == sock->Type) &&
          (TCPIP_SOCK_LISTEN == sock->State) && (localPort == sock->LocalPort)) {
        found = i;
        break;
      }
    }
  }

  return found;
}

/* Deliver directly from the Eth Rx buffer or an OOO slot: the upper layer
 * consumes the pointer synchronously within RxIndication (AUTOSAR TcpIp
 * contract, same as UDP). RxLen tracks bytes handed to the upper layer but
 * not yet confirmed via TcpIp_TcpReceived(), so the window calculation stays
 * unchanged without a local RxBuffer copy. */
static void TcpIpV2_TcpDeliver(uint16_t sockIdx, const uint8_t *data, uint16_t len) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetSocketCallbacks((TcpIp_SocketIdType)sockIdx);
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SockAddrType remoteAddr;
  TcpIp_SocketContextType *sock = NULL;

  if ((NULL != cfg) && (len > 0u)) {
    sock = cfg->Sockets[sockIdx].Context;
    if ((NULL != callbacks) && (NULL != callbacks->RxIndication)) {
      SchM_Enter_TcpIp_TCPIP_DATA();
      TCPIP_TCP_CTX(sock)->RxLen += len;
      remoteAddr.Domain = TCPIP_AF_INET;
      remoteAddr.Port = TCPIP_TCP_CTX(sock)->RemotePort;
      TcpIpWrite32(remoteAddr.Addr, TCPIP_TCP_CTX(sock)->RemoteAddr);
      SchM_Exit_TcpIp_TCPIP_DATA();
      callbacks->RxIndication((TcpIp_SocketIdType)sockIdx, &remoteAddr, data, len);
    }
  }
}

static void TcpIpV2_TcpNotifyConnected(uint16_t sockIdx) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetSocketCallbacks((TcpIp_SocketIdType)sockIdx);

  if ((NULL != callbacks) && (NULL != callbacks->TcpConnected)) {
    callbacks->TcpConnected((TcpIp_SocketIdType)sockIdx);
  }
}

/* @SWS_TCPIP_00029 / RFC 6528: per-4-tuple opaque ISN derived from a MAC-seeded
 * secret and a monotonic counter, not a predictable fixed offset. */
static uint32_t TcpIpV2_GenerateIsn(uint16_t localPort, uint16_t remotePort, uint32_t remoteAddr) {
  tcpIpV2IsnCounter += 0x01000193u;
  tcpIpV2IsnSecret ^= tcpIpV2IsnCounter;
  return tcpIpV2IsnSecret + ((uint32_t)localPort << 8) + remotePort + remoteAddr;
}

void TcpIpV2_TcpV4IsnInit(void) {
  uint8_t mac[ETH_MAC_ADDR_LENGTH];

  EthIf_GetPhysAddr(0u, mac);
  tcpIpV2IsnSecret = TCPIP_TCP_INITIAL_ISN;
  for (uint8_t i = 0u; i < ETH_MAC_ADDR_LENGTH; i++) {
    tcpIpV2IsnSecret = (tcpIpV2IsnSecret * 33u) ^ mac[i];
  }
  tcpIpV2IsnCounter = 0u;
}

static uint16_t TcpIpV2_FindSocketIdx(const TcpIp_SocketContextType *sock) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t i;
  uint16_t found = TCPIP_SOCKETID_INVALID;

  if (NULL != cfg) {
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      if (cfg->Sockets[i].Context == sock) {
        found = i;
        break;
      }
    }
  }

  return found;
}

static uint16_t TcpIpV2_TcpRxWindow(const TcpIp_SocketContextType *sock) {
  uint16_t window = 0u;

  if (TCPIP_TCP_CTX(sock)->RxLen < TCPIP_TCP_RX_WINDOW) {
    window = TCPIP_TCP_RX_WINDOW - TCPIP_TCP_CTX(sock)->RxLen;
    if (window < TCPIP_TCP_SILLY_WINDOW_THRESHOLD) {
      window = 0u;
    }
  }

  return window;
}

static void TcpIpV2_TcpBuildHeader(uint8_t *seg, const TcpIp_SocketContextType *sock, uint8_t flags,
                                   uint32_t seq, uint32_t ack) {
  memset(seg, 0, TCPIP_TCP_HEADER_LENGTH);
  TcpIpWrite16(&seg[0], sock->LocalPort);
  TcpIpWrite16(&seg[2], TCPIP_TCP_CTX(sock)->RemotePort);
  TcpIpWrite32(&seg[4], seq);
  TcpIpWrite32(&seg[8], ack);
  seg[12] = 0x50u; /* Data offset = 5 * 4 bytes */
  seg[13] = flags;
  TcpIpWrite16(&seg[14], TcpIpV2_TcpRxWindow(sock));
  TcpIpWrite16(&seg[16], 0u);
  TcpIpWrite16(&seg[18], 0u);
}

static void TcpIpV2_TcpUpdateRetry(TcpIp_SocketContextType *sock, Std_ReturnType sendRet,
                                   uint8_t flags, uint32_t seq, uint32_t ack, PduLengthType len,
                                   boolean hasData) {
  if (E_OK == sendRet) {
    TCPIP_TCP_CTX(sock)->RetryCount = 0u;
    TCPIP_TCP_CTX(sock)->RetryDelay = 0u;
  } else if (E_NOT_OK == sendRet) {
    /* EthIf_ProvideTxBuffer / EthIf_Transmit / ARP temporarily unavailable:
     * retry a bounded number of times from TcpIpV2_TcpV4MainFunction. Data
     * payload stays in TxBuffer (no extra MSS-sized RAM per socket). */
    if (0xFFu != TCPIP_TCP_CTX(sock)->RetryDelay) {
      TCPIP_TCP_CTX(sock)->RetryCount = TCPIP_TCP_TX_RETRY_MAX;
    }
    if (TCPIP_TCP_CTX(sock)->RetryCount > 0u) {
      TCPIP_TCP_CTX(sock)->RetryFlags = flags;
      TCPIP_TCP_CTX(sock)->RetrySeq = seq;
      TCPIP_TCP_CTX(sock)->RetryAck = ack;
      TCPIP_TCP_CTX(sock)->RetryLen = len;
      TCPIP_TCP_CTX(sock)->RetryHasData = hasData ? 1u : 0u;
      TCPIP_TCP_CTX(sock)->RetryDelay = TCPIP_TCP_TX_RETRY_MS;
    } else {
      TCPIP_TCP_CTX(sock)->RetryDelay = 0u; /* retries exhausted */
    }
  } else {
    /* permanent error (e.g. TCPIP_E_MSGSIZE): no short retry */
    TCPIP_TCP_CTX(sock)->RetryCount = 0u;
    TCPIP_TCP_CTX(sock)->RetryDelay = 0u;
  }
}

static Std_ReturnType TcpIpV2_TcpSendSegment(uint16_t sockIdx, uint8_t flags, uint32_t seq, uint32_t ack,
                                           const uint8_t *data, PduLengthType len) {
  Std_ReturnType ret;

  SchM_Enter_TcpIp_TCPIP_DATA();
  ret = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, flags, seq, ack, data, len);
  SchM_Exit_TcpIp_TCPIP_DATA();

  return ret;
}

/* Caller must hold SchM_Enter_TcpIp_TCPIP_DATA(). */
static Std_ReturnType TcpIpV2_TcpSendSegmentUnlocked(uint16_t sockIdx, uint8_t flags, uint32_t seq,
                                                   uint32_t ack, const uint8_t *data, PduLengthType len) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  TcpIp_SocketContextType *sock = NULL;
  TcpIpV2_TxBufType txBuf;
  uint8_t dstMac[6];
  uint8_t *seg;
  PduLengthType segLen = TCPIP_TCP_HEADER_LENGTH + len;
  PduLengthType ipTotalLen = TCPIP_IPV4_HEADER_LENGTH + segLen;
  uint16_t sum;
  Std_ReturnType sendRet = E_NOT_OK;
  boolean hasData = (NULL != data) && (len > 0u);

  if (NULL != cfg) {
    sock = cfg->Sockets[sockIdx].Context;
    sendRet = TcpIpV2_AcquireIpv4TxBuf(sock->CtrlIdx, TCPIP_TCP_CTX(sock)->RemoteAddr, ipTotalLen, dstMac, &itf,
                                       &txBuf);
    if (E_OK == sendRet) {
      seg = &txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH];
      TcpIpV2_TcpBuildHeader(seg, sock, flags, seq, ack);
      if (TRUE == hasData) {
        memcpy(&seg[TCPIP_TCP_HEADER_LENGTH], data, len);
      }
      sum = TcpIpV2_PseudoHeaderChecksum(TcpIpV2_GetLocalIpAddr(itf), TCPIP_TCP_CTX(sock)->RemoteAddr, TCPIP_IPPROTO_TCP, segLen);
      sum = TcpIpV2_Sum(sum, seg, segLen);
      sum = (uint16_t)(~sum);
      TcpIpWrite16(&seg[16], sum);
      sendRet = TcpIpV2_CommitIpv4TxBuf(sock->CtrlIdx, dstMac, itf, TCPIP_IPPROTO_TCP,
                                        TCPIP_TCP_CTX(sock)->RemoteAddr, &txBuf, ipTotalLen);
    }
    TcpIpV2_TcpUpdateRetry(sock, sendRet, flags, seq, ack, len, hasData);
  }

  return sendRet;
}

static void TcpIpV2_TcpSendAck(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = NULL;
  Std_ReturnType sendRet;

  if (NULL != cfg) {
    sock = cfg->Sockets[sockIdx].Context;
    sendRet = TcpIpV2_TcpSendSegment(sockIdx, TCPIP_TCP_ACK, TCPIP_TCP_CTX(sock)->SndNxt, TCPIP_TCP_CTX(sock)->RxNextSeq, NULL,
                                     0u);
    if (E_OK != sendRet) {
      /* Pure ACK carries no data: it is not short-retried, the peer's next
       * segment or the RTO timer will trigger the next ACK. Count the drop. */
      TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
    }
  }
}

/* Flush buffered Tx data honoring both peer receive window and congestion
 * window; returns the actual send error instead of always E_OK. */
Std_ReturnType TcpIpV2_TcpFlush(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = NULL;
  PduLengthType segLen;
  uint32_t pending;
  uint32_t wnd;
  uint32_t allowed;
  Std_ReturnType sendRet = E_NOT_OK;
  Std_ReturnType flushRet = E_OK;

  if (NULL != cfg) {
    sock = cfg->Sockets[sockIdx].Context;
    SchM_Enter_TcpIp_TCPIP_DATA();
    wnd = TCPIP_TCP_CTX(sock)->SndWnd;
    if (wnd > TCPIP_TCP_CTX(sock)->Cwnd) {
      wnd = TCPIP_TCP_CTX(sock)->Cwnd;
    }
    if (wnd > 0u) {
      TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer = 0u;
    }
    while (TCPIP_TCP_CTX(sock)->TxOffset < TCPIP_TCP_CTX(sock)->TxLen) {
      allowed = (wnd > TCPIP_TCP_CTX(sock)->TxOffset) ? (wnd - TCPIP_TCP_CTX(sock)->TxOffset) : 0u;
      if (0u == allowed) {
        /* Peer window or congestion window exhausted: data stays buffered
         * until the next ACK/window update; this is not a transmit error.
         * RFC 1122: arm the persist timer when the peer advertised a zero
         * window so a 1-byte probe can detect a lost window update. */
        if ((0u == TCPIP_TCP_CTX(sock)->SndWnd) && (0u == TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer)) {
          TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer = TCPIP_TCP_ZERO_WND_PROBE_TICKS;
        }
        break;
      }
      pending = TCPIP_TCP_CTX(sock)->TxLen - TCPIP_TCP_CTX(sock)->TxOffset;
      if (pending > allowed) {
        pending = allowed;
      }
      if (pending > TCPIP_TCP_DEFAULT_MSS) {
        segLen = TCPIP_TCP_DEFAULT_MSS;
      } else {
        segLen = pending;
      }
      sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, (uint8_t)(TCPIP_TCP_PSH | TCPIP_TCP_ACK),
                                              TCPIP_TCP_CTX(sock)->TxBase + TCPIP_TCP_CTX(sock)->TxOffset, TCPIP_TCP_CTX(sock)->RxNextSeq,
                                              &TCPIP_TCP_CTX(sock)->TxBuffer[TCPIP_TCP_CTX(sock)->TxOffset], segLen);
      if (E_OK == sendRet) {
        TCPIP_TCP_CTX(sock)->TxOffset += segLen;
        TCPIP_TCP_CTX(sock)->SndNxt = TCPIP_TCP_CTX(sock)->TxBase + TCPIP_TCP_CTX(sock)->TxOffset;
        TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
      } else {
        /* keep TxOffset so short retry / RTO retransmits the same bytes */
        flushRet = sendRet;
        break;
      }
    }
    SchM_Exit_TcpIp_TCPIP_DATA();
  }

  return flushRet;
}

static uint16_t TcpIpV2_TcpFindOooSlot(uint16_t sockIdx, uint32_t seq) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t i;
  uint16_t found = TCPIP_OOO_SLOT_INVALID;

  if (NULL != cfg) {
    for (i = 0u; i < cfg->NumOfOooSlots; i++) {
      if ((cfg->OooPool[i].Owner == sockIdx) && (cfg->OooPool[i].Len > 0u) &&
          (cfg->OooPool[i].Seq == seq)) {
        found = i;
        break;
      }
    }
  }

  return found;
}

static uint16_t TcpIpV2_TcpAllocOooSlot(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t i;
  uint16_t found = TCPIP_OOO_SLOT_INVALID;
  uint16_t oldest = TCPIP_OOO_SLOT_INVALID;
  uint32_t maxAge = 0u;

  if (NULL != cfg) {
    for (i = 0u; i < cfg->NumOfOooSlots; i++) {
      if (TCPIP_SOCKETID_INVALID == cfg->OooPool[i].Owner) {
        found = i;
        break;
      }
      if (cfg->OooPool[i].Age > maxAge) {
        maxAge = cfg->OooPool[i].Age;
        oldest = i;
      }
    }
    if (TCPIP_OOO_SLOT_INVALID == found) {
      found = oldest;
    }
    if (TCPIP_OOO_SLOT_INVALID != found) {
      cfg->OooPool[found].Owner = sockIdx;
      cfg->OooPool[found].Age = 0u;
    }
  }

  return found;
}

/* @SWS_TCPIP_00029 / DESIGN.md section 3: drain contiguous OOO slots */
static void TcpIpV2_TcpDrainOoo(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = NULL;
  uint16_t slot;
  uint16_t copyLen;
  boolean progressed = TRUE;

  if (NULL != cfg) {
    sock = cfg->Sockets[sockIdx].Context;
    while (TRUE == progressed) {
      progressed = FALSE;
      slot = TcpIpV2_TcpFindOooSlot(sockIdx, TCPIP_TCP_CTX(sock)->RxNextSeq);
      if (TCPIP_OOO_SLOT_INVALID != slot) {
        copyLen = cfg->OooPool[slot].Len;
        TCPIP_TCP_CTX(sock)->RxNextSeq += copyLen;
        cfg->OooPool[slot].Owner = TCPIP_SOCKETID_INVALID;
        cfg->OooPool[slot].Len = 0u;
        TcpIpV2_TcpDeliver(sockIdx, cfg->OooPool[slot].Data, copyLen);
        progressed = TRUE;
      }
    }
  }
}

/* Caller must hold SchM_Enter_TcpIp_TCPIP_DATA(). Upper-layer
 * ReportTxConfirmation is deferred by TcpAdvanceTx outside the critical section. */
static boolean TcpIpV2_TcpShiftTxBuffer(uint16_t sockIdx, uint32_t shift, uint16_t *confirmed) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;

  *confirmed = (uint16_t)TCPIP_TCP_CTX(sock)->TxLen;
  TCPIP_TCP_CTX(sock)->TxLen -= shift;
  TCPIP_TCP_CTX(sock)->TxBase = TCPIP_TCP_CTX(sock)->SndUna;
  if (TCPIP_TCP_CTX(sock)->TxOffset > shift) {
    TCPIP_TCP_CTX(sock)->TxOffset -= shift;
  } else {
    TCPIP_TCP_CTX(sock)->TxOffset = 0u;
  }
  if (TCPIP_TCP_CTX(sock)->TxLen > 0u) {
    memmove(TCPIP_TCP_CTX(sock)->TxBuffer, &TCPIP_TCP_CTX(sock)->TxBuffer[shift], TCPIP_TCP_CTX(sock)->TxLen);
  }

  return (0u == TCPIP_TCP_CTX(sock)->TxLen) ? TRUE : FALSE;
}

static void TcpIpV2_TcpFinishClose(uint16_t sockIdx) {
  TcpIpV2_ReportEvent((TcpIp_SocketIdType)sockIdx, TCPIP_TCP_CLOSED);
  SchM_Enter_TcpIp_TCPIP_DATA();
  TcpIpV2_CleanupSocket(TcpIpV2_GetConfig()->Sockets[sockIdx].Context);
  SchM_Exit_TcpIp_TCPIP_DATA();
}

static void TcpIpV2_TcpAdvanceTx(uint16_t sockIdx, uint32_t ack, uint16_t wnd) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  uint32_t oldUna;
  uint32_t acked;
  uint16_t confirmed = 0u;
  boolean reportTxConf = FALSE;
  boolean finishClose = FALSE;

  SchM_Enter_TcpIp_TCPIP_DATA();
  TCPIP_TCP_CTX(sock)->SndWnd = wnd;
  oldUna = TCPIP_TCP_CTX(sock)->SndUna;
  if (TCPIP_SeqAfter(ack, TCPIP_TCP_CTX(sock)->SndUna)) {
    TCPIP_TCP_CTX(sock)->SndUna = ack;
  }
  /* RFC 793/5681: slow start / congestion avoidance on new ACKs */
  acked = TCPIP_TCP_CTX(sock)->SndUna - oldUna;
  if (acked > 0u) {
    if (TCPIP_TCP_CTX(sock)->Cwnd < TCPIP_TCP_CTX(sock)->Ssthresh) {
      TCPIP_TCP_CTX(sock)->Cwnd = (uint16_t)((TCPIP_TCP_CTX(sock)->Cwnd + TCPIP_TCP_DEFAULT_MSS) & 0xFFFFu);
    } else {
      uint32_t inc = ((uint32_t)TCPIP_TCP_DEFAULT_MSS * TCPIP_TCP_DEFAULT_MSS) / TCPIP_TCP_CTX(sock)->Cwnd;
      TCPIP_TCP_CTX(sock)->Cwnd = (uint16_t)((TCPIP_TCP_CTX(sock)->Cwnd + inc) & 0xFFFFu);
    }
  }
  /* A segment may have been sent by the short-retry/RTO path while
   * TcpIpV2_TcpFlush() did not advance SndNxt. Keep SndNxt >= SndUna. */
  if (TCPIP_SeqAfter(TCPIP_TCP_CTX(sock)->SndUna, TCPIP_TCP_CTX(sock)->SndNxt)) {
    TCPIP_TCP_CTX(sock)->SndNxt = TCPIP_TCP_CTX(sock)->SndUna;
  }
  if (TCPIP_SeqAfter(TCPIP_TCP_CTX(sock)->SndUna, TCPIP_TCP_CTX(sock)->TxBase)) {
    uint32_t shift = TCPIP_TCP_CTX(sock)->SndUna - TCPIP_TCP_CTX(sock)->TxBase;
    if (shift <= TCPIP_TCP_CTX(sock)->TxLen) {
      reportTxConf = TcpIpV2_TcpShiftTxBuffer(sockIdx, shift, &confirmed);
    } else if (0u == TCPIP_TCP_CTX(sock)->TxLen) {
      /* pure ACK / FIN: keep TxBase aligned with SndUna */
      TCPIP_TCP_CTX(sock)->TxBase = TCPIP_TCP_CTX(sock)->SndUna;
    }
  } else if (0u == TCPIP_TCP_CTX(sock)->TxLen) {
    TCPIP_TCP_CTX(sock)->TxBase = TCPIP_TCP_CTX(sock)->SndUna;
  }
  if (0u == TCPIP_TCP_CTX(sock)->TxLen) {
    TCPIP_TCP_CTX(sock)->RtoTimer = 0u;
  }
  /* FIN ACK tracking for graceful close (RFC 793) */
  if ((TCPIP_TCP_STATE_FIN_WAIT_1 == TCPIP_TCP_CTX(sock)->TcpState) &&
      (FALSE == TCPIP_SeqAfter(TCPIP_TCP_CTX(sock)->SndNxt, TCPIP_TCP_CTX(sock)->SndUna))) {
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_FIN_WAIT_2;
    TCPIP_TCP_CTX(sock)->FinRetry = 0u;
  } else if ((TCPIP_TCP_STATE_CLOSING == TCPIP_TCP_CTX(sock)->TcpState) &&
             (FALSE == TCPIP_SeqAfter(TCPIP_TCP_CTX(sock)->SndNxt, TCPIP_TCP_CTX(sock)->SndUna))) {
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_TIME_WAIT;
    TCPIP_TCP_CTX(sock)->TimeoutTimer = TCPIP_TCP_TIME_WAIT_MS;
    TCPIP_TCP_CTX(sock)->FinRetry = 0u;
  } else if ((TCPIP_TCP_STATE_LAST_ACK == TCPIP_TCP_CTX(sock)->TcpState) &&
             (FALSE == TCPIP_SeqAfter(TCPIP_TCP_CTX(sock)->SndNxt, TCPIP_TCP_CTX(sock)->SndUna))) {
    finishClose = TRUE;
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
  /* @SWS_TCPIP_00225: report upper layers outside the exclusive area */
  if (TRUE == reportTxConf) {
    TcpIpV2_ReportTxConfirmation((TcpIp_SocketIdType)sockIdx, confirmed);
  }
  if (TRUE == finishClose) {
    TcpIpV2_TcpFinishClose(sockIdx);
  }
}

static Std_ReturnType TcpIpV2_TcpHandshakeAck(uint16_t sockIdx, uint32_t seq) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  Std_ReturnType ret = E_NOT_OK;
  boolean notifyConnected = FALSE;
  boolean sendAck = FALSE;

  SchM_Enter_TcpIp_TCPIP_DATA();
  if (TCPIP_TCP_STATE_SYN_SENT == TCPIP_TCP_CTX(sock)->TcpState) {
    TCPIP_TCP_CTX(sock)->RxNextSeq = seq + 1u;
    sock->State = TCPIP_SOCK_CONNECTED;
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_ESTABLISHED;
    TCPIP_TCP_CTX(sock)->TimeoutTimer = 0u;
    sendAck = TRUE;
    notifyConnected = TRUE;
    ret = E_OK;
  } else if (TCPIP_TCP_STATE_SYN_RCVD == TCPIP_TCP_CTX(sock)->TcpState) {
    sock->State = TCPIP_SOCK_CONNECTED;
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_ESTABLISHED;
    TCPIP_TCP_CTX(sock)->PendingAccept = 1u;
    notifyConnected = TRUE;
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
  if (TRUE == sendAck) {
    TcpIpV2_TcpSendAck(sockIdx);
  }
  if (TRUE == notifyConnected) {
    TcpIpV2_TcpNotifyConnected(sockIdx);
  }

  return ret;
}

static void TcpIpV2_TcpProcessInOrder(uint16_t sockIdx, const uint8_t *data, uint16_t len) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;

  TCPIP_TCP_CTX(sock)->RxNextSeq += len;
  TcpIpV2_TcpDeliver(sockIdx, data, len);
  TcpIpV2_TcpDrainOoo(sockIdx);
}

static void TcpIpV2_TcpStoreOoo(uint16_t sockIdx, uint32_t seq, const uint8_t *data, uint16_t len) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t slot;

  if (len > TCPIP_TCP_REASSEMBLY_SLOT_SIZE) {
    ASLOG(TCPIPE, ("TcpIpV2: OOO truncated seq=%u len=%u -> %u\n", (unsigned)seq, (unsigned)len,
                   (unsigned)TCPIP_TCP_REASSEMBLY_SLOT_SIZE));
    len = TCPIP_TCP_REASSEMBLY_SLOT_SIZE;
  }
  /* Retransmissions re-send OOO segments we already hold because the
   * cumulative ACK keeps pointing at the missing gap. Deduplicate by exact
   * Seq before consuming another slot from the small fixed OOO pool. */
  slot = TcpIpV2_TcpFindOooSlot(sockIdx, seq);
  if (TCPIP_OOO_SLOT_INVALID != slot) {
    cfg->OooPool[slot].Age = 0u;
    if (len > cfg->OooPool[slot].Len) {
      memcpy(&cfg->OooPool[slot].Data[cfg->OooPool[slot].Len],
             &data[cfg->OooPool[slot].Len], len - cfg->OooPool[slot].Len);
      cfg->OooPool[slot].Len = len;
    }
  } else {
    slot = TcpIpV2_TcpAllocOooSlot(sockIdx);
    if (TCPIP_OOO_SLOT_INVALID != slot) {
      cfg->OooPool[slot].Seq = seq;
      cfg->OooPool[slot].Len = len;
      memcpy(cfg->OooPool[slot].Data, data, len);
    }
  }
}

static void TcpIpV2_TcpReceiveData(uint16_t sockIdx, uint32_t seq, const uint8_t *data,
                                   uint16_t len, boolean *sendAck) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;

  if (FALSE == TCPIP_SeqAfter(seq + len, TCPIP_TCP_CTX(sock)->RxNextSeq)) {
    /* old / duplicate segment: cumulative ACK helps peer fast retransmit */
    *sendAck = TRUE;
  } else if (TCPIP_SeqAfter(seq, TCPIP_TCP_CTX(sock)->RxNextSeq + TCPIP_TCP_CTX(sock)->RxWnd)) {
    /* beyond receive window */
    *sendAck = TRUE;
  } else if (seq == TCPIP_TCP_CTX(sock)->RxNextSeq) {
    TcpIpV2_TcpProcessInOrder(sockIdx, data, len);
    *sendAck = TRUE;
  } else if (TRUE == TCPIP_SeqAfter(seq, TCPIP_TCP_CTX(sock)->RxNextSeq)) {
    /* true gap: keep in fixed OOO pool; drop when full */
    TcpIpV2_TcpStoreOoo(sockIdx, seq, data, len);
    *sendAck = TRUE;
  }
}

static void TcpIpV2_TcpHandleFin(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  boolean reportFin = FALSE;

  SchM_Enter_TcpIp_TCPIP_DATA();
  TCPIP_TCP_CTX(sock)->RxNextSeq++;
  if (TCPIP_TCP_STATE_FIN_WAIT_1 == TCPIP_TCP_CTX(sock)->TcpState) {
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_CLOSING;
  } else if (TCPIP_TCP_STATE_FIN_WAIT_2 == TCPIP_TCP_CTX(sock)->TcpState) {
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_TIME_WAIT;
    TCPIP_TCP_CTX(sock)->TimeoutTimer = TCPIP_TCP_TIME_WAIT_MS;
    TCPIP_TCP_CTX(sock)->RtoTimer = 0u;
  } else if (TCPIP_TCP_STATE_ESTABLISHED == TCPIP_TCP_CTX(sock)->TcpState) {
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_CLOSE_WAIT;
    reportFin = TRUE;
  } else {
    /* CLOSE_WAIT / LAST_ACK / TIME_WAIT: duplicate or late FIN, ignore */
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
  if (TRUE == reportFin) {
    TcpIpV2_ReportEvent((TcpIp_SocketIdType)sockIdx, TCPIP_TCP_FIN_RECEIVED);
  }
}

static void TcpIpV2_TcpHandleNonRst(uint16_t sockIdx, uint32_t seq, uint32_t ack, uint8_t flags,
                                    uint16_t wnd, const uint8_t *data, uint16_t len) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  Std_ReturnType handshakeRet = E_NOT_OK;
  boolean sendAck = FALSE;

  if (0u != (flags & TCPIP_TCP_ACK)) {
    TcpIpV2_TcpAdvanceTx(sockIdx, ack, wnd);
    handshakeRet = TcpIpV2_TcpHandshakeAck(sockIdx, seq);
  } else {
    SchM_Enter_TcpIp_TCPIP_DATA();
    TCPIP_TCP_CTX(sock)->SndWnd = wnd;
    SchM_Exit_TcpIp_TCPIP_DATA();
  }
  if (0u == (flags & TCPIP_TCP_SYN)) {
    if (len > 0u) {
      TcpIpV2_TcpReceiveData(sockIdx, seq, data, len, &sendAck);
    }
    if (0u != (flags & TCPIP_TCP_FIN)) {
      TcpIpV2_TcpHandleFin(sockIdx);
      sendAck = TRUE;
    }
    if (TRUE == sendAck) {
      TcpIpV2_TcpSendAck(sockIdx);
    }
  } else if (E_OK != handshakeRet) {
    TcpIpV2_TcpSendAck(sockIdx);
  }
  if ((wnd > 0u) && (TCPIP_TCP_CTX(sock)->TxLen > TCPIP_TCP_CTX(sock)->TxOffset)) {
    /* Window reopened: TcpIpV2_TcpFlush() cancels the persist timer. */
    TcpIpV2_TcpFlush(sockIdx);
  }
}

/* @SWS_TCPIP_00029 / DESIGN.md section 3: gap-based, cumulative ACK, OOO reassembly */
static void TcpIpV2_TcpProcessSegment(uint16_t sockIdx, uint32_t seq, uint32_t ack, uint8_t flags,
                                    uint16_t wnd, const uint8_t *data, uint16_t len) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();

  if (NULL != cfg) {
    if (0u != (flags & TCPIP_TCP_RST)) {
      (void)wnd;
      TcpIpV2_ReportEvent((TcpIp_SocketIdType)sockIdx, TCPIP_TCP_RESET);
      SchM_Enter_TcpIp_TCPIP_DATA();
      TcpIpV2_CleanupSocket(cfg->Sockets[sockIdx].Context);
      SchM_Exit_TcpIp_TCPIP_DATA();
    } else {
      TcpIpV2_TcpHandleNonRst(sockIdx, seq, ack, flags, wnd, data, len);
    }
  }
}
static Std_ReturnType TcpIpV2_TcpParseHeader(const uint8_t *data, uint16_t len,
                                             TcpIpV2_TcpHeaderType *hdr) {
  Std_ReturnType ret = E_NOT_OK;

  hdr->SrcPort = TcpIpRead16(&data[0]);
  hdr->DstPort = TcpIpRead16(&data[2]);
  hdr->Seq = TcpIpRead32(&data[4]);
  hdr->Ack = TcpIpRead32(&data[8]);
  hdr->HdrLen = (uint8_t)((data[12] >> 4) * 4u);
  hdr->Flags = data[13];
  hdr->Wnd = TcpIpRead16(&data[14]);

  if ((hdr->HdrLen >= TCPIP_TCP_HEADER_LENGTH) && (hdr->HdrLen <= len)) {
    ret = E_OK;
  }

  return ret;
}

static void TcpIpV2_TcpInitAcceptedSocket(TcpIp_SocketContextType *sock, uint8_t ctrlIdx,
                                          uint16_t listenIdx, uint16_t dstPort, uint16_t srcPort,
                                          uint32_t srcAddr, uint16_t wnd, uint32_t seq) {
  /* Private TCP_ACCEPTED context has already been bound by TcpIpV2_BindTcpConnCtx(). */
  sock->Protocol = TCPIP_IPPROTO_TCP;
  sock->State = TCPIP_SOCK_CONNECTED;
  sock->CtrlIdx = ctrlIdx;
  sock->LocalPort = dstPort;
  TCPIP_TCP_CTX(sock)->RemotePort = srcPort;
  TCPIP_TCP_CTX(sock)->RemoteAddr = srcAddr;
  TCPIP_TCP_CTX(sock)->Cwnd = TCPIP_TCP_INITIAL_CWND;
  TCPIP_TCP_CTX(sock)->Ssthresh = 0xFFFFu;
  TCPIP_TCP_CTX(sock)->LastError = 0u;
  TCPIP_TCP_CTX(sock)->SndNxt = TcpIpV2_GenerateIsn(dstPort, srcPort, srcAddr);
  TCPIP_TCP_CTX(sock)->SndUna = TCPIP_TCP_CTX(sock)->SndNxt;
  TCPIP_TCP_CTX(sock)->TxBase = TCPIP_TCP_CTX(sock)->SndNxt;
  TCPIP_TCP_CTX(sock)->TxLen = 0u;
  TCPIP_TCP_CTX(sock)->TxOffset = 0u;
  TCPIP_TCP_CTX(sock)->RxNextSeq = seq + 1u;
  TCPIP_TCP_CTX(sock)->RxLen = 0u;
  TCPIP_TCP_CTX(sock)->SndWnd = wnd;
  TCPIP_TCP_CTX(sock)->PendingAccept = 0u;
  TCPIP_TCP_CTX(sock)->ListenSocket = listenIdx;
  TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_SYN_RCVD;
}

static Std_ReturnType TcpIpV2_TcpCompleteAccept(uint16_t sockIdx, uint16_t listenIdx,
                                                const TcpIp_UpperCallbacksType *callbacks,
                                                const TcpIp_SockAddrType *remoteAddr) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  Std_ReturnType acceptRet = E_OK;

  if ((NULL != callbacks) && (NULL != callbacks->TcpAccepted)) {
    acceptRet = callbacks->TcpAccepted((TcpIp_SocketIdType)listenIdx,
                                       (TcpIp_SocketIdType)sockIdx, remoteAddr);
  }
  if (E_OK == acceptRet) {
    acceptRet = TcpIpV2_TcpSendSegment(sockIdx, (uint8_t)(TCPIP_TCP_SYN | TCPIP_TCP_ACK),
                                       TCPIP_TCP_CTX(sock)->SndNxt, TCPIP_TCP_CTX(sock)->RxNextSeq, NULL, 0u);
    TCPIP_TCP_CTX(sock)->SndNxt++;
  }
  if (E_OK != acceptRet) {
    /* Either upper-layer accept or SYN-ACK transmit failed:
     * TcpIpV2_TcpSendSegment arms bounded SYN-ACK short retry on
     * E_NOT_OK, permanent errors release the half-open socket. */
    if (0u == TCPIP_TCP_CTX(sock)->RetryCount) {
      TcpIpV2_CleanupSocket(sock);
    }
  }

  return acceptRet;
}

static Std_ReturnType TcpIpV2_TcpAcceptConnection(uint8_t ctrlIdx, uint16_t listenIdx,
                                                  uint16_t dstPort, uint16_t srcPort,
                                                  uint32_t srcAddr, uint16_t wnd, uint32_t seq,
                                                  const TcpIp_UpperCallbacksType *callbacks) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIpV2_TcpListenCtxType *listenCtx = TcpIpV2_GetTcpListenCtx(cfg->Sockets[listenIdx].Context);
  TcpIp_SockAddrType remoteAddr;
  Std_ReturnType acceptRet = E_OK;
  TcpIpV2_TcpConnCtxType *conn = NULL;
  uint16_t channels = 0u;
  uint16_t i;

  remoteAddr.Domain = TCPIP_AF_INET;
  remoteAddr.Port = srcPort;
  TcpIpWrite32(remoteAddr.Addr, srcAddr);
  /* @SWS_TCPIP_00023: enforce MaxChannels accepted connections per listen socket. */
  if (NULL == listenCtx) {
    acceptRet = E_NOT_OK;
  } else {
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      TcpIp_SocketContextType *candidate = cfg->Sockets[i].Context;
      if ((TCPIP_SOCKET_TYPE_TCP_ACCEPTED == candidate->Type) &&
          (TCPIP_SOCK_FREE != candidate->State) &&
          (TCPIP_TCP_CTX(candidate)->ListenSocket == listenIdx)) {
        if (channels >= listenCtx->MaxChannels) {
          acceptRet = E_NOT_OK;
          break;
        }
        channels++;
      }
    }
  }
  if (E_OK == acceptRet) {
    acceptRet = E_NOT_OK;
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      TcpIp_SocketContextType *candidate = cfg->Sockets[i].Context;
      if ((TCPIP_SOCK_FREE == candidate->State) &&
          (cfg->Sockets[i].Owner == cfg->Sockets[listenIdx].Owner)) {
        conn = TcpIpV2_BindTcpConnCtx(candidate, TCPIP_SOCKET_TYPE_TCP_ACCEPTED,
                                      TCPIP_SID_RX_INDICATION);
        if (NULL == conn) {
          break;
        }
        TcpIpV2_TcpInitAcceptedSocket(candidate, ctrlIdx, listenIdx, dstPort, srcPort, srcAddr,
                                      wnd, seq);
        acceptRet = TcpIpV2_TcpCompleteAccept(i, listenIdx, callbacks, &remoteAddr);
        break;
      }
    }
  }

  return acceptRet;
}

static void TcpIpV2_TcpAgeOooSlots(void) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  uint16_t slotIdx;

  for (slotIdx = 0u; slotIdx < cfg->NumOfOooSlots; slotIdx++) {
    if (TCPIP_SOCKETID_INVALID != cfg->OooPool[slotIdx].Owner) {
      cfg->OooPool[slotIdx].Age++;
      if (cfg->OooPool[slotIdx].Age >= TCPIP_OOO_AGE_TIMEOUT_MS) {
        cfg->OooPool[slotIdx].Owner = TCPIP_SOCKETID_INVALID;
        cfg->OooPool[slotIdx].Len = 0u;
      }
    }
  }
}

static void TcpIpV2_TcpShortRetry(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  const uint8_t *data = NULL;
  PduLengthType retryLen = TCPIP_TCP_CTX(sock)->RetryLen;
  uint8_t flags = TCPIP_TCP_CTX(sock)->RetryFlags;
  Std_ReturnType sendRet;

  SchM_Enter_TcpIp_TCPIP_DATA();
  if (TCPIP_TCP_CTX(sock)->RetryDelay > 0u) {
    TCPIP_TCP_CTX(sock)->RetryDelay--;
  }
  if (0u == TCPIP_TCP_CTX(sock)->RetryDelay) {
    TCPIP_TCP_CTX(sock)->RetryCount--;
    TCPIP_TCP_CTX(sock)->RetryDelay = 0xFFu; /* in-retry marker */
    if (0u != TCPIP_TCP_CTX(sock)->RetryHasData) {
      data = &TCPIP_TCP_CTX(sock)->TxBuffer[TCPIP_TCP_CTX(sock)->TxOffset];
    }
    sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, flags, TCPIP_TCP_CTX(sock)->RetrySeq,
                                            TCPIP_TCP_CTX(sock)->RetryAck, data, retryLen);
    if (E_OK == sendRet) {
      /* A successful short retry transmits the bytes that TcpIpV2_TcpFlush()
       * could not send: advance the send sequence accordingly. */
      if ((TCPIP_TCP_CTX(sock)->RetrySeq == TCPIP_TCP_CTX(sock)->TxBase + TCPIP_TCP_CTX(sock)->TxOffset) &&
          ((uint32_t)TCPIP_TCP_CTX(sock)->TxOffset + retryLen <= TCPIP_TCP_CTX(sock)->TxLen)) {
        TCPIP_TCP_CTX(sock)->TxOffset += retryLen;
        TCPIP_TCP_CTX(sock)->SndNxt = TCPIP_TCP_CTX(sock)->TxBase + TCPIP_TCP_CTX(sock)->TxOffset;
        TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
      }
    } else if ((0u == TCPIP_TCP_CTX(sock)->RetryCount) && (0u == TCPIP_TCP_CTX(sock)->RetryDelay) && (TCPIP_TCP_CTX(sock)->TxLen > 0u) &&
               (0u == TCPIP_TCP_CTX(sock)->RtoTimer)) {
      TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
    }
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
}

static void TcpIpV2_TcpRtoRetransmit(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = cfg->Sockets[sockIdx].Context;
  PduLengthType segLen;
  uint32_t flight;
  Std_ReturnType sendRet;
  boolean finClose;
  boolean finishClose = FALSE;
  boolean reportDrop = FALSE;

  SchM_Enter_TcpIp_TCPIP_DATA();
  finClose = ((TCPIP_TCP_STATE_FIN_WAIT_1 == TCPIP_TCP_CTX(sock)->TcpState) ||
              (TCPIP_TCP_STATE_LAST_ACK == TCPIP_TCP_CTX(sock)->TcpState) ||
              (TCPIP_TCP_STATE_CLOSING == TCPIP_TCP_CTX(sock)->TcpState));

  TCPIP_TCP_CTX(sock)->RtoTimer--;
  if (0u == TCPIP_TCP_CTX(sock)->RtoTimer) {
    if (TRUE == finClose) {
      /* Retransmit FIN until acknowledged, then give up to avoid leaking a
       * socket that the peer will never acknowledge. */
      TCPIP_TCP_CTX(sock)->FinRetry++;
      if (TCPIP_TCP_CTX(sock)->FinRetry > TCPIP_TCP_FIN_RETRY_MAX) {
        finishClose = TRUE;
      } else {
        sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, (uint8_t)(TCPIP_TCP_FIN | TCPIP_TCP_ACK),
                                                TCPIP_TCP_CTX(sock)->SndNxt - 1u, TCPIP_TCP_CTX(sock)->RxNextSeq, NULL, 0u);
        if (E_OK != sendRet) {
          reportDrop = TRUE;
        }
        TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
      }
    } else if (TCPIP_TCP_CTX(sock)->TxLen > 0u) {
      /* RFC 5681: halve ssthresh and restart slow start on RTO. */
      flight = TCPIP_TCP_CTX(sock)->SndNxt - TCPIP_TCP_CTX(sock)->SndUna;
      TCPIP_TCP_CTX(sock)->Ssthresh = flight / 2u;
      if (TCPIP_TCP_CTX(sock)->Ssthresh < (2u * TCPIP_TCP_DEFAULT_MSS)) {
        TCPIP_TCP_CTX(sock)->Ssthresh = 2u * TCPIP_TCP_DEFAULT_MSS;
      }
      TCPIP_TCP_CTX(sock)->Cwnd = TCPIP_TCP_DEFAULT_MSS;
      if (0u == TCPIP_TCP_CTX(sock)->SndWnd) {
        /* RFC 793: zero-window probe of one byte past the window. */
        segLen = 1u;
      } else {
        segLen = TCPIP_TCP_DEFAULT_MSS;
        if (TCPIP_TCP_CTX(sock)->TxLen < TCPIP_TCP_DEFAULT_MSS) {
          segLen = TCPIP_TCP_CTX(sock)->TxLen;
        }
        if (segLen > TCPIP_TCP_CTX(sock)->SndWnd) {
          segLen = TCPIP_TCP_CTX(sock)->SndWnd;
        }
      }
      sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, (uint8_t)(TCPIP_TCP_PSH | TCPIP_TCP_ACK),
                                              TCPIP_TCP_CTX(sock)->SndUna, TCPIP_TCP_CTX(sock)->RxNextSeq,
                                              TCPIP_TCP_CTX(sock)->TxBuffer, segLen);
      if (E_OK != sendRet) {
        /* RTO retransmit failed (Tx buffer or ARP busy): arm the next RTO
         * to retransmit the same SndUna bytes and count the drop. */
        reportDrop = TRUE;
      }
      TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
    } else {
      /* No outstanding data and no pending FIN */
    }
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
  if (TRUE == reportDrop) {
    TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
  }
  if (TRUE == finishClose) {
    TcpIpV2_TcpFinishClose(sockIdx);
  }
}

/* RFC 1122 persist timer: probe a zero window with one byte of unsent data
 * so a lost window-update segment cannot deadlock the connection. */
static void TcpIpV2_TcpZeroWndProbe(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIp_SocketContextType *sock = NULL;
  Std_ReturnType sendRet;
  boolean reportDrop = FALSE;

  if (NULL != cfg) {
    sock = cfg->Sockets[sockIdx].Context;
    SchM_Enter_TcpIp_TCPIP_DATA();
    if (TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer > 0u) {
      TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer--;
      if ((0u == TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer) &&
          (TCPIP_TCP_STATE_ESTABLISHED == TCPIP_TCP_CTX(sock)->TcpState) &&
          (0u == TCPIP_TCP_CTX(sock)->SndWnd) && (TCPIP_TCP_CTX(sock)->TxLen > TCPIP_TCP_CTX(sock)->TxOffset)) {
        sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, (uint8_t)(TCPIP_TCP_PSH | TCPIP_TCP_ACK),
                                                TCPIP_TCP_CTX(sock)->TxBase + TCPIP_TCP_CTX(sock)->TxOffset,
                                                TCPIP_TCP_CTX(sock)->RxNextSeq,
                                                &TCPIP_TCP_CTX(sock)->TxBuffer[TCPIP_TCP_CTX(sock)->TxOffset], 1u);
        if (E_OK != sendRet) {
          reportDrop = TRUE;
        }
        TCPIP_TCP_CTX(sock)->ZeroWndProbeTimer = TCPIP_TCP_ZERO_WND_PROBE_TICKS;
      }
    }
    SchM_Exit_TcpIp_TCPIP_DATA();
    if (TRUE == reportDrop) {
      TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
    }
  }
}

/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_TCPIP_00029 */
void TcpIpV2_TcpV4RxIndication(uint8_t ctrlIdx, uint32_t srcAddr, uint32_t dstAddr,
                               const uint8_t *data, uint16_t len) {
  const TcpIp_ConfigType *cfg;
  TcpIpV2_TcpHeaderType hdr;
  uint16_t listenIdx;
  uint16_t i;
  Std_ReturnType ret = E_NOT_OK;
  uint16_t sum;

  cfg = TcpIpV2_GetConfig();
  if ((NULL != cfg) && (len >= TCPIP_TCP_HEADER_LENGTH)) {
    ret = TcpIpV2_TcpParseHeader(data, len, &hdr);
  }
  if (E_OK == ret) {
    /* RFC 793: TCP checksum over pseudo-header + segment is mandatory. */
    sum = TcpIpV2_PseudoHeaderChecksum(srcAddr, dstAddr, TCPIP_IPPROTO_TCP, len);
    sum = TcpIpV2_Checksum(sum, data, len);
    if (0u != sum) {
      TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
      ret = E_NOT_OK;
    }
  }
  if (E_OK == ret) {
    listenIdx = TcpIpV2_FindListenSocket(hdr.DstPort);
    if ((TCPIP_SOCKETID_INVALID != listenIdx) && (0u != (hdr.Flags & TCPIP_TCP_SYN)) &&
        (0u == (hdr.Flags & TCPIP_TCP_ACK))) {
      /* new incoming connection: allocate free socket from pool */
      ret = TcpIpV2_TcpAcceptConnection(ctrlIdx, listenIdx, hdr.DstPort, hdr.SrcPort,
                                        srcAddr, hdr.Wnd, hdr.Seq,
                                        TcpIpV2_GetSocketCallbacks((TcpIp_SocketIdType)listenIdx));
      if (E_OK != ret) {
        TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
      }
    } else {
      i = TcpIpV2_FindTcpByIdentity(hdr.DstPort, hdr.SrcPort, srcAddr);
      if (TCPIP_SOCKETID_INVALID != i) {
        TcpIpV2_TcpProcessSegment(i, hdr.Seq, hdr.Ack, hdr.Flags, hdr.Wnd,
                                  &data[hdr.HdrLen], (uint16_t)(len - hdr.HdrLen));
      }
    }
  }
}

void TcpIpV2_TcpV4MainFunction(void) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  TcpIpV2_TcpConnCtxType *conn = NULL;
  uint16_t i;

  if (NULL != cfg) {
    TcpIpV2_TcpAgeOooSlots();
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      conn = TcpIpV2_GetTcpConnCtx(cfg->Sockets[i].Context);
      if (NULL == conn) {
        continue;
      }
      if ((TCPIP_TCP_STATE_TIME_WAIT == conn->TcpState) && (0u == conn->TimeoutTimer)) {
        TcpIpV2_TcpFinishClose(i);
      }
      if (conn->RetryCount > 0u) {
        TcpIpV2_TcpShortRetry(i);
      }
      if (conn->RtoTimer > 0u) {
        TcpIpV2_TcpRtoRetransmit(i);
      }
      TcpIpV2_TcpZeroWndProbe(i);
    }
  }
}

Std_ReturnType TcpIpV2_TcpV4Listen(TcpIp_SocketContextType *sock, uint16_t maxChannels) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIpV2_TcpListenCtxType *ctx;

  if ((TCPIP_SOCK_BOUND == sock->State) || (TCPIP_SOCK_FREE == sock->State)) {
    ctx = TcpIpV2_BindTcpListenCtx(sock, TCPIP_SID_TCP_LISTEN);
    if (NULL != ctx) {
      ctx->MaxChannels = maxChannels;
      ctx->AcceptedCount = 0u;
      sock->State = TCPIP_SOCK_LISTEN;
      ret = E_OK;
    }
  }

  return ret;
}

Std_ReturnType TcpIpV2_TcpV4Connect(TcpIp_SocketContextType *sock,
                                  const TcpIp_SockAddrType *remoteAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  Std_ReturnType sendRet;
  const TcpIp_IpV4CtrlConfigType *itf;
  TcpIpV2_TcpConnCtxType *conn = NULL;
  uint16_t sockIdx = TcpIpV2_FindSocketIdx(sock);

  itf = TcpIpV2_GetInterface(sock->CtrlIdx);
  if ((NULL != remoteAddrPtr) && (NULL != itf)) {
    if (TCPIP_SOCKETID_INVALID != sockIdx) {
      SchM_Enter_TcpIp_TCPIP_DATA();
      conn = TcpIpV2_BindTcpConnCtx(sock, TCPIP_SOCKET_TYPE_TCP_CLIENT, TCPIP_SID_TCP_CONNECT);
      if (NULL == conn) {
        ret = E_NOT_OK;
      } else {
        TCPIP_TCP_CTX(sock)->RemoteAddr = TcpIpRead32(remoteAddrPtr->Addr);
        TCPIP_TCP_CTX(sock)->RemotePort = remoteAddrPtr->Port;
        TCPIP_TCP_CTX(sock)->Cwnd = TCPIP_TCP_INITIAL_CWND;
        TCPIP_TCP_CTX(sock)->Ssthresh = 0xFFFFu;
        TCPIP_TCP_CTX(sock)->LastError = 0u;
        TCPIP_TCP_CTX(sock)->FinRetry = 0u;
        TCPIP_TCP_CTX(sock)->SndNxt = TcpIpV2_GenerateIsn(sock->LocalPort, TCPIP_TCP_CTX(sock)->RemotePort, TCPIP_TCP_CTX(sock)->RemoteAddr);
        TCPIP_TCP_CTX(sock)->SndUna = TCPIP_TCP_CTX(sock)->SndNxt;
        TCPIP_TCP_CTX(sock)->TxBase = TCPIP_TCP_CTX(sock)->SndNxt;
        TCPIP_TCP_CTX(sock)->TxLen = 0u;
        TCPIP_TCP_CTX(sock)->TxOffset = 0u;
        TCPIP_TCP_CTX(sock)->RxNextSeq = 0u;
        sock->State = TCPIP_SOCK_CONNECTING;
        TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_SYN_SENT;
        TCPIP_TCP_CTX(sock)->TimeoutTimer = TCPIP_TCP_CONNECT_TIMEOUT_MS;
        sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, TCPIP_TCP_SYN,
                                                TCPIP_TCP_CTX(sock)->SndNxt, 0u, NULL, 0u);
        TCPIP_TCP_CTX(sock)->SndNxt++;
      }
      SchM_Exit_TcpIp_TCPIP_DATA();
      if (NULL != conn) {
        if (E_OK != sendRet) {
          /* SYN send failed: TcpIpV2_TcpSendSegment arms a bounded short retry
           * for E_NOT_OK; a permanent error releases the socket and is reported
           * to the caller (@SWS_TCPIP_00022). */
          TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
          if (0u == TCPIP_TCP_CTX(sock)->RetryCount) {
            TcpIpV2_CleanupSocket(sock);
            ret = sendRet;
          } else {
            ret = E_OK;
          }
        } else {
          ret = E_OK;
        }
      }
    }
  }

  return ret;
}

Std_ReturnType TcpIpV2_TcpV4Send(TcpIp_SocketContextType *sock, const uint8_t *bufPtr,
                                 uint32_t length) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIpV2_TcpConnCtxType *conn = NULL;
  uint16_t sockIdx;

  conn = TcpIpV2_GetTcpConnCtx(sock);
  if (NULL == conn) {
    ret = TCPIP_E_NOTCONN;
  } else {
    sockIdx = TcpIpV2_FindSocketIdx(sock);
    if (0u != TCPIP_TCP_CTX(sock)->LastError) {
      ret = TCPIP_TCP_CTX(sock)->LastError;
      TCPIP_TCP_CTX(sock)->LastError = 0u;
    } else if (TCPIP_SOCK_CONNECTED != sock->State) {
      ret = TCPIP_E_NOTCONN;
    } else if ((0u == length) || (length > TCPIP_TCP_TX_BUFFER_SIZE)) {
      ret = TCPIP_E_MSGSIZE;
    } else if (TCPIP_SOCKETID_INVALID != sockIdx) {
      SchM_Enter_TcpIp_TCPIP_DATA();
      memcpy(TCPIP_TCP_CTX(sock)->TxBuffer, bufPtr, length);
      TCPIP_TCP_CTX(sock)->TxBase = TCPIP_TCP_CTX(sock)->SndNxt;
      TCPIP_TCP_CTX(sock)->TxLen = length;
      TCPIP_TCP_CTX(sock)->TxOffset = 0u;
      SchM_Exit_TcpIp_TCPIP_DATA();
      /* Accept data into TxBuffer; transient EthIf/ARP failures are retried
       * by the short-retry/RTO path, not reported as a transmit failure. */
      (void)TcpIpV2_TcpFlush(sockIdx);
      ret = E_OK;
    }
  }

  return ret;
}

/* @SWS_TCPIP_00017: graceful close walks FIN_WAIT_1/2, CLOSING, TIME_WAIT and
 * LAST_ACK; abort releases the socket immediately. */
Std_ReturnType TcpIpV2_TcpV4Close(TcpIp_SocketContextType *sock, boolean abort) {
  Std_ReturnType ret = E_OK;
  Std_ReturnType sendRet;
  uint16_t sockIdx = TcpIpV2_FindSocketIdx(sock);
  TcpIpV2_TcpConnCtxType *conn = NULL;
  boolean sendFin = FALSE;

  SchM_Enter_TcpIp_TCPIP_DATA();
  conn = TcpIpV2_GetTcpConnCtx(sock);
  if (NULL == conn) {
    TcpIpV2_CleanupSocket(sock);
  } else if (TRUE == abort) {
    TcpIpV2_CleanupSocket(sock);
  } else if (TCPIP_TCP_STATE_ESTABLISHED == TCPIP_TCP_CTX(sock)->TcpState) {
    sendFin = TRUE;
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_FIN_WAIT_1;
  } else if (TCPIP_TCP_STATE_CLOSE_WAIT == TCPIP_TCP_CTX(sock)->TcpState) {
    sendFin = TRUE;
    TCPIP_TCP_CTX(sock)->TcpState = TCPIP_TCP_STATE_LAST_ACK;
  } else {
    TcpIpV2_CleanupSocket(sock);
  }
  sendRet = E_OK;
  if (TRUE == sendFin) {
    TCPIP_TCP_CTX(sock)->FinRetry = 0u;
    if (TCPIP_SOCKETID_INVALID != sockIdx) {
      sendRet = TcpIpV2_TcpSendSegmentUnlocked(sockIdx, (uint8_t)(TCPIP_TCP_FIN | TCPIP_TCP_ACK),
                                              TCPIP_TCP_CTX(sock)->SndNxt, TCPIP_TCP_CTX(sock)->RxNextSeq, NULL, 0u);
      if (E_OK == sendRet) {
        TCPIP_TCP_CTX(sock)->SndNxt++;
        TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
      } else if (0u != TCPIP_TCP_CTX(sock)->RetryCount) {
        TCPIP_TCP_CTX(sock)->RtoTimer = TCPIP_TCP_CTX(sock)->RtoMs;
      }
    }
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
  if ((TRUE == sendFin) && (E_OK != sendRet)) {
    TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
    if (0u == TCPIP_TCP_CTX(sock)->RetryCount) {
      TcpIpV2_CleanupSocket(sock);
      ret = sendRet;
    }
  }

  return ret;
}

void TcpIpV2_TcpV4WindowUpdate(uint16_t sockIdx) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();

  if (NULL != cfg) {
    TcpIpV2_TcpSendAck(sockIdx);
  }
}

void TcpIpV2_TcpV4TxConfirmation(uint16_t sockIdx, Std_ReturnType result) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();

  if ((NULL != cfg) && (E_NOT_OK == result) && (sockIdx < cfg->NumOfSockets)) {
    TcpIpV2_TcpConnCtxType *conn = TcpIpV2_GetTcpConnCtx(cfg->Sockets[sockIdx].Context);
    if (NULL != conn) {
      SchM_Enter_TcpIp_TCPIP_DATA();
      conn->RtoTimer = 1u;
      SchM_Exit_TcpIp_TCPIP_DATA();
    }
  }
}
