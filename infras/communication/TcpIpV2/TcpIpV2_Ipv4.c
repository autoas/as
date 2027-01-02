/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617); RFC 791
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIpV2_Priv.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP 0
#define AS_LOG_TCPIPE 2
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
static void TcpIpV2_Ipv4Dispatch(const TcpIp_IpV4CtrlConfigType *itf, uint32_t srcAddr,
                                 uint32_t dstAddr, TcpIp_ProtocolType protocol, const uint8_t *data,
                                 uint16_t len);
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
static void TcpIpV2_Ipv4Dispatch(const TcpIp_IpV4CtrlConfigType *itf, uint32_t srcAddr,
                                 uint32_t dstAddr, TcpIp_ProtocolType protocol, const uint8_t *data,
                                 uint16_t len) {
  boolean multicast = TcpIpV2_IsMulticastGroup(itf, dstAddr);
  uint32_t localIp = TcpIpV2_GetLocalIpAddr(itf);

  if ((dstAddr == localIp) || (dstAddr == TCPIP_IPV4_BROADCAST) || (TRUE == multicast)) {
    if (TCPIP_PROTO_ICMP == protocol) {
      TcpIpV2_IcmpRxIndication(itf, srcAddr, data, len);
    } else if (TCPIP_IPPROTO_UDP == protocol) {
      TcpIpV2_UdpV4RxIndication(srcAddr, dstAddr, data, len);
    } else if (TCPIP_IPPROTO_TCP == protocol) {
      TcpIpV2_TcpV4RxIndication(itf->CtrlIdx, srcAddr, dstAddr, data, len);
    }
  }
}
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_TCPIP_00029 */
void TcpIpV2_Ipv4RxIndication(const TcpIp_IpV4CtrlConfigType *itf, const uint8_t *data, uint16_t len) {
  uint8_t ihl;
  uint16_t totalLen;
  uint16_t hdrLen;
  uint16_t hdrChecksum;
  uint16_t flagsFrag;

  if (len < TCPIP_IPV4_HEADER_LENGTH) {
    /* truncated IPv4 header */
  } else {
    ihl = (uint8_t)(data[0] & 0x0Fu);
    hdrLen = (uint16_t)ihl * 4u;
    totalLen = TcpIpRead16(&data[2]);
    flagsFrag = TcpIpRead16(&data[6]);
    if ((0x04u != (data[0] >> 4)) || (ihl < 5u) || (hdrLen > len) || (totalLen < hdrLen) ||
        (totalLen > len) || (0u == data[8])) {
      /* invalid IPv4 header version/length or TTL expired (RFC 791) */
      TcpIpV2_ReportDrop(TCPIP_PROTO_IPV4);
    } else if (0u != (flagsFrag & 0x3FFFu)) {
      /* RFC 791: MF flag or non-zero fragment offset; this low-RAM stack does
       * not reassemble IPv4 fragments, so drop instead of misparsing a fragment
       * as a complete UDP/TCP datagram. */
      TcpIpV2_ReportDrop(TCPIP_PROTO_IPV4);
    } else {
      /* Header checksum covers the entire IPv4 header including data[10..11]. */
      hdrChecksum = TcpIpV2_Checksum(0u, data, hdrLen);
      if (0u != hdrChecksum) {
        /* IPv4 header checksum error */
        TcpIpV2_ReportDrop(TCPIP_PROTO_IPV4);
      } else {
        uint32_t srcIp = TcpIpRead32(&data[12]);

        /* data points to the IPv4 header right after the 14-byte Ethernet
         * header (6B dst MAC + 6B src MAC + 2B EtherType); data[-8] is the
         * Ethernet source MAC. */
        if ((0xEu != (srcIp >> 28)) && (TCPIP_IPV4_BROADCAST != srcIp)) {
          TcpIpV2_ArpUpdateCache(itf, srcIp, &data[-8]);
        }
        TcpIpV2_Ipv4Dispatch(itf, srcIp, TcpIpRead32(&data[16]), data[9],
                             &data[hdrLen], (uint16_t)(totalLen - hdrLen));
      }
    }
  }
}
