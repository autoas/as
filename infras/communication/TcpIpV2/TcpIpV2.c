/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617)
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIp.h"
#include "TcpIpV2_Priv.h"
#if defined(USE_COMM) && defined(TCPIPV2_COMMM_USER_HANDLE)
#include "ComM.h"
#endif
#include <string.h>
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP 0
#define AS_LOG_TCPIPI 1
#define AS_LOG_TCPIPE 2

#define TCPIP_SID_GET_VERSION_INFO 0x02u
#define TCPIP_SID_REQUEST_COM_MODE 0x09u
#define TCPIP_SID_REQUEST_IP_ADDR_ASSIGNMENT 0x0Au
#define TCPIP_SID_RELEASE_IP_ADDR_ASSIGNMENT 0x0Bu
#define TCPIP_SID_ICMP_TRANSMIT 0x0Cu
#define TCPIP_SID_DHCP_READ_OPTION 0x0Du
#define TCPIP_SID_DHCP_WRITE_OPTION 0x0Eu
#define TCPIP_SID_GET_IP_ADDR 0x10u
#define TCPIP_SID_GET_PHYS_ADDR 0x11u
#define TCPIP_SID_GET_REMOTE_PHYS_ADDR 0x16u
#define TCPIP_SID_GET_CTRL_IDX 0x17u
#define TCPIP_SID_ICMPV6_TRANSMIT 0x18u
#define TCPIP_SID_DHCPV6_READ_OPTION 0x19u
#define TCPIP_SID_DHCPV6_WRITE_OPTION 0x1Au
#define TCPIP_SID_RESET_IP_ASSIGNMENT 0x1Bu
#define TCPIP_SID_GET_NDP_CACHE_ENTRIES 0x1Cu
#define TCPIP_SID_GET_ARP_CACHE_ENTRIES 0x1Du
#define TCPIP_SID_GET_AND_RESET_MEASUREMENT_DATA 0x45u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static uint16_t TcpIpV2_FindSocket(uint8_t owner);
static const TcpIp_UpperCallbacksType *TcpIpV2_GetCallbacks(void);
static void TcpIpV2_MulticastMac(uint32_t ipAddr, uint8_t *mac);
static TcpIpV2_UdpCtxType *TcpIpV2_FindFreeUdpCtx(void);
static TcpIpV2_TcpListenCtxType *TcpIpV2_FindFreeTcpListenCtx(void);
static TcpIpV2_TcpConnCtxType *TcpIpV2_FindFreeTcpConnCtx(void);
/* ================================ [ DATAS     ] ============================================== */
static const TcpIp_ConfigType *tcpIpConfig = NULL;
static uint32_t tcpIpMeasDropTcp;
static uint32_t tcpIpMeasDropUdp;
static uint32_t tcpIpMeasDropIpv4;
/* ================================ [ LOCALS    ] ============================================== */
static boolean TcpIpV2_IsPortUsed(uint16_t selfSocketId, TcpIp_ProtocolType protocol, uint16_t port) {
  uint16_t i;
  boolean used = FALSE;

  for (i = 0u; i < tcpIpConfig->NumOfSockets; i++) {
    if ((i != selfSocketId) && (TCPIP_SOCK_FREE != tcpIpConfig->Sockets[i].Context->State) &&
        (protocol == tcpIpConfig->Sockets[i].Context->Protocol) &&
        (port == tcpIpConfig->Sockets[i].Context->LocalPort)) {
      used = TRUE;
      break;
    }
  }

  return used;
}

static void TcpIpV2_CloseCtrlSockets(const TcpIp_IpV4CtrlConfigType *itf) {
  uint16_t i;
  Std_ReturnType ret;

  for (i = 0u; i < tcpIpConfig->NumOfSockets; i++) {
    TcpIp_SocketContextType *sock = tcpIpConfig->Sockets[i].Context;
    if ((TCPIP_SOCK_FREE != sock->State) && (sock->CtrlIdx == itf->CtrlIdx)) {
      if ((TCPIP_SOCKET_TYPE_TCP_ACCEPTED == sock->Type) ||
          (TCPIP_SOCKET_TYPE_TCP_CLIENT == sock->Type)) {
        ret = TcpIpV2_TcpV4Close(sock, TRUE);
        if (E_OK != ret) {
          /* Abortive close failure: TcpIpV2_CleanupSocket() below releases the
           * socket unconditionally, so no further recovery is possible. */
          TcpIpV2_ReportDrop(TCPIP_IPPROTO_TCP);
        }
      }
      TcpIpV2_CleanupSocket(sock);
    }
  }
}

static uint32_t TcpIpV2_ResolveAssignedIp(const TcpIp_IpV4CtrlConfigType *itf,
                                          TcpIp_LocalAddrIdType LocalAddrId,
                                          TcpIp_IpAddrAssignmentType Type,
                                          const TcpIp_SockAddrType *LocalIpAddrPtr) {
  uint32_t ipAddr;

  if ((TCPIP_IPADDR_ASSIGNMENT_STATIC == Type) && (NULL != LocalIpAddrPtr)) {
    ipAddr = TcpIpRead32(LocalIpAddrPtr->Addr);
  } else if (TCPIP_IPADDR_ASSIGNMENT_LINKLOCAL_DOIP == Type) {
    ipAddr = TCPIP_IPV4_ADDR(169, 254, 1, 0) | (LocalAddrId & 0xFFu);
  } else {
    ipAddr = itf->IpAddr;
  }

  return ipAddr;
}

static Std_ReturnType TcpIpV2_JoinMulticastGroup(const TcpIp_IpV4CtrlConfigType *itf,
                                                 uint32_t ipAddr) {
  Std_ReturnType ret = E_NOT_OK;
  uint8_t mac[ETH_MAC_ADDR_LENGTH];
  uint8_t freeIdx = TCPIP_MULTICAST_GROUP_SIZE;
  uint8_t i;

  for (i = 0u; i < TCPIP_MULTICAST_GROUP_SIZE; i++) {
    if (itf->Context->MulticastGroups[i] == ipAddr) {
      freeIdx = i;
      break;
    }
    if ((0u == itf->Context->MulticastGroups[i]) && (TCPIP_MULTICAST_GROUP_SIZE == freeIdx)) {
      freeIdx = i;
    }
  }
  if (TCPIP_MULTICAST_GROUP_SIZE > freeIdx) {
    TcpIpV2_MulticastMac(ipAddr, mac);
    ret = EthIf_UpdatePhysAddrFilter(itf->CtrlIdx, mac, ETH_ADD_TO_FILTER);
    if (E_OK == ret) {
      itf->Context->MulticastGroups[freeIdx] = ipAddr;
      ret = E_OK;
    }
  }

  return ret;
}

static uint32_t TcpIpV2_ReadAndResetMeas(TcpIp_MeasurementIdxType MeasurementIdx,
                                         boolean MeasurementResetNeeded, Std_ReturnType *retPtr) {
  uint32_t data = 0u;

  if (TCPIP_MEAS_ALL == MeasurementIdx) {
    data = tcpIpMeasDropTcp + tcpIpMeasDropUdp + tcpIpMeasDropIpv4;
    if (TRUE == MeasurementResetNeeded) {
      tcpIpMeasDropTcp = 0u;
      tcpIpMeasDropUdp = 0u;
      tcpIpMeasDropIpv4 = 0u;
    }
    *retPtr = E_OK;
  } else {
    uint32_t *counter = NULL;
    if (TCPIP_MEAS_DROP_TCP == MeasurementIdx) {
      counter = &tcpIpMeasDropTcp;
    } else if (TCPIP_MEAS_DROP_UDP == MeasurementIdx) {
      counter = &tcpIpMeasDropUdp;
    } else if (TCPIP_MEAS_DROP_IPV4 == MeasurementIdx) {
      counter = &tcpIpMeasDropIpv4;
    }
    if (NULL != counter) {
      data = *counter;
      if (TRUE == MeasurementResetNeeded) {
        *counter = 0u;
      }
      *retPtr = E_OK;
    } else {
      /* @SWS_TcpIp_00291: unsupported measurement index */
      *retPtr = E_NOT_OK;
    }
  }

  return data;
}

/* @SWS_TcpIp_00124/00125, @SWS_SoAd_00543/00556: pull the PDU into TxBuffer
 * synchronously in the context of TcpIp_TcpTransmit(). Only bytes already
 * acknowledged may be overwritten, so TxLen must be zero here. */
static Std_ReturnType TcpIpV2_TcpPullAndSend(TcpIp_SocketIdType SocketId,
                                             TcpIp_SocketContextType *sock,
                                             uint32_t AvailableLength, boolean ForceRetrieve) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetSocketCallbacks(SocketId);
  TcpIpV2_TcpConnCtxType *conn = TcpIpV2_GetTcpConnCtx(sock);
  PduLengthType bufLen = AvailableLength;
  PduLengthType copyLen = 0u;
  BufReq_ReturnType bufRet = BUFREQ_E_NOT_OK;
  Std_ReturnType ret = E_NOT_OK;

  if ((NULL != conn) && (0u == conn->TxLen)) {
    if ((TRUE == ForceRetrieve) && (bufLen > TCPIP_TCP_TX_BUFFER_SIZE)) {
      bufRet = BUFREQ_E_NOT_OK;
    } else {
      if (bufLen > TCPIP_TCP_TX_BUFFER_SIZE) {
        bufLen = TCPIP_TCP_TX_BUFFER_SIZE;
      }
      if ((NULL != callbacks) && (NULL != callbacks->CopyTxData) && (bufLen > 0u)) {
        copyLen = bufLen;
        bufRet = callbacks->CopyTxData(SocketId, conn->TxBuffer, &copyLen);
        if ((BUFREQ_OK == bufRet) && (copyLen <= bufLen)) {
          bufLen = copyLen;
        } else {
          bufRet = BUFREQ_E_NOT_OK;
        }
      }
      if ((BUFREQ_OK == bufRet) && (bufLen > 0u)) {
        SchM_Enter_TcpIp_TCPIP_DATA();
        conn->TxBase = conn->SndNxt;
        conn->TxLen = bufLen;
        conn->TxOffset = 0u;
        SchM_Exit_TcpIp_TCPIP_DATA();
        (void)TcpIpV2_TcpFlush((uint8_t)SocketId);
        /* The chunk is accepted into TxBuffer; a transient EthIf/ARP failure
         * is retried via TcpIpV2_TcpUpdateRetry / RTO, not reported as an
         * upper-layer transmit failure. */
        ret = E_OK;
      } else if (FALSE == ForceRetrieve) {
        ret = E_OK;
      }
    }
  }

  return ret;
}

static uint16_t TcpIpV2_FindSocket(uint8_t owner) {
  uint16_t i;
  uint16_t found = TCPIP_SOCKETID_INVALID;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_SOCKET, TCPIP_E_UNINIT,
               return TCPIP_SOCKETID_INVALID);

  for (i = 0u; i < tcpIpConfig->NumOfSockets; i++) {
    if ((TCPIP_SOCK_FREE == tcpIpConfig->Sockets[i].Context->State) &&
        (owner == tcpIpConfig->Sockets[i].Owner)) {
      found = i;
      break;
    }
  }

  return found;
}

const TcpIp_ConfigType *TcpIpV2_GetConfig(void) {
  return tcpIpConfig;
}

static const TcpIp_UpperCallbacksType *TcpIpV2_GetCallbacks(void) {
  const TcpIp_UpperCallbacksType *callbacks = NULL;

  if ((NULL != tcpIpConfig) && (0u < tcpIpConfig->NumOfOwners)) {
    callbacks = &tcpIpConfig->Callbacks[0];
  }

  return callbacks;
}

const TcpIp_UpperCallbacksType *TcpIpV2_GetSocketCallbacks(TcpIp_SocketIdType socketId) {
  const TcpIp_UpperCallbacksType *callbacks = NULL;

  if ((NULL != tcpIpConfig) && (socketId < tcpIpConfig->NumOfSockets)) {
    uint8_t owner = tcpIpConfig->Sockets[socketId].Owner;
    if (owner < tcpIpConfig->NumOfOwners) {
      callbacks = &tcpIpConfig->Callbacks[owner];
    }
  }

  return callbacks;
}

static TcpIpV2_UdpCtxType *TcpIpV2_FindFreeUdpCtx(void) {
  TcpIpV2_UdpCtxType *ctx = NULL;
  uint8_t i;

  if (NULL != tcpIpConfig) {
    for (i = 0u; i < tcpIpConfig->NumOfUdpCtx; i++) {
      if (0u == tcpIpConfig->UdpPool[i].InUse) {
        ctx = &tcpIpConfig->UdpPool[i];
        break;
      }
    }
  }

  return ctx;
}

static TcpIpV2_TcpListenCtxType *TcpIpV2_FindFreeTcpListenCtx(void) {
  TcpIpV2_TcpListenCtxType *ctx = NULL;
  uint8_t i;

  if (NULL != tcpIpConfig) {
    for (i = 0u; i < tcpIpConfig->NumOfTcpListenCtx; i++) {
      if (0u == tcpIpConfig->TcpListenPool[i].InUse) {
        ctx = &tcpIpConfig->TcpListenPool[i];
        break;
      }
    }
  }

  return ctx;
}

static TcpIpV2_TcpConnCtxType *TcpIpV2_FindFreeTcpConnCtx(void) {
  TcpIpV2_TcpConnCtxType *ctx = NULL;
  uint8_t i;

  if (NULL != tcpIpConfig) {
    for (i = 0u; i < tcpIpConfig->NumOfTcpConnCtx; i++) {
      if (0u == tcpIpConfig->TcpConnPool[i].InUse) {
        ctx = &tcpIpConfig->TcpConnPool[i];
        break;
      }
    }
  }

  return ctx;
}

static void TcpIpV2_ReportPoolExhausted(uint8_t apiId, const char *poolName) {
  DET_REPORT_RUNTIME_ERROR(apiId, TCPIP_E_NOBUFS);
  ASLOG(TCPIPE, ("TcpIpV2: %s pool exhausted, out of resource\n", poolName));
}

void TcpIpV2_ReleasePrivateCtx(TcpIp_SocketContextType *sock) {
  if (NULL != sock->Private) {
    if ((TCPIP_SOCKET_TYPE_UDP_UNICAST == sock->Type) ||
        (TCPIP_SOCKET_TYPE_UDP_MULTICAST == sock->Type)) {
      ((TcpIpV2_UdpCtxType *)sock->Private)->InUse = 0u;
    } else if (TCPIP_SOCKET_TYPE_TCP_LISTEN == sock->Type) {
      ((TcpIpV2_TcpListenCtxType *)sock->Private)->InUse = 0u;
    } else if ((TCPIP_SOCKET_TYPE_TCP_ACCEPTED == sock->Type) ||
               (TCPIP_SOCKET_TYPE_TCP_CLIENT == sock->Type)) {
      ((TcpIpV2_TcpConnCtxType *)sock->Private)->InUse = 0u;
    }
    sock->Private = NULL;
  }
  sock->Type = TCPIP_SOCKET_TYPE_NONE;
}

TcpIpV2_UdpCtxType *TcpIpV2_BindUdpCtx(TcpIp_SocketContextType *sock, uint8_t apiId) {
  TcpIpV2_UdpCtxType *ctx = (TcpIpV2_UdpCtxType *)sock->Private;

  if (NULL == ctx) {
    ctx = TcpIpV2_FindFreeUdpCtx();
    if (NULL == ctx) {
      TcpIpV2_ReportPoolExhausted(apiId, "UDP");
    } else {
      memset(ctx, 0, sizeof(*ctx));
      ctx->InUse = 1u;
      sock->Private = ctx;
    }
  }
  if (NULL != ctx) {
    sock->Type = TCPIP_SOCKET_TYPE_UDP_UNICAST;
    sock->Protocol = TCPIP_IPPROTO_UDP;
  }

  return ctx;
}

TcpIpV2_TcpListenCtxType *TcpIpV2_BindTcpListenCtx(TcpIp_SocketContextType *sock, uint8_t apiId) {
  TcpIpV2_TcpListenCtxType *ctx;

  if (TCPIP_SOCKET_TYPE_TCP_LISTEN != sock->Type) {
    TcpIpV2_ReleasePrivateCtx(sock);
    ctx = TcpIpV2_FindFreeTcpListenCtx();
    if (NULL == ctx) {
      TcpIpV2_ReportPoolExhausted(apiId, "TCP listen");
    } else {
      memset(ctx, 0, sizeof(*ctx));
      ctx->InUse = 1u;
      sock->Private = ctx;
      sock->Type = TCPIP_SOCKET_TYPE_TCP_LISTEN;
    }
  } else {
    ctx = (TcpIpV2_TcpListenCtxType *)sock->Private;
  }
  sock->Protocol = TCPIP_IPPROTO_TCP;

  return ctx;
}

TcpIpV2_TcpConnCtxType *TcpIpV2_BindTcpConnCtx(TcpIp_SocketContextType *sock,
                                                TcpIp_SocketTypeType type, uint8_t apiId) {
  TcpIpV2_TcpConnCtxType *ctx;

  if ((sock->Type != type) || (NULL == sock->Private)) {
    TcpIpV2_ReleasePrivateCtx(sock);
    ctx = TcpIpV2_FindFreeTcpConnCtx();
    if (NULL == ctx) {
      TcpIpV2_ReportPoolExhausted(apiId, "TCP connection");
    } else {
      /* Reset only the scalar prefix; bulk Tx/Rx buffers are overwritten on use. */
      memset(ctx, 0, offsetof(TcpIpV2_TcpConnCtxType, TxBuffer));
      ctx->InUse = 1u;
      ctx->ListenSocket = TCPIP_SOCKETID_INVALID;
      ctx->RtoMs = TCPIP_TCP_RTO_MS;
      ctx->RxWnd = TCPIP_TCP_RX_WINDOW;
      ctx->Cwnd = TCPIP_TCP_INITIAL_CWND;
      ctx->Ssthresh = 0xFFFFu;
      sock->Private = ctx;
      sock->Type = type;
    }
  } else {
    ctx = (TcpIpV2_TcpConnCtxType *)sock->Private;
  }
  sock->Protocol = TCPIP_IPPROTO_TCP;

  return ctx;
}

TcpIpV2_TcpConnCtxType *TcpIpV2_GetTcpConnCtx(const TcpIp_SocketContextType *sock) {
  TcpIpV2_TcpConnCtxType *ctx = NULL;

  if ((NULL != sock) && ((TCPIP_SOCKET_TYPE_TCP_ACCEPTED == sock->Type) ||
                         (TCPIP_SOCKET_TYPE_TCP_CLIENT == sock->Type))) {
    ctx = (TcpIpV2_TcpConnCtxType *)sock->Private;
  }

  return ctx;
}

TcpIpV2_TcpListenCtxType *TcpIpV2_GetTcpListenCtx(const TcpIp_SocketContextType *sock) {
  TcpIpV2_TcpListenCtxType *ctx = NULL;

  if ((NULL != sock) && (TCPIP_SOCKET_TYPE_TCP_LISTEN == sock->Type)) {
    ctx = (TcpIpV2_TcpListenCtxType *)sock->Private;
  }

  return ctx;
}

void TcpIpV2_CleanupSocket(TcpIp_SocketContextType *sock) {
  TcpIpV2_ReleasePrivateCtx(sock);
  sock->State = TCPIP_SOCK_FREE;
  sock->Protocol = 0u;
  sock->LocalPort = 0u;
  sock->CtrlIdx = 0u;
}

static void TcpIpV2_MulticastMac(uint32_t ipAddr, uint8_t *mac) {
  mac[0] = 0x01u;
  mac[1] = 0x00u;
  mac[2] = 0x5Eu;
  mac[3] = (uint8_t)((ipAddr >> 16) & 0x7Fu);
  mac[4] = (uint8_t)((ipAddr >> 8) & 0xFFu);
  mac[5] = (uint8_t)(ipAddr & 0xFFu);
}

boolean TcpIpV2_IsMulticastGroup(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr) {
  uint8_t i;
  boolean found = FALSE;

  if (NULL != itf) {
    for (i = 0u; i < TCPIP_MULTICAST_GROUP_SIZE; i++) {
      if (itf->Context->MulticastGroups[i] == ipAddr) {
        found = TRUE;
        break;
      }
    }
  }

  return found;
}

uint16_t TcpIpV2_Sum(uint16_t initialSum, const uint8_t *data, PduLengthType length) {
  uint32_t sum = initialSum;
  PduLengthType i;

  for (i = 0u; (i + 1u) < length; i += 2u) {
    sum += ((uint32_t)data[i] << 8) | (uint32_t)data[i + 1u];
  }
  if (i < length) {
    sum += ((uint32_t)data[i] << 8);
  }
  while (0u != (sum >> 16)) {
    sum = (sum & 0xFFFFu) + (sum >> 16);
  }

  return (uint16_t)sum;
}

uint16_t TcpIpV2_Checksum(uint16_t initialSum, const uint8_t *data, PduLengthType length) {
  return (uint16_t)(~TcpIpV2_Sum(initialSum, data, length));
}

uint16_t TcpIpV2_PseudoHeaderChecksum(uint32_t srcAddr, uint32_t dstAddr, TcpIp_ProtocolType protocol,
                                    PduLengthType length) {
  uint8_t pseudo[12];

  TcpIpWrite32(&pseudo[0], srcAddr);
  TcpIpWrite32(&pseudo[4], dstAddr);
  pseudo[8] = 0u;
  pseudo[9] = protocol;
  /* RFC 793/768 pseudo-header length is a 16-bit field; callers are MTU-bounded. */
  TcpIpWrite16(&pseudo[10], (uint16_t)length);

  return TcpIpV2_Sum(0u, pseudo, sizeof(pseudo));
}

/* @SWS_TCPIP_00037: runtime IPv4 address assigned by RequestIpAddrAssignment
 * overrides the compiled configuration for all protocol handlers. */
uint32_t TcpIpV2_GetLocalIpAddr(const TcpIp_IpV4CtrlConfigType *itf) {
  uint32_t ipAddr;

  if ((NULL != itf) && (0u != itf->Context->IpAssigned)) {
    ipAddr = itf->Context->AssignedIpAddr;
  } else if (NULL != itf) {
    ipAddr = itf->IpAddr;
  } else {
    ipAddr = 0u;
  }

  return ipAddr;
}

void TcpIpV2_NotifyPhysAddrTableChg(uint8_t ctrlIdx, uint32_t ipAddr, const uint8_t *physAddr,
                                    boolean added) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetCallbacks();
  TcpIp_SockAddrType addr;

  if ((NULL != callbacks) && (NULL != callbacks->PhysAddrTableChg)) {
    addr.Domain = TCPIP_AF_INET;
    TcpIpWrite32(addr.Addr, ipAddr);
    callbacks->PhysAddrTableChg(ctrlIdx, &addr, physAddr, added);
  }
}

const TcpIp_IpV4CtrlConfigType *TcpIpV2_GetInterface(uint8_t ctrlIdx) {
  uint8_t i;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;

  if (NULL != tcpIpConfig) {
    for (i = 0u; i < tcpIpConfig->NumOfInterfaces; i++) {
      if (tcpIpConfig->Interfaces[i].CtrlIdx == ctrlIdx) {
        itf = &tcpIpConfig->Interfaces[i];
        break;
      }
    }
  }

  return itf;
}

static const TcpIp_IpV4CtrlConfigType *TcpIpV2_FindLocalAddr(TcpIp_LocalAddrIdType localAddrId) {
  uint8_t i;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;

  if (NULL != tcpIpConfig) {
    if (TCPIP_LOCALADDRID_ANY == localAddrId) {
      itf = &tcpIpConfig->Interfaces[0];
    }
    for (i = 0u; (NULL == itf) && (i < tcpIpConfig->NumOfInterfaces); i++) {
      if (tcpIpConfig->Interfaces[i].LocalAddrId == localAddrId) {
        itf = &tcpIpConfig->Interfaces[i];
        break;
      }
    }
  }

  return itf;
}

Std_ReturnType TcpIpV2_SendFrame(uint8_t ctrlIdx, const uint8_t *dstMac, Eth_FrameType frameType,
                               const uint8_t *payload, PduLengthType len) {
  Std_ReturnType ret = E_NOT_OK;
  BufReq_ReturnType bufReq = BUFREQ_E_NOT_OK;
  Eth_BufIdxType bufIdx = 0u;
  uint8_t *bufPtr = NULL;
  uint16_t bufLen;
  const TcpIp_IpV4CtrlConfigType *itf = TcpIpV2_GetInterface(ctrlIdx);

  /* EthIf length is uint16; reject anything wider instead of truncating. */
  if (len > 0xFFFFu) {
    ret = TCPIP_E_MSGSIZE;
  } else if ((NULL != itf) && (TCPIP_STATE_ONLINE == itf->Context->ComMode)) {
    /* @SWS_TcpIp_00072, @SWS_TcpIp_00074: no transmit in OFFLINE or ONHOLD */
    bufLen = (uint16_t)len;
    bufReq = EthIf_ProvideTxBuffer(ctrlIdx, frameType, 0u, &bufIdx, &bufPtr, &bufLen);
    if (BUFREQ_OK == bufReq) {
      memcpy(bufPtr, payload, len);
      /* @SWS_TcpIp_00131: TcpIp always calls EthIf_Transmit with TxConfirmation FALSE. */
      ret = EthIf_Transmit(ctrlIdx, bufIdx, frameType, FALSE, bufLen, dstMac);
    }
  }

  return ret;
}

Std_ReturnType TcpIpV2_AcquireIpv4TxBuf(uint8_t ctrlIdx, uint32_t dstAddr, PduLengthType ipTotalLen,
                                        uint8_t *dstMac, const TcpIp_IpV4CtrlConfigType **itfPtr,
                                        TcpIpV2_TxBufType *txBuf) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = TcpIpV2_GetInterface(ctrlIdx);
  BufReq_ReturnType bufReq = BUFREQ_E_NOT_OK;
  Std_ReturnType arpRet;
  uint16_t bufLen;
  boolean multicast;

  if (NULL == itf) {
    ret = E_NOT_OK;
  } else if ((ipTotalLen > 0xFFFFu) || (ipTotalLen > itf->Mtu)) {
    ret = TCPIP_E_MSGSIZE;
  } else if (TCPIP_STATE_ONLINE != itf->Context->ComMode) {
    /* @SWS_TcpIp_00072, @SWS_TcpIp_00074 */
    ret = E_NOT_OK;
  } else {
    multicast = TCPIP_IPV4_IS_MULTICAST(dstAddr);
    if (TRUE == multicast) {
      TcpIpV2_MulticastMac(dstAddr, dstMac);
      ret = E_OK;
    } else {
      arpRet = TcpIpV2_ArpResolve(itf, dstAddr, dstMac);
      ret = arpRet;
    }
    if (E_OK == ret) {
      bufLen = (uint16_t)ipTotalLen;
      bufReq = EthIf_ProvideTxBuffer(ctrlIdx, ETH_FRAME_TYPE_IPV4, 0u, &txBuf->BufIdx,
                                     &txBuf->BufPtr, &bufLen);
      if (BUFREQ_OK == bufReq) {
        if ((PduLengthType)bufLen >= ipTotalLen) {
          txBuf->Capacity = bufLen;
          txBuf->Ttl = 64u; /* RFC 791 default TTL */
          *itfPtr = itf;
          ret = E_OK;
        } else {
          ret = E_NOT_OK;
        }
      } else if (BUFREQ_E_OVFL == bufReq) {
        ret = TCPIP_E_MSGSIZE;
      } else {
        ret = E_NOT_OK;
      }
    }
  }

  return ret;
}

Std_ReturnType TcpIpV2_CommitIpv4TxBuf(uint8_t ctrlIdx, const uint8_t *dstMac,
                                       const TcpIp_IpV4CtrlConfigType *itf,
                                       TcpIp_ProtocolType protocol, uint32_t dstAddr,
                                       TcpIpV2_TxBufType *txBuf, PduLengthType ipTotalLen) {
  uint8_t *ipHeader = txBuf->BufPtr;
  uint16_t checksum;

  memset(ipHeader, 0, TCPIP_IPV4_HEADER_LENGTH);
  ipHeader[0] = 0x45u; /* IPv4, IHL = 5 */
  ipHeader[1] = 0x00u; /* DSCP/ECN */
  /* RFC 791 total length and EthIf_Transmit are uint16; Acquire already bounded it. */
  TcpIpWrite16(&ipHeader[2], (uint16_t)ipTotalLen);
  TcpIpWrite16(&ipHeader[4], 0x0001u); /* identification */
  TcpIpWrite16(&ipHeader[6], 0x0000u); /* flags / fragment offset */
  ipHeader[8] = txBuf->Ttl;            /* TTL */
  ipHeader[9] = protocol;
  TcpIpWrite16(&ipHeader[10], 0u);
  TcpIpWrite32(&ipHeader[12], TcpIpV2_GetLocalIpAddr(itf));
  TcpIpWrite32(&ipHeader[16], dstAddr);
  checksum = TcpIpV2_Checksum(0u, ipHeader, TCPIP_IPV4_HEADER_LENGTH);
  TcpIpWrite16(&ipHeader[10], checksum);

  /* @SWS_TcpIp_00131: hardware TxConfirmation is not used by TcpIp. */
  return EthIf_Transmit(ctrlIdx, txBuf->BufIdx, ETH_FRAME_TYPE_IPV4, FALSE, (uint16_t)ipTotalLen, dstMac);
}

Std_ReturnType TcpIpV2_Ipv4SendEx(uint8_t ctrlIdx, TcpIp_ProtocolType protocol, uint32_t dstAddr,
                                  const uint8_t *payload, PduLengthType len, uint8_t ttl) {
  Std_ReturnType ret = E_NOT_OK;
  uint8_t dstMac[6];
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  TcpIpV2_TxBufType txBuf;
  PduLengthType totalLen;

  if (len > (65535u - TCPIP_IPV4_HEADER_LENGTH)) {
    ret = TCPIP_E_MSGSIZE;
  } else {
    totalLen = TCPIP_IPV4_HEADER_LENGTH + len;
    ret = TcpIpV2_AcquireIpv4TxBuf(ctrlIdx, dstAddr, totalLen, dstMac, &itf, &txBuf);
    if (E_OK == ret) {
      txBuf.Ttl = ttl;
      memcpy(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH], payload, len);
      ret = TcpIpV2_CommitIpv4TxBuf(ctrlIdx, dstMac, itf, protocol, dstAddr, &txBuf, totalLen);
    }
  }

  return ret;
}

Std_ReturnType TcpIpV2_Ipv4Send(uint8_t ctrlIdx, TcpIp_ProtocolType protocol, uint32_t dstAddr,
                                const uint8_t *payload, PduLengthType len) {
  return TcpIpV2_Ipv4SendEx(ctrlIdx, protocol, dstAddr, payload, len, 64u);
}

void TcpIpV2_ReportDrop(TcpIp_ProtocolType protocol) {
  if (TCPIP_IPPROTO_TCP == protocol) {
    tcpIpMeasDropTcp++;
  } else if (TCPIP_IPPROTO_UDP == protocol) {
    tcpIpMeasDropUdp++;
  } else {
    tcpIpMeasDropIpv4++;
  }
}

void TcpIpV2_ReportEvent(TcpIp_SocketIdType socketId, TcpIp_EventType event) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetSocketCallbacks(socketId);

  if ((NULL != callbacks) && (NULL != callbacks->TcpIpEvent)) {
    callbacks->TcpIpEvent(socketId, event);
  }
}

/* @SWS_TCPIP_00225: called only from TcpIpV2_TcpShiftTxBuffer() when all TCP
 * data in the socket Tx buffer has been acknowledged by the peer. */
void TcpIpV2_ReportTxConfirmation(TcpIp_SocketIdType socketId, uint16_t length) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetSocketCallbacks(socketId);

  if ((0u < length) && (NULL != callbacks) && (NULL != callbacks->TxConfirmation)) {
    callbacks->TxConfirmation(socketId, length);
  }
}

static void TcpIpV2_NotifyIpAddrState(TcpIp_LocalAddrIdType localAddrId,
                                    TcpIp_IpAddrStateType state) {
  const TcpIp_UpperCallbacksType *callbacks = TcpIpV2_GetCallbacks();

  if ((NULL != callbacks) && (NULL != callbacks->LocalIpAddrAssignmentChg)) {
    callbacks->LocalIpAddrAssignmentChg(localAddrId, state);
  }
}
/* @SWS_TCPIP_00002 / SWS_TCPIP_00036: initial ComMode comes from ComM when
 * the Ethernet network handle is configured; otherwise the static ECU starts
 * ONLINE so that existing simulator/unit-test setups work uninterrupted. */
static uint8_t TcpIpV2_InitialComMode(void) {
  uint8_t mode = TCPIP_STATE_ONLINE;

#if defined(USE_COMM) && defined(TCPIPV2_COMMM_USER_HANDLE)
  {
    ComM_ModeType comMode = COMM_NO_COMMUNICATION;
    Std_ReturnType comRet = ComM_GetCurrentComMode(TCPIPV2_COMMM_USER_HANDLE, &comMode);
    if ((E_OK == comRet) && (COMM_FULL_COMMUNICATION == comMode)) {
      mode = TCPIP_STATE_ONLINE;
    } else {
      mode = TCPIP_STATE_OFFLINE;
    }
  }
#endif

  return mode;
}

/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_TCPIP_00002 */
void TcpIpV2_Init(const TcpIp_ConfigType *ConfigPtr) {
  uint16_t i;
  uint8_t j;

  DET_VALIDATE(NULL != ConfigPtr, TCPIP_SID_INIT, TCPIP_E_PARAM_POINTER, return);

  tcpIpConfig = ConfigPtr;
  tcpIpMeasDropTcp = 0u;
  tcpIpMeasDropUdp = 0u;
  tcpIpMeasDropIpv4 = 0u;
  for (i = 0u; i < ConfigPtr->NumOfSockets; i++) {
    TcpIpV2_CleanupSocket(ConfigPtr->Sockets[i].Context);
  }
  for (i = 0u; i < ConfigPtr->NumOfUdpCtx; i++) {
    ConfigPtr->UdpPool[i].InUse = 0u;
  }
  for (i = 0u; i < ConfigPtr->NumOfTcpListenCtx; i++) {
    ConfigPtr->TcpListenPool[i].InUse = 0u;
  }
  for (i = 0u; i < ConfigPtr->NumOfTcpConnCtx; i++) {
    ConfigPtr->TcpConnPool[i].InUse = 0u;
  }
  for (j = 0u; j < ConfigPtr->NumOfOooSlots; j++) {
    ConfigPtr->OooPool[j].Owner = TCPIP_SOCKETID_INVALID;
    ConfigPtr->OooPool[j].Len = 0u;
  }
  TcpIpV2_TcpV4IsnInit();
  for (j = 0u; j < ConfigPtr->NumOfInterfaces; j++) {
    TcpIpV2_ArpInit(&ConfigPtr->Interfaces[j]);
    for (uint8_t k = 0u; k < TCPIP_MULTICAST_GROUP_SIZE; k++) {
      ConfigPtr->Interfaces[j].Context->MulticastGroups[k] = 0u;
    }
    ConfigPtr->Interfaces[j].Context->ComMode = TcpIpV2_InitialComMode();
    ConfigPtr->Interfaces[j].Context->IpAssigned = 0u;
    ConfigPtr->Interfaces[j].Context->AssignedIpAddr = 0u;
    ConfigPtr->Interfaces[j].Context->AssignedNetmask = 0u;
    ConfigPtr->Interfaces[j].Context->AssignedRouter = 0u;
  }
}

/* @SWS_TCPIP_00004 */
void TcpIpV2_GetVersionInfo(Std_VersionInfoType *versioninfo) {
  DET_VALIDATE(NULL != versioninfo, TCPIP_SID_GET_VERSION_INFO, TCPIP_E_PARAM_POINTER, return);

  versioninfo->VendorId = STD_VENDOR_ID_AS;
  versioninfo->ModuleId = MODULE_ID_TCPIP;
  versioninfo->SwMajorVersion = 1;
  versioninfo->SwMinorVersion = 0;
  versioninfo->SwPatchVersion = 0;
}

/* @SWS_TCPIP_00018, @SWS_TCPIP_00222 */
Std_ReturnType TcpIpV2_SoAdGetSocket(TcpIp_DomainType Domain, TcpIp_ProtocolType Protocol,
                                   TcpIp_SocketIdType *SocketIdPtr) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;
  TcpIpV2_UdpCtxType *udpCtx = NULL;
  uint16_t idx;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_SOCKET, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != SocketIdPtr, TCPIP_SID_GET_SOCKET, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);
  DET_VALIDATE(TCPIP_AF_INET == Domain, TCPIP_SID_GET_SOCKET, TCPIP_E_AFNOSUPPORT,
               return E_NOT_OK);
  DET_VALIDATE((TCPIP_IPPROTO_TCP == Protocol) || (TCPIP_IPPROTO_UDP == Protocol),
               TCPIP_SID_GET_SOCKET, TCPIP_E_PROTOTYPE, return E_NOT_OK);

  SchM_Enter_TcpIp_TCPIP_DATA();
  idx = TcpIpV2_FindSocket(TCPIP_SOCKETOWNER_SOAD);
  if (TCPIP_SOCKETID_INVALID != idx) {
    sock = tcpIpConfig->Sockets[idx].Context;
    TcpIpV2_CleanupSocket(sock);
    sock->Protocol = Protocol;
    sock->State = TCPIP_SOCK_BOUND;
    sock->LocalPort = 0u;
    /* UDP role is known immediately; TCP private context is bound lazily by
     * TcpListen() / TcpConnect() / TcpAcceptConnection(). */
    if (TCPIP_IPPROTO_UDP == Protocol) {
      udpCtx = TcpIpV2_BindUdpCtx(sock, TCPIP_SID_GET_SOCKET);
      if (NULL != udpCtx) {
        *SocketIdPtr = (TcpIp_SocketIdType)idx;
        ret = E_OK;
      } else {
        TcpIpV2_CleanupSocket(sock);
      }
    } else {
      *SocketIdPtr = (TcpIp_SocketIdType)idx;
      ret = E_OK;
    }
  } else {
    TcpIpV2_ReportPoolExhausted(TCPIP_SID_GET_SOCKET, "socket");
  }
  SchM_Exit_TcpIp_TCPIP_DATA();

  return ret;
}

/* @SWS_TCPIP_00017 */
Std_ReturnType TcpIpV2_Close(TcpIp_SocketIdType SocketId, boolean Abort) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;
  TcpIp_EventType event;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_CLOSE, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_CLOSE, TCPIP_E_INV_ARG,
               return E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  if ((TCPIP_SOCKET_TYPE_TCP_ACCEPTED == sock->Type) ||
      (TCPIP_SOCKET_TYPE_TCP_CLIENT == sock->Type)) {
    event = TCPIP_TCP_CLOSED;
    ret = TcpIpV2_TcpV4Close(sock, Abort);
  } else {
    event = TCPIP_UDP_CLOSED;
    if ((TCPIP_SOCKET_TYPE_TCP_LISTEN == sock->Type) && (FALSE == Abort)) {
      event = TCPIP_TCP_CLOSED;
    }
    TcpIpV2_CleanupSocket(sock);
    ret = E_OK;
  }
  /* On graceful close the socket stays alive until FIN is ACKed; the
   * TCPIP_TCP_CLOSED event is then reported by TcpIpV2_TcpFinishClose(). */
  if ((E_OK == ret) && (TCPIP_SOCK_FREE == sock->State)) {
    TcpIpV2_ReportEvent(SocketId, event);
  }

  return ret;
}

/* @SWS_TCPIP_00015 */
Std_ReturnType TcpIpV2_Bind(TcpIp_SocketIdType SocketId, TcpIp_LocalAddrIdType LocalAddrId,
                          uint16_t *PortPtr) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;
  uint16_t port;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  boolean portUsed;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_BIND, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_BIND, TCPIP_E_INV_ARG,
               return E_NOT_OK);
  DET_VALIDATE(NULL != PortPtr, TCPIP_SID_BIND, TCPIP_E_PARAM_POINTER, return E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  port = *PortPtr;
  portUsed = TcpIpV2_IsPortUsed(SocketId, sock->Protocol, port);
  if ((0u != port) && (TRUE == portUsed)) {
    ret = TCPIP_E_ADDRINUSE;
  } else {
    if (TCPIP_LOCALADDRID_ANY == LocalAddrId) {
      itf = &tcpIpConfig->Interfaces[0];
    } else {
      itf = TcpIpV2_FindLocalAddr(LocalAddrId);
    }
    if (NULL != itf) {
      sock->CtrlIdx = itf->CtrlIdx;
      sock->LocalPort = port;
      sock->State = TCPIP_SOCK_BOUND;
      *PortPtr = sock->LocalPort;
      ret = E_OK;
    } else {
      ret = TCPIP_E_ADDRNOTAVAIL;
    }
  }

  return ret;
}

/* @SWS_TCPIP_00022 */
Std_ReturnType TcpIpV2_TcpConnect(TcpIp_SocketIdType SocketId,
                                const TcpIp_SockAddrType *RemoteAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_TCP_CONNECT, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_TCP_CONNECT, TCPIP_E_INV_ARG,
               return E_NOT_OK);
  DET_VALIDATE(NULL != RemoteAddrPtr, TCPIP_SID_TCP_CONNECT, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);

  ret = TcpIpV2_TcpV4Connect(tcpIpConfig->Sockets[SocketId].Context, RemoteAddrPtr);

  return ret;
}

/* @SWS_TCPIP_00023 */
Std_ReturnType TcpIpV2_TcpListen(TcpIp_SocketIdType SocketId, uint16_t MaxChannels) {
  Std_ReturnType ret = E_NOT_OK;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_TCP_LISTEN, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_TCP_LISTEN, TCPIP_E_INV_ARG,
               return E_NOT_OK);

  ret = TcpIpV2_TcpV4Listen(tcpIpConfig->Sockets[SocketId].Context, MaxChannels);

  return ret;
}

/* @SWS_TCPIP_00024 */
Std_ReturnType TcpIpV2_TcpReceived(TcpIp_SocketIdType SocketId, uint32_t Length) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;
  TcpIpV2_TcpConnCtxType *conn = NULL;
  uint32_t oldRxLen;
  uint32_t availOld;
  uint32_t availNew;
  boolean windowUpdate = FALSE;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_TCP_RECEIVED, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_TCP_RECEIVED, TCPIP_E_INV_ARG,
               return E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  conn = TcpIpV2_GetTcpConnCtx(sock);
  SchM_Enter_TcpIp_TCPIP_DATA();
  if (NULL != conn) {
    if (Length > conn->RxLen) {
      Length = conn->RxLen;
    }
    oldRxLen = conn->RxLen;
    conn->RxLen -= Length;
    availOld = TCPIP_TCP_RX_WINDOW - oldRxLen;
    availNew = TCPIP_TCP_RX_WINDOW - conn->RxLen;
    if ((oldRxLen <= TCPIP_TCP_RX_WINDOW) && (conn->RxLen <= TCPIP_TCP_RX_WINDOW) &&
        (availOld < TCPIP_TCP_SILLY_WINDOW_THRESHOLD) &&
        (availNew >= TCPIP_TCP_SILLY_WINDOW_THRESHOLD)) {
      /* RFC 793/1122: advertise the reopened window once it grows past the
       * silly-window threshold; small incremental confirmations keep window at 0. */
      windowUpdate = TRUE;
    }
    ret = E_OK;
  }
  SchM_Exit_TcpIp_TCPIP_DATA();
  if (TRUE == windowUpdate) {
    TcpIpV2_TcpV4WindowUpdate((uint8_t)SocketId);
  }

  return ret;
}

/* @SWS_TCPIP_00036, @SWS_TcpIp_00071, @SWS_TcpIp_00072, @SWS_TcpIp_00074, @SWS_TcpIp_00089 */
Std_ReturnType TcpIpV2_RequestComMode(uint8_t CtrlIdx, TcpIp_StateType State) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_REQUEST_COM_MODE, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE((TCPIP_STATE_STARTUP != State) && (TCPIP_STATE_SHUTDOWN != State),
               TCPIP_SID_REQUEST_COM_MODE, TCPIP_E_INV_ARG, return E_NOT_OK);
  itf = TcpIpV2_GetInterface(CtrlIdx);
  DET_VALIDATE(NULL != itf, TCPIP_SID_REQUEST_COM_MODE, TCPIP_E_INV_ARG, return E_NOT_OK);

  if (TCPIP_STATE_ONLINE == State) {
    ret = EthIf_SetControllerMode(itf->CtrlIdx, ETH_MODE_ACTIVE);
    if (E_OK == ret) {
      itf->Context->ComMode = TCPIP_STATE_ONLINE;
    }
  } else if (TCPIP_STATE_ONHOLD == State) {
    /* SWS_TcpIp_00074: keep sockets and IP addresses, reject new transmissions. */
    itf->Context->ComMode = TCPIP_STATE_ONHOLD;
    ret = E_OK;
  } else {
    /* SWS_TcpIp_00072: deactivate communication and close sockets on this controller. */
    TcpIpV2_CloseCtrlSockets(itf);
    ret = EthIf_SetControllerMode(itf->CtrlIdx, ETH_MODE_DOWN);
    if (E_OK == ret) {
      itf->Context->ComMode = TCPIP_STATE_OFFLINE;
    } else {
      /* Roll back: controller is still active, restore ONLINE state. */
      itf->Context->ComMode = TCPIP_STATE_ONLINE;
    }
  }

  return ret;
}

/* @SWS_TCPIP_00037 */
Std_ReturnType TcpIpV2_RequestIpAddrAssignment(TcpIp_LocalAddrIdType LocalAddrId,
                                             TcpIp_IpAddrAssignmentType Type,
                                             const TcpIp_SockAddrType *LocalIpAddrPtr,
                                             uint8_t Netmask,
                                             const TcpIp_SockAddrType *DefaultRouterPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  uint32_t ipAddr;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_REQUEST_IP_ADDR_ASSIGNMENT, TCPIP_E_UNINIT,
               return E_NOT_OK);

  itf = TcpIpV2_FindLocalAddr(LocalAddrId);
  if (NULL != itf) {
    ipAddr = TcpIpV2_ResolveAssignedIp(itf, LocalAddrId, Type, LocalIpAddrPtr);
    if (TRUE == TCPIP_IPV4_IS_MULTICAST(ipAddr)) {
      /* SWS_TCPIP_00080: multicast group registration uses this service with
       * a multicast address; it must not overwrite the interface's unicast IP. */
      ret = TcpIpV2_JoinMulticastGroup(itf, ipAddr);
    } else {
      /* @SWS_TCPIP_00037: make the assigned address effective for all
       * protocol handlers and report the address table change. */
      itf->Context->AssignedIpAddr = ipAddr;
      if ((0u < Netmask) && (Netmask <= 32u)) {
        itf->Context->AssignedNetmask = 0xFFFFFFFFu << (32u - Netmask);
      } else {
        itf->Context->AssignedNetmask = itf->Netmask;
      }
      if ((NULL != DefaultRouterPtr) && (TCPIP_AF_INET == DefaultRouterPtr->Domain)) {
        itf->Context->AssignedRouter = TcpIpRead32(DefaultRouterPtr->Addr);
      } else {
        itf->Context->AssignedRouter = itf->DefaultRouter;
      }
      itf->Context->IpAssigned = 1u;
      TcpIpV2_NotifyPhysAddrTableChg(itf->CtrlIdx, ipAddr, itf->PhysAddr, TRUE);
      ret = E_OK;
    }
    if (E_OK == ret) {
      TcpIpV2_NotifyIpAddrState(LocalAddrId, TCPIP_IPADDR_STATE_ASSIGNED);
    }
  }

  return ret;
}

/* @SWS_TCPIP_00164 */
Std_ReturnType TcpIpV2_ReleaseIpAddrAssignment(TcpIp_LocalAddrIdType LocalAddrId) {
  Std_ReturnType ret = E_NOT_OK;
  Std_ReturnType filterRet;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  uint8_t mac[ETH_MAC_ADDR_LENGTH];
  uint8_t i;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_RELEASE_IP_ADDR_ASSIGNMENT, TCPIP_E_UNINIT,
               return E_NOT_OK);

  itf = TcpIpV2_FindLocalAddr(LocalAddrId);
  if (NULL != itf) {
    ret = E_OK;
    for (i = 0u; i < TCPIP_MULTICAST_GROUP_SIZE; i++) {
      if (0u != itf->Context->MulticastGroups[i]) {
        TcpIpV2_MulticastMac(itf->Context->MulticastGroups[i], mac);
        filterRet = EthIf_UpdatePhysAddrFilter(itf->CtrlIdx, mac, ETH_REMOVE_FROM_FILTER);
        /* Clear the group entry even if the Ethernet filter removal failed;
         * report the failure to the caller so it can retry the release. */
        itf->Context->MulticastGroups[i] = 0u;
        if (E_OK != filterRet) {
          ret = E_NOT_OK;
        }
      }
    }
    if (0u != itf->Context->IpAssigned) {
      TcpIpV2_NotifyPhysAddrTableChg(itf->CtrlIdx, itf->Context->AssignedIpAddr, itf->PhysAddr,
                                     FALSE);
      itf->Context->IpAssigned = 0u;
      itf->Context->AssignedIpAddr = 0u;
    }
    TcpIpV2_NotifyIpAddrState(LocalAddrId, TCPIP_IPADDR_STATE_UNASSIGNED);
  }

  return ret;
}

/* @SWS_TCPIP_00086 */
Std_ReturnType TcpIpV2_ResetIpAssignment(void) {
  Std_ReturnType ret = E_OK;
  Std_ReturnType releaseRet;
  uint8_t i;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_RESET_IP_ASSIGNMENT, TCPIP_E_UNINIT,
               return E_NOT_OK);

  for (i = 0u; i < tcpIpConfig->NumOfInterfaces; i++) {
    releaseRet = TcpIpV2_ReleaseIpAddrAssignment(tcpIpConfig->Interfaces[i].LocalAddrId);
    if (E_OK != releaseRet) {
      ret = E_NOT_OK;
    }
  }

  return ret;
}

/* @SWS_TCPIP_00035 */
Std_ReturnType TcpIpV2_IcmpTransmit(TcpIp_LocalAddrIdType LocalIpAddrId,
                                  const TcpIp_SockAddrType *RemoteAddrPtr, uint8_t Ttl, uint8_t Type,
                                  uint8_t Code, uint16_t DataLength, const uint8_t *DataPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  uint8_t packet[TCPIP_ICMP_HEADER_LENGTH + 64u];
  uint16_t icmpLen = TCPIP_ICMP_HEADER_LENGTH + DataLength;
  uint16_t sum;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_ICMP_TRANSMIT, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != RemoteAddrPtr, TCPIP_SID_ICMP_TRANSMIT, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);

  itf = TcpIpV2_FindLocalAddr(LocalIpAddrId);
  if ((NULL != itf) && (icmpLen <= sizeof(packet)) &&
      ((0u == DataLength) || (NULL != DataPtr))) {
    memset(packet, 0, icmpLen);
    packet[0] = Type;
    packet[1] = Code;
    if (DataLength > 0u) {
      memcpy(&packet[TCPIP_ICMP_HEADER_LENGTH], DataPtr, DataLength);
    }
    sum = TcpIpV2_Checksum(0u, packet, icmpLen);
    TcpIpWrite16(&packet[2], sum);
    ret = TcpIpV2_Ipv4SendEx(itf->CtrlIdx, TCPIP_PROTO_ICMP, TcpIpRead32(RemoteAddrPtr->Addr),
                             packet, icmpLen, Ttl);
  }

  return ret;
}

/* @SWS_TCPIP_00187 */
Std_ReturnType TcpIpV2_IcmpV6Transmit(TcpIp_LocalAddrIdType LocalIpAddrId,
                                    const TcpIp_SockAddrType *RemoteAddrPtr, uint8_t HopLimit,
                                    uint8_t Type, uint8_t Code, uint16_t DataLength,
                                    const uint8_t *DataPtr) {
  /* IPv6 is not supported by this IPv4-only low-RAM stack (SWS_TCPIP_00187). */
  (void)LocalIpAddrId;
  (void)RemoteAddrPtr;
  (void)HopLimit;
  (void)Type;
  (void)Code;
  (void)DataLength;
  (void)DataPtr;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_ICMPV6_TRANSMIT, TCPIP_E_UNINIT, return E_NOT_OK);
  return E_NOT_OK;
}

/* DHCP option access is not supported by this static/DoIP low-RAM stack
 * (SWS_TCPIP_00039/00040/00188/00189). */
/* @SWS_TCPIP_00039 */
Std_ReturnType TcpIpV2_DhcpReadOption(TcpIp_LocalAddrIdType LocalIpAddrId, uint8_t Option,
                                    uint8_t *DataLength, uint8_t *DataPtr) {
  (void)LocalIpAddrId;
  (void)Option;
  (void)DataLength;
  (void)DataPtr;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_DHCP_READ_OPTION, TCPIP_E_UNINIT, return E_NOT_OK);
  return E_NOT_OK;
}

/* @SWS_TCPIP_00188 */
Std_ReturnType TcpIpV2_DhcpV6ReadOption(TcpIp_LocalAddrIdType LocalIpAddrId, uint16_t Option,
                                      uint16_t *DataLength, uint8_t *DataPtr) {
  (void)LocalIpAddrId;
  (void)Option;
  (void)DataLength;
  (void)DataPtr;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_DHCPV6_READ_OPTION, TCPIP_E_UNINIT, return E_NOT_OK);
  return E_NOT_OK;
}

/* @SWS_TCPIP_00040 */
Std_ReturnType TcpIpV2_DhcpWriteOption(TcpIp_LocalAddrIdType LocalIpAddrId, uint8_t Option,
                                     uint8_t DataLength, const uint8_t *DataPtr) {
  (void)LocalIpAddrId;
  (void)Option;
  (void)DataLength;
  (void)DataPtr;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_DHCP_WRITE_OPTION, TCPIP_E_UNINIT, return E_NOT_OK);
  return E_NOT_OK;
}

/* @SWS_TCPIP_00189 */
Std_ReturnType TcpIpV2_DhcpV6WriteOption(TcpIp_LocalAddrIdType LocalIpAddrId, uint16_t Option,
                                       uint16_t DataLength, const uint8_t *DataPtr) {
  (void)LocalIpAddrId;
  (void)Option;
  (void)DataLength;
  (void)DataPtr;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_DHCPV6_WRITE_OPTION, TCPIP_E_UNINIT, return E_NOT_OK);
  return E_NOT_OK;
}

/* @SWS_TCPIP_00041 */
Std_ReturnType TcpIpV2_ChangeParameter(TcpIp_SocketIdType SocketId, TcpIp_ParamIdType ParameterId,
                                     const uint8_t *ParameterValue) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;
  TcpIpV2_TcpConnCtxType *conn = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_CHANGE_PARAMETER, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_CHANGE_PARAMETER, TCPIP_E_INV_ARG,
               return E_NOT_OK);
  DET_VALIDATE(NULL != ParameterValue, TCPIP_SID_CHANGE_PARAMETER, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  conn = TcpIpV2_GetTcpConnCtx(sock);
  if (NULL != conn) {
    if (TCPIP_PARAMID_TCP_RETRANSMIT_TIMEOUT == ParameterId) {
      conn->RtoMs = (uint32_t)*ParameterValue * 1000u;
      if (0u == conn->RtoMs) {
        conn->RtoMs = TCPIP_TCP_RTO_MS;
      }
      ret = E_OK;
    } else if (TCPIP_PARAMID_TCP_RXWND_MAX == ParameterId) {
      conn->RxWnd = ((uint16_t)ParameterValue[0] << 8) | (uint16_t)ParameterValue[1];
      ret = E_OK;
    }
  }

  return ret;
}

/* @SWS_TCPIP_00020 */
Std_ReturnType TcpIpV2_GetIpAddr(TcpIp_LocalAddrIdType LocalAddrId, TcpIp_SockAddrType *IpAddrPtr,
                               uint8_t *NetmaskPtr, TcpIp_SockAddrType *DefaultRouterPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_IP_ADDR, TCPIP_E_UNINIT, return E_NOT_OK);

  itf = TcpIpV2_FindLocalAddr(LocalAddrId);
  if (NULL != itf) {
    if (NULL != IpAddrPtr) {
      IpAddrPtr->Domain = TCPIP_AF_INET;
      TcpIpWrite32(IpAddrPtr->Addr, TcpIpV2_GetLocalIpAddr(itf));
    }
    if (NULL != NetmaskPtr) {
      TcpIpWrite32(NetmaskPtr, (0u != itf->Context->IpAssigned) ? itf->Context->AssignedNetmask
                                                                : itf->Netmask);
    }
    if (NULL != DefaultRouterPtr) {
      DefaultRouterPtr->Domain = TCPIP_AF_INET;
      TcpIpWrite32(DefaultRouterPtr->Addr, (0u != itf->Context->IpAssigned)
                                               ? itf->Context->AssignedRouter
                                               : itf->DefaultRouter);
    }
    ret = E_OK;
  }

  return ret;
}

/* @SWS_TCPIP_00021 */
Std_ReturnType TcpIpV2_GetPhysAddr(TcpIp_LocalAddrIdType LocalAddrId, uint8_t *PhysAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_PHYS_ADDR, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != PhysAddrPtr, TCPIP_SID_GET_PHYS_ADDR, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);

  itf = TcpIpV2_FindLocalAddr(LocalAddrId);
  if (NULL != itf) {
    EthIf_GetPhysAddr(itf->CtrlIdx, PhysAddrPtr);
    ret = E_OK;
  }

  return ret;
}

/* @SWS_TCPIP_00083 */
TcpIp_ReturnType TcpIpV2_GetRemotePhysAddr(uint8_t CtrlIdx, const TcpIp_SockAddrType *IpAddrPtr,
                                         uint8_t *PhysAddrPtr, boolean initRes) {
  TcpIp_ReturnType ret = TCPIP_E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  Std_ReturnType arpRet;

  /* initRes unused: ARP resolution triggers on demand, no Init-ARP flag state. */
  (void)initRes;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_REMOTE_PHYS_ADDR, TCPIP_E_UNINIT,
               return TCPIP_E_NOT_OK);
  DET_VALIDATE((NULL != IpAddrPtr) && (NULL != PhysAddrPtr), TCPIP_SID_GET_REMOTE_PHYS_ADDR,
               TCPIP_E_PARAM_POINTER, return TCPIP_E_NOT_OK);

  itf = TcpIpV2_GetInterface(CtrlIdx);
  if (NULL != itf) {
    arpRet = TcpIpV2_ArpResolve(itf, TcpIpRead32(IpAddrPtr->Addr), PhysAddrPtr);
    if (E_OK == arpRet) {
      ret = TCPIP_E_OK;
    } else {
      ret = TCPIP_E_PHYS_ADDR_MISS;
    }
  }

  return ret;
}

/* @SWS_TCPIP_00084 */
Std_ReturnType TcpIpV2_GetCtrlIdx(TcpIp_LocalAddrIdType LocalAddrId, uint8_t *CtrlIdxPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_CTRL_IDX, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(NULL != CtrlIdxPtr, TCPIP_SID_GET_CTRL_IDX, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);

  itf = TcpIpV2_FindLocalAddr(LocalAddrId);
  if (NULL != itf) {
    *CtrlIdxPtr = itf->CtrlIdx;
    ret = E_OK;
  }

  return ret;
}

/* @SWS_TCPIP_00155 */
Std_ReturnType TcpIpV2_GetArpCacheEntries(uint8_t ctrlIdx, uint32_t *numberOfElements,
                                        TcpIp_ArpCacheEntryType *entryListPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf = NULL;
  uint32_t count = 0u;
  uint8_t i;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_ARP_CACHE_ENTRIES, TCPIP_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE((NULL != numberOfElements) && (NULL != entryListPtr),
               TCPIP_SID_GET_ARP_CACHE_ENTRIES, TCPIP_E_PARAM_POINTER, return E_NOT_OK);

  itf = TcpIpV2_GetInterface(ctrlIdx);
  if (NULL != itf) {
    for (i = 0u; i < TCPIP_ARP_CACHE_SIZE; i++) {
      if (0u != itf->Context->ArpCache[i].IpAddr) {
        if (count < *numberOfElements) {
          entryListPtr[count].InetAddr[0] = itf->Context->ArpCache[i].IpAddr;
          memcpy(entryListPtr[count].PhysAddr, itf->Context->ArpCache[i].PhysAddr, 6u);
          entryListPtr[count].State = TCPIP_ARP_ENTRY_VALID;
        }
        count++;
      }
    }
    *numberOfElements = count;
    ret = E_OK;
  }

  return ret;
}

/* @SWS_TCPIP_00156 */
Std_ReturnType TcpIpV2_GetNdpCacheEntries(uint8_t ctrlIdx, uint32_t *numberOfElements,
                                        TcpIp_NdpCacheEntryType *entryListPtr) {
  /* IPv6 disabled: report an empty NDP cache (SWS_TCPIP_00156). */
  (void)ctrlIdx;
  (void)entryListPtr;
  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_NDP_CACHE_ENTRIES, TCPIP_E_UNINIT,
               return E_NOT_OK);
  DET_VALIDATE(NULL != numberOfElements, TCPIP_SID_GET_NDP_CACHE_ENTRIES, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);
  *numberOfElements = 0u;
  return E_OK;
}

/* @SWS_TCPIP_91009, @SWS_TcpIp_00295 */
Std_ReturnType TcpIpV2_GetAndResetMeasurementData(TcpIp_MeasurementIdxType MeasurementIdx,
                                                boolean MeasurementResetNeeded,
                                                uint32_t *MeasurementDataPtr) {
  Std_ReturnType ret = E_NOT_OK;
  uint32_t data;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_GET_AND_RESET_MEASUREMENT_DATA, TCPIP_E_UNINIT,
               return E_NOT_OK);

  data = TcpIpV2_ReadAndResetMeas(MeasurementIdx, MeasurementResetNeeded, &ret);
  /* @SWS_TcpIp_00295: MeasurementDataPtr may be NULL when only reset is needed */
  if ((NULL != MeasurementDataPtr) && (E_OK == ret)) {
    *MeasurementDataPtr = data;
  }

  return ret;
}

/* @SWS_TCPIP_00093 */
TcpIp_ReturnType TcpIpV2_IsConnectionReady(TcpIp_SocketIdType SocketId,
                                         const TcpIp_SockAddrType *RemoteAddrPtr) {
  TcpIp_ReturnType ret = TCPIP_E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_IS_CONNECTION_READY, TCPIP_E_UNINIT,
               return TCPIP_E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_IS_CONNECTION_READY,
               TCPIP_E_INV_ARG, return TCPIP_E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  if (NULL != RemoteAddrPtr) {
    TcpIpV2_TcpConnCtxType *conn = TcpIpV2_GetTcpConnCtx(sock);
    uint32_t remoteAddr = TcpIpRead32(RemoteAddrPtr->Addr);
    /* @SWS_TCPIP_00093: a request for a different remote endpoint is not ready. */
    if ((NULL == conn) ||
        ((0u != remoteAddr) && (remoteAddr != conn->RemoteAddr)) ||
        ((0u != RemoteAddrPtr->Port) && (RemoteAddrPtr->Port != conn->RemotePort))) {
      sock = NULL;
    }
  }
  if (NULL == sock) {
    ret = TCPIP_E_NOT_OK;
  } else if (TCPIP_SOCK_CONNECTED == sock->State) {
    ret = TCPIP_E_OK;
  } else if (TCPIP_SOCK_CONNECTING == sock->State) {
    ret = TCPIP_E_PENDING;
  } else {
    ret = TCPIP_E_NOT_OK;
  }

  return ret;
}

/* @SWS_TCPIP_00025 */
Std_ReturnType TcpIpV2_UdpTransmit(TcpIp_SocketIdType SocketId, const uint8_t *DataPtr,
                                 const TcpIp_SockAddrType *RemoteAddrPtr, uint16_t TotalLength) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;
  uint16_t totalLength = TotalLength;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_UDP_TRANSMIT, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_UDP_TRANSMIT, TCPIP_E_INV_ARG,
               return E_NOT_OK);
  DET_VALIDATE(NULL != RemoteAddrPtr, TCPIP_SID_UDP_TRANSMIT, TCPIP_E_PARAM_POINTER,
               return E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  /* @SWS_TCPIP_00225: <Up_TxConfirmation> is peer-ACK based (TCP only).
   * UDP PDU confirmation is issued by SoAd in SoAd_MainFunction()
   * (@SWS_SoAd_00544, @SWS_SoAd_00557), never from the Eth transmit line. */
  ret = TcpIpV2_UdpV4SendTo(SocketId, sock, RemoteAddrPtr, DataPtr, &totalLength);

  return ret;
}

/* @SWS_TCPIP_00034 */
Std_ReturnType TcpIpV2_TcpTransmit(TcpIp_SocketIdType SocketId, const uint8_t *DataPtr,
                                 uint32_t AvailableLength, boolean ForceRetrieve) {
  Std_ReturnType ret = E_NOT_OK;
  TcpIp_SocketContextType *sock = NULL;

  DET_VALIDATE(NULL != tcpIpConfig, TCPIP_SID_TCP_TRANSMIT, TCPIP_E_UNINIT, return E_NOT_OK);
  DET_VALIDATE(SocketId < tcpIpConfig->NumOfSockets, TCPIP_SID_TCP_TRANSMIT, TCPIP_E_INV_ARG,
               return E_NOT_OK);

  sock = tcpIpConfig->Sockets[SocketId].Context;
  /* TxBuffer staging and TcpIpV2_TcpFlush() protect their own small critical
   * sections; do not hold the exclusive area across upper-layer CopyTxData. */
  if (NULL != DataPtr) {
    ret = TcpIpV2_TcpV4Send(sock, DataPtr, AvailableLength);
  } else {
    ret = TcpIpV2_TcpPullAndSend(SocketId, sock, AvailableLength, ForceRetrieve);
  }

  return ret;
}

/* @SWS_TCPIP_00029 */
void TcpIpV2_RxIndication(uint8_t CtrlIdx, Eth_FrameType FrameType, boolean IsBroadcast,
                        const uint8_t *PhysAddrPtr, const uint8_t *DataPtr, uint16_t LenByte) {
  const TcpIp_IpV4CtrlConfigType *itf = TcpIpV2_GetInterface(CtrlIdx);

  /* Rx filtering is done by EthIf; the IPv4/ARP handlers validate the payload. */
  (void)IsBroadcast;
  (void)PhysAddrPtr;
  if (NULL != itf) {
    if (ETH_FRAME_TYPE_ARP == FrameType) {
      TcpIpV2_ArpRxIndication(itf, DataPtr, LenByte);
    } else if (ETH_FRAME_TYPE_IPV4 == FrameType) {
      TcpIpV2_Ipv4RxIndication(itf, DataPtr, LenByte);
    }
  }
}

/* @SWS_EthIf_00255 */
void TcpIpV2_TxConfirmation(uint8_t CtrlIdx, Eth_BufIdxType BufIdx, Std_ReturnType Result) {
  TcpIpV2_TcpConnCtxType *conn;
  uint16_t i;

  /* @SWS_TcpIp_00131: EthIf_Transmit was called with TxConfirmation FALSE,
   * so this entry only handles failed hardware transmissions (TCP RTO).
   * PDU-level TxConfirmation is driven by TCP peer ACK (@SWS_TCPIP_00225)
   * or deferred to SoAd_MainFunction() for UDP (@SWS_SoAd_00544/00557). */
  (void)CtrlIdx;
  (void)BufIdx;
  if ((NULL != tcpIpConfig) && (E_OK != Result)) {
    for (i = 0u; i < tcpIpConfig->NumOfSockets; i++) {
      conn = TcpIpV2_GetTcpConnCtx(tcpIpConfig->Sockets[i].Context);
      if (NULL != conn) {
        TcpIpV2_TcpV4TxConfirmation(i, Result);
      }
    }
  }
}

/* V2 link state comes from EthIf; Sd, SomeIp and Mirror select it via
 * TCPIP_API(IsLinkedUp) when USE_TCPIPV2 is enabled for their library. */
boolean TcpIpV2_IsLinkedUp(void) {
  boolean linkedUp = FALSE;
  Eth_ModeType mode = ETH_MODE_DOWN;
  Std_ReturnType ret;
  uint8_t i;

  if (NULL != tcpIpConfig) {
    for (i = 0u; (FALSE == linkedUp) && (i < tcpIpConfig->NumOfInterfaces); i++) {
      ret = EthIf_GetControllerMode(tcpIpConfig->Interfaces[i].CtrlIdx, &mode);
      if ((E_OK == ret) && (ETH_MODE_ACTIVE == mode)) {
        linkedUp = TRUE;
      }
    }
  }

  return linkedUp;
}

/* @SWS_TCPIP_00026: scheduled by SchM; EthIf_MainFunctionRx/Tx/State are separate SchM tasks */
void TcpIpV2_MainFunction(void) {
  uint16_t i;
  TcpIp_SocketContextType *sock = NULL;

  if (NULL != tcpIpConfig) {
    TcpIpV2_ArpMainFunction();
    TcpIpV2_TcpV4MainFunction();
    for (i = 0u; i < tcpIpConfig->NumOfSockets; i++) {
      sock = tcpIpConfig->Sockets[i].Context;
      if (TCPIP_SOCKET_TYPE_TCP_CLIENT == sock->Type) {
        TcpIpV2_TcpConnCtxType *conn = (TcpIpV2_TcpConnCtxType *)sock->Private;
        SchM_Enter_TcpIp_TCPIP_DATA();
        if (conn->TimeoutTimer > 0u) {
          conn->TimeoutTimer--;
        }
        SchM_Exit_TcpIp_TCPIP_DATA();
        /* @SWS_TCPIP_00255: report connection establishment timeout */
        if ((0u == conn->TimeoutTimer) && (TCPIP_TCP_STATE_SYN_SENT == conn->TcpState)) {
          DET_REPORT_RUNTIME_ERROR(TCPIP_SID_TCP_CONNECT, TCPIP_E_TIMEDOUT);
          TcpIpV2_ReportEvent((TcpIp_SocketIdType)i, TCPIP_TCP_CLOSED);
          TcpIpV2_CleanupSocket(sock);
        }
      }
    }
  }
}
