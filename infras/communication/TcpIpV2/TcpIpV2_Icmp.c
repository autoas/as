/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617); RFC 792
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIpV2_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP 0
#define TCPIP_ICMP_MAX_ECHO_SIZE 512u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
void TcpIpV2_IcmpRxIndication(const TcpIp_IpV4CtrlConfigType *itf, uint32_t srcAddr,
                            const uint8_t *data, uint16_t len) {
  TcpIpV2_TxBufType txBuf;
  const TcpIp_IpV4CtrlConfigType *txItf = NULL;
  uint8_t dstMac[6];
  uint8_t *icmp;
  uint16_t dataLen;
  uint16_t icmpLen;
  uint16_t ipTotalLen;
  uint16_t checksum;
  Std_ReturnType sendRet = E_NOT_OK;

  if (len >= TCPIP_ICMP_HEADER_LENGTH) {
    checksum = TcpIpV2_Checksum(0u, data, len);
    if ((0u != checksum) || (TCPIP_ICMP_ECHO_REQUEST != data[0]) || (0u != data[1])) {
      /* RFC 792: drop invalid checksum or non-echo-request ICMP messages */
      TcpIpV2_ReportDrop(TCPIP_PROTO_ICMP);
    } else {
      dataLen = len - TCPIP_ICMP_HEADER_LENGTH;
      if (dataLen > TCPIP_ICMP_MAX_ECHO_SIZE) {
        dataLen = TCPIP_ICMP_MAX_ECHO_SIZE;
      }
      icmpLen = TCPIP_ICMP_HEADER_LENGTH + dataLen;
      ipTotalLen = TCPIP_IPV4_HEADER_LENGTH + icmpLen;
      sendRet = TcpIpV2_AcquireIpv4TxBuf(itf->CtrlIdx, srcAddr, ipTotalLen, dstMac, &txItf, &txBuf);
      if (E_OK == sendRet) {
        icmp = &txBuf.BufPtr[TCPIP_IPV4_HEADER_LENGTH];
        memcpy(icmp, data, icmpLen);
        icmp[0] = TCPIP_ICMP_ECHO_REPLY;
        icmp[1] = 0u;
        TcpIpWrite16(&icmp[2], 0u);
        checksum = TcpIpV2_Checksum(0u, icmp, icmpLen);
        TcpIpWrite16(&icmp[2], checksum);
        sendRet = TcpIpV2_CommitIpv4TxBuf(itf->CtrlIdx, dstMac, txItf, TCPIP_PROTO_ICMP, srcAddr,
                                          &txBuf, ipTotalLen);
      }
      if (E_OK != sendRet) {
        /* ICMP echo reply is best-effort; no retransmission per RFC 792. */
        TcpIpV2_ReportDrop(TCPIP_PROTO_ICMP);
      }
    }
  }
}
