/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617); RFC 768
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIpV2_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP 0
#define AS_LOG_TCPIPE 2
/* Ethernet MTU 1500 - IPv4 header 20 - UDP header 8; TcpIpV2 does not
 * fragment IPv4 datagrams, so a UDP payload cannot exceed the interface MTU. */
#define TCPIP_UDP_MAX_PAYLOAD 1472u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static Std_ReturnType TcpIpV2_UdpDeliver(uint32_t srcAddr, uint32_t dstAddr, uint16_t srcPort,
                                         uint16_t dstPort, uint16_t payloadLen,
                                         const uint8_t *payload);
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
static Std_ReturnType TcpIpV2_UdpDeliver(uint32_t srcAddr, uint32_t dstAddr, uint16_t srcPort,
                                         uint16_t dstPort, uint16_t payloadLen,
                                         const uint8_t *payload) {
  const TcpIp_ConfigType *cfg = TcpIpV2_GetConfig();
  const TcpIp_UpperCallbacksType *callbacks = NULL;
  TcpIp_SocketContextType *sock = NULL;
  TcpIp_SockAddrType remoteAddr;
  uint16_t i;
  boolean fanOut = (dstAddr == TCPIP_IPV4_BROADCAST) || (TRUE == TCPIP_IPV4_IS_MULTICAST(dstAddr));
  Std_ReturnType ret = E_NOT_OK;

  if (NULL != cfg) {
    remoteAddr.Domain = TCPIP_AF_INET;
    remoteAddr.Port = srcPort;
    TcpIpWrite32(remoteAddr.Addr, srcAddr);
    for (i = 0u; i < cfg->NumOfSockets; i++) {
      sock = cfg->Sockets[i].Context;
      if (((TCPIP_SOCKET_TYPE_UDP_UNICAST == sock->Type) ||
           (TCPIP_SOCKET_TYPE_UDP_MULTICAST == sock->Type)) &&
          (TCPIP_SOCK_BOUND == sock->State) && (dstPort == sock->LocalPort)) {
        /* UDP private context is bound eagerly at socket creation, so any
         * bound socket already has a valid Private pointer. */
        ret = E_OK;
        callbacks = TcpIpV2_GetSocketCallbacks((TcpIp_SocketIdType)i);
        if ((NULL != callbacks) && (NULL != callbacks->RxIndication)) {
          callbacks->RxIndication((TcpIp_SocketIdType)i, &remoteAddr, payload, payloadLen);
        }
        if (FALSE == fanOut) {
          break;
        }
      }
    }
  }

  return ret;
}
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_TCPIP_00029, @SWS_TCPIP_00171 */
void TcpIpV2_UdpV4RxIndication(uint32_t srcAddr, uint32_t dstAddr, const uint8_t *data, uint16_t len) {
  uint16_t udpLen;
  uint16_t sum;
  Std_ReturnType ret = E_NOT_OK;

  if (len >= TCPIP_UDP_HEADER_LENGTH) {
    udpLen = TcpIpRead16(&data[4]);
    if ((udpLen >= TCPIP_UDP_HEADER_LENGTH) && (udpLen <= len)) {
      /* RFC 768: checksum field 0 means no checksum was generated (IPv4). */
      sum = TcpIpV2_PseudoHeaderChecksum(srcAddr, dstAddr, TCPIP_IPPROTO_UDP, udpLen);
      sum = TcpIpV2_Checksum(sum, data, udpLen);
      if ((0u == TcpIpRead16(&data[6])) || (0u == sum)) {
        ret = TcpIpV2_UdpDeliver(srcAddr, dstAddr, TcpIpRead16(&data[0]),
                                 TcpIpRead16(&data[2]),
                                 (uint16_t)(udpLen - TCPIP_UDP_HEADER_LENGTH),
                                 &data[TCPIP_UDP_HEADER_LENGTH]);
      }
      if (E_OK != ret) {
        TcpIpV2_ReportDrop(TCPIP_IPPROTO_UDP);
      }
    }
  }
}

Std_ReturnType TcpIpV2_UdpV4SendTo(TcpIp_SocketIdType SocketId, TcpIp_SocketContextType *sock,
                                 const TcpIp_SockAddrType *remoteAddrPtr, const uint8_t *bufPtr,
                                 uint16_t *totalLengthPtr) {
  Std_ReturnType ret = E_NOT_OK;
  const TcpIp_IpV4CtrlConfigType *itf;
  const TcpIp_UpperCallbacksType *callbacks = NULL;
  TcpIpV2_TxBufType txBuf;
  uint8_t dstMac[6];
  uint32_t dstAddr = TcpIpRead32(remoteAddrPtr->Addr);
  uint16_t payloadLen = *totalLengthPtr;
  uint16_t maxPayload;
  uint16_t udpLen;
  uint16_t ipTotalLen;
  uint16_t cap;
  PduLengthType copyCap;
  uint16_t sum;
  BufReq_ReturnType copyRet = BUFREQ_E_NOT_OK;
  itf = TcpIpV2_GetInterface(sock->CtrlIdx);

  if ((NULL == itf) || (TCPIP_SOCK_BOUND != sock->State) ||
      (TCPIP_STATE_ONLINE != itf->Context->ComMode) ||
      (itf->Mtu <= (TCPIP_IPV4_HEADER_LENGTH + TCPIP_UDP_HEADER_LENGTH)) ||
      (payloadLen > TCPIP_UDP_MAX_PAYLOAD)) {
    ret = TCPIP_E_MSGSIZE;
  } else {
    maxPayload = itf->Mtu - TCPIP_IPV4_HEADER_LENGTH - TCPIP_UDP_HEADER_LENGTH;
    if (payloadLen > maxPayload) {
      ret = TCPIP_E_MSGSIZE;
    } else {
      if (0u == payloadLen) {
        /* SWS_Tcplp_00025: DataPtr == NULL and TotalLength == 0 asks TcpIp
         * to pull the payload length and bytes via SoAd_CopyTxData(). */
        ipTotalLen = itf->Mtu;
      } else {
        ipTotalLen = TCPIP_IPV4_HEADER_LENGTH + TCPIP_UDP_HEADER_LENGTH + payloadLen;
      }
      ret = TcpIpV2_AcquireIpv4TxBuf(sock->CtrlIdx, dstAddr, ipTotalLen, dstMac, &itf, &txBuf);
      if (E_OK == ret) {
        cap = (uint16_t)(ipTotalLen - TCPIP_IPV4_HEADER_LENGTH - TCPIP_UDP_HEADER_LENGTH);
        if (NULL == bufPtr) {
          callbacks = TcpIpV2_GetSocketCallbacks(SocketId);
          if ((NULL != callbacks) && (NULL != callbacks->CopyTxData)) {
            copyCap = cap;
            copyRet = callbacks->CopyTxData(SocketId, &txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH +
                                                                   TCPIP_UDP_HEADER_LENGTH],
                                            &copyCap);
            if (BUFREQ_OK == copyRet) {
              if (copyCap > cap) {
                ret = TCPIP_E_MSGSIZE;
              } else {
                payloadLen = (uint16_t)copyCap;
              }
            } else if (BUFREQ_E_OVFL == copyRet) {
              ret = TCPIP_E_MSGSIZE;
            } else {
              ret = E_NOT_OK;
            }
          } else {
            ret = E_NOT_OK;
          }
        } else {
          memcpy(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH + TCPIP_UDP_HEADER_LENGTH], bufPtr,
                 payloadLen);
        }
      }
      if (E_OK == ret) {
        udpLen = TCPIP_UDP_HEADER_LENGTH + payloadLen;
        TcpIpWrite16(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH], sock->LocalPort);
        TcpIpWrite16(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH + 2u], remoteAddrPtr->Port);
        TcpIpWrite16(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH + 4u], udpLen);
        TcpIpWrite16(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH + 6u], 0u);
        sum = TcpIpV2_PseudoHeaderChecksum(TcpIpV2_GetLocalIpAddr(itf), dstAddr, TCPIP_IPPROTO_UDP, udpLen);
        sum = TcpIpV2_Sum(sum, &txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH], TCPIP_UDP_HEADER_LENGTH);
        sum = TcpIpV2_Sum(sum, &txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH + TCPIP_UDP_HEADER_LENGTH],
                          payloadLen);
        sum = (uint16_t)(~sum);
        if (0u == sum) {
          sum = 0xFFFFu;
        }
        TcpIpWrite16(&txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH + 6u], sum);
        ipTotalLen = TCPIP_IPV4_HEADER_LENGTH + udpLen;
        ret = TcpIpV2_CommitIpv4TxBuf(sock->CtrlIdx, dstMac, itf, TCPIP_IPPROTO_UDP, dstAddr,
                                      &txBuf, ipTotalLen);
        if (E_OK == ret) {
          *totalLengthPtr = payloadLen;
        }
      }
    }
  }

  return ret;
}
