/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617); RFC 826
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIpV2_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP 0
#define AS_LOG_TCPIPE 2
#define TCPIP_ARP_RETRY_MS 1000u
#define TCPIP_ARP_RETRY_MAX 3u
static const uint8_t TCPIP_BROADCAST_MAC[6] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static Std_ReturnType TcpIpV2_ArpSend(const TcpIp_IpV4CtrlConfigType *itf, uint16_t op,
                                     const uint8_t *targetMac, uint32_t targetIp,
                                     const uint8_t *dstMac);
static void TcpIpV2_ArpSendRequest(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr);
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* RFC 826: also learn the sender's IP/MAC mapping from valid IPv4 frames so a
 * reply to an incoming request does not have to wait for an ARP round trip. */
void TcpIpV2_ArpUpdateCache(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr,
                            const uint8_t *physAddr) {
  TcpIp_IpV4ContextType *ctx = itf->Context;
  uint8_t i;
  uint8_t slot = 0xFFu;
  boolean changed = FALSE;

  if (0u != ipAddr) {
    SchM_Enter_TcpIp_TCPIP_DATA();
    for (i = 0u; i < TCPIP_ARP_CACHE_SIZE; i++) {
      if (ctx->ArpCache[i].IpAddr == ipAddr) {
        slot = i;
        break;
      }
    }
    if (0xFFu == slot) {
      for (i = 0u; i < TCPIP_ARP_CACHE_SIZE; i++) {
        if (0u == ctx->ArpCache[i].IpAddr) {
          slot = i;
          break;
        }
      }
    }
    if (0xFFu == slot) {
      slot = ctx->ArpNextIdx;
    }
    if ((ctx->ArpCache[slot].IpAddr != ipAddr) ||
        (0 != memcmp(ctx->ArpCache[slot].PhysAddr, physAddr, 6u))) {
      changed = TRUE;
    }
    ctx->ArpCache[slot].IpAddr = ipAddr;
    memcpy(ctx->ArpCache[slot].PhysAddr, physAddr, 6u);
    ctx->ArpCache[slot].Age = 0u;
    ctx->ArpNextIdx = (uint8_t)((slot + 1u) % TCPIP_ARP_CACHE_SIZE);
    if (ctx->ArpPendingIp == ipAddr) {
      ctx->ArpPendingIp = 0u;
      ctx->ArpPendingSent = 0u;
      ctx->ArpPendingTimer = 0u;
      ctx->ArpPendingRetry = 0u;
    }
    SchM_Exit_TcpIp_TCPIP_DATA();
    if (TRUE == changed) {
      TcpIpV2_NotifyPhysAddrTableChg(itf->CtrlIdx, ipAddr, physAddr, TRUE);
    }
  }
}

static Std_ReturnType TcpIpV2_ArpSend(const TcpIp_IpV4CtrlConfigType *itf, uint16_t op,
                                     const uint8_t *targetMac, uint32_t targetIp,
                                     const uint8_t *dstMac) {
  uint8_t frame[TCPIP_ARP_HEADER_LENGTH];

  TcpIpWrite16(&frame[0], TCPIP_ARP_HTYPE_ETHERNET);
  TcpIpWrite16(&frame[2], TCPIP_ARP_PTYPE_IPV4);
  frame[4] = 6u;
  frame[5] = 4u;
  TcpIpWrite16(&frame[6], op);
  memcpy(&frame[8], itf->PhysAddr, 6u);
  TcpIpWrite32(&frame[14], TcpIpV2_GetLocalIpAddr(itf));
  memcpy(&frame[18], targetMac, 6u);
  TcpIpWrite32(&frame[24], targetIp);
  return TcpIpV2_SendFrame(itf->CtrlIdx, dstMac, ETH_FRAME_TYPE_ARP, frame, sizeof(frame));
}
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_TCPIP_00093 */
/* @SWS_TCPIP_00002 / @SWS_TCPIP_00072: Init must not transmit any frame.
 * The gratuitous ARP announcement is deferred to the first MainFunction(). */
void TcpIpV2_ArpInit(const TcpIp_IpV4CtrlConfigType *itf) {
  TcpIp_IpV4ContextType *ctx = itf->Context;
  uint8_t i;

  memset(ctx->ArpCache, 0, sizeof(ctx->ArpCache));
  ctx->ArpNextIdx = 0u;
  ctx->ArpPendingIp = 0u;
  ctx->ArpPendingTimer = 0u;
  ctx->ArpPendingSent = 0u;
  ctx->ArpPendingRetry = 0u;
  ctx->ArpAnnounced = 0u;
  for (i = 0u; i < TCPIP_ARP_CACHE_SIZE; i++) {
    ctx->ArpCache[i].Age = TCPIP_ARP_AGE_TIMEOUT_MS;
  }
}

void TcpIpV2_ArpMainFunction(void) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  TcpIp_IpV4ContextType *ctx = NULL;
  Std_ReturnType sendRet;
  uint8_t i;
  uint8_t j;

  if (NULL != cfg) {
    for (i = 0u; i < cfg->NumOfInterfaces; i++) {
      itf = &cfg->Interfaces[i];
      ctx = itf->Context;
      if ((0u == ctx->ArpAnnounced) && (TCPIP_STATE_ONLINE == ctx->ComMode)) {
        sendRet = TcpIpV2_ArpSend(itf, TCPIP_ARP_OP_REPLY, TCPIP_BROADCAST_MAC,
                                  TcpIpV2_GetLocalIpAddr(itf), TCPIP_BROADCAST_MAC);
        if (E_OK == sendRet) {
          ctx->ArpAnnounced = 1u;
        } else {
          /* NIC/Tx buffer may not be ready yet: retry the announcement next cycle. */
          TcpIpV2_ReportDrop(TCPIP_PROTO_ARP);
        }
      }
      if (ctx->ArpPendingTimer > 0u) {
        ctx->ArpPendingTimer--;
        if (0u == ctx->ArpPendingTimer) {
          ctx->ArpPendingSent = 0u;
          if ((0u != ctx->ArpPendingIp) && (ctx->ArpPendingRetry < TCPIP_ARP_RETRY_MAX)) {
            TcpIpV2_ArpSendRequest(itf, ctx->ArpPendingIp);
          } else {
            ctx->ArpPendingIp = 0u;
          }
        }
      }
      for (j = 0u; j < TCPIP_ARP_CACHE_SIZE; j++) {
        if (0u != ctx->ArpCache[j].IpAddr) {
          ctx->ArpCache[j].Age++;
          if (ctx->ArpCache[j].Age >= TCPIP_ARP_AGE_TIMEOUT_MS) {
            ctx->ArpCache[j].IpAddr = 0u;
            TcpIpV2_NotifyPhysAddrTableChg(itf->CtrlIdx, 0u, ctx->ArpCache[j].PhysAddr, FALSE);
          }
        }
      }
    }
  }
}

/* @SWS_TCPIP_00351 */
void TcpIpV2_ArpRxIndication(const TcpIp_IpV4CtrlConfigType *itf, const uint8_t *data, uint16_t len) {
  uint16_t op;
  uint16_t htype;
  uint16_t ptype;
  uint32_t senderIp;
  uint32_t targetIp;
  uint32_t localIp;
  Std_ReturnType ret;

  if (len >= TCPIP_ARP_HEADER_LENGTH) {
    htype = TcpIpRead16(&data[0]);
    ptype = TcpIpRead16(&data[2]);
    if ((TCPIP_ARP_HTYPE_ETHERNET == htype) && (TCPIP_ARP_PTYPE_IPV4 == ptype) &&
        (6u == data[4]) && (4u == data[5])) {
      op = TcpIpRead16(&data[6]);
      senderIp = TcpIpRead32(&data[14]);
      targetIp = TcpIpRead32(&data[24]);
      localIp = TcpIpV2_GetLocalIpAddr(itf);
      TcpIpV2_ArpUpdateCache(itf, senderIp, &data[8]);
      if ((TCPIP_ARP_OP_REQUEST == op) && (targetIp == localIp)) {
        ret = TcpIpV2_ArpSend(itf, TCPIP_ARP_OP_REPLY, &data[8], senderIp, &data[8]);
        if (E_OK != ret) {
          /* ARP reply could not be transmitted; the requester will retry. */
          TcpIpV2_ReportDrop(TCPIP_PROTO_ARP);
        }
      }
    }
  }
}

static void TcpIpV2_ArpSendRequest(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr) {
  TcpIp_IpV4ContextType *ctx = itf->Context;
  Std_ReturnType ret;

  if ((ctx->ArpPendingIp != ipAddr) || (0u == ctx->ArpPendingSent)) {
    ret = TcpIpV2_ArpSend(itf, TCPIP_ARP_OP_REQUEST, TCPIP_BROADCAST_MAC, ipAddr,
                          TCPIP_BROADCAST_MAC);
    if (E_OK == ret) {
      if (ctx->ArpPendingIp != ipAddr) {
        ctx->ArpPendingRetry = 0u;
      }
      ctx->ArpPendingIp = ipAddr;
      ctx->ArpPendingSent = 1u;
      ctx->ArpPendingTimer = TCPIP_ARP_RETRY_MS;
      ctx->ArpPendingRetry++;
    } else {
      /* ARP request not sent: do not arm the pending timer so the next
       * resolve attempt can retry immediately. */
      TcpIpV2_ReportDrop(TCPIP_PROTO_ARP);
    }
  }
}

Std_ReturnType TcpIpV2_ArpResolve(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr,
                                uint8_t *physAddr) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_IpV4ContextType *ctx = itf->Context;
  uint32_t localIp;
  uint8_t i;

  localIp = TcpIpV2_GetLocalIpAddr(itf);
  if (TCPIP_IPV4_BROADCAST == ipAddr) {
    memcpy(physAddr, TCPIP_BROADCAST_MAC, 6u);
    ret = E_OK;
  } else if (ipAddr == localIp) {
    /* Self-addressed unicast (e.g. two ECU processes sharing one IP over a
     * virtual Ethernet link) needs no ARP exchange: use our own MAC. */
    memcpy(physAddr, itf->PhysAddr, 6u);
    ret = E_OK;
  } else {
    for (i = 0u; i < TCPIP_ARP_CACHE_SIZE; i++) {
      if ((ctx->ArpCache[i].IpAddr == ipAddr) &&
          (ctx->ArpCache[i].Age < TCPIP_ARP_AGE_TIMEOUT_MS)) {
        memcpy(physAddr, ctx->ArpCache[i].PhysAddr, 6u);
        ctx->ArpCache[i].Age = 0u;
        ret = E_OK;
        break;
      }
    }
    if (E_NOT_OK == ret) {
      TcpIpV2_ArpSendRequest(itf, ipAddr);
    }
  }

  return ret;
}
