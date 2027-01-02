/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617)
 */
#ifndef TCPIPV2_PRIV_H
#define TCPIPV2_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "TcpIp.h"
#include "TcpIpV2_Cfg.h"
#include "EthIf.h"
#include "Modules.h"
#include "SchM_TcpIp.h"
#include "Std_Debug.h"
#include <stddef.h>
#include <string.h>
/* ================================ [ MACROS    ] ============================================== */
/* Define module ID before including Det.h so DET_VALIDATE is active. */
#define DET_THIS_MODULE_ID MODULE_ID_TCPIP
#include "Det.h"
#define AS_LOG_TCPIP 0
#define AS_LOG_TCPIPI 1
#define AS_LOG_TCPIPE 2

/* DET API IDs shared across TcpIpV2 translation units. */
#define TCPIP_SID_INIT 0x01u
#define TCPIP_SID_GET_SOCKET 0x03u
#define TCPIP_SID_CLOSE 0x04u
#define TCPIP_SID_BIND 0x05u
#define TCPIP_SID_TCP_CONNECT 0x06u
#define TCPIP_SID_TCP_LISTEN 0x07u
#define TCPIP_SID_TCP_RECEIVED 0x08u
#define TCPIP_SID_CHANGE_PARAMETER 0x0Fu
#define TCPIP_SID_UDP_TRANSMIT 0x12u
#define TCPIP_SID_TCP_TRANSMIT 0x13u
#define TCPIP_SID_RX_INDICATION 0x14u
#define TCPIP_SID_IS_CONNECTION_READY 0x46u

#define TCPIP_IPV4_HEADER_LENGTH 20u
#define TCPIP_UDP_HEADER_LENGTH 8u
#define TCPIP_TCP_HEADER_LENGTH 20u
#define TCPIP_ARP_HEADER_LENGTH 28u
#define TCPIP_ICMP_HEADER_LENGTH 8u
#define TCPIP_ETH_HEADER_LENGTH 14u

#define TCPIP_PROTO_ICMP 0x01u
#define TCPIP_PROTO_ARP 0xFFu /* pseudo protocol id for ARP drop accounting */
#define TCPIP_PROTO_IPV4 0xFEu /* pseudo protocol id for IPv4 drop accounting */

#define TCPIP_ARP_OP_REQUEST 0x0001u
#define TCPIP_ARP_OP_REPLY 0x0002u
#define TCPIP_ARP_HTYPE_ETHERNET 0x0001u
#define TCPIP_ARP_PTYPE_IPV4 0x0800u

#define TCPIP_ICMP_ECHO_REPLY 0x00u
#define TCPIP_ICMP_ECHO_REQUEST 0x08u

#define TCPIP_TCP_FIN 0x01u
#define TCPIP_TCP_SYN 0x02u
#define TCPIP_TCP_RST 0x04u
#define TCPIP_TCP_PSH 0x08u
#define TCPIP_TCP_ACK 0x10u

#define TCPIP_TCP_STATE_CLOSED 0u
#define TCPIP_TCP_STATE_SYN_SENT 1u
#define TCPIP_TCP_STATE_LISTEN 2u
#define TCPIP_TCP_STATE_SYN_RCVD 3u
#define TCPIP_TCP_STATE_ESTABLISHED 4u
#define TCPIP_TCP_STATE_CLOSE_WAIT 5u
#define TCPIP_TCP_STATE_LAST_ACK 6u
#define TCPIP_TCP_STATE_FIN_WAIT_1 7u
#define TCPIP_TCP_STATE_FIN_WAIT_2 8u
#define TCPIP_TCP_STATE_TIME_WAIT 9u
#define TCPIP_TCP_STATE_CLOSING 10u

#define TCPIP_SOCK_FREE 0u
#define TCPIP_SOCK_BOUND 1u
#define TCPIP_SOCK_LISTEN 2u
#define TCPIP_SOCK_CONNECTING 3u
#define TCPIP_SOCK_CONNECTED 4u
#define TCPIP_SOCK_CLOSING 5u

#define TCPIP_OOO_SLOT_INVALID ((uint16_t)0xFFFFu)
#define TCPIP_OOO_AGE_TIMEOUT_MS 5000u
#define TCPIP_ARP_AGE_TIMEOUT_MS 60000u
/* Short retransmission attempts when EthIf_ProvideTxBuffer / EthIf_Transmit fails */
#define TCPIP_TCP_TX_RETRY_MAX 3u
#define TCPIP_TCP_TX_RETRY_MS 2u
#define TCPIP_IPV4_BROADCAST 0xFFFFFFFFu
#define TCPIP_IPV4_IS_MULTICAST(addr) (0xE0u == ((addr) >> 24))
#define TCPIP_TCP_RX_WINDOW 512u
#define TCPIP_TCP_DEFAULT_MSS 536u
/* RFC 1122: avoid advertising a silly small window; only reopen at/above this threshold */
#define TCPIP_TCP_SILLY_WINDOW_THRESHOLD 64u
/* RFC 1122 persist timer for zero-window probes, in MainFunction ticks. */
#define TCPIP_TCP_ZERO_WND_PROBE_TICKS 100u
/* RFC 793: initial congestion window and FIN retransmission limit */
#define TCPIP_TCP_INITIAL_CWND (4u * TCPIP_TCP_DEFAULT_MSS)
#define TCPIP_TCP_FIN_RETRY_MAX 6u
#define TCPIP_TCP_TIME_WAIT_MS 60000u
#define TCPIP_TCP_CONNECT_TIMEOUT_MS 2000u

/* 32-bit modular sequence comparison (RFC 793 / DESIGN.md section 3) */
#define TCPIP_SeqAfter(a, b) (((int32_t)((a) - (b))) > 0)

#define TcpIpRead16(p) ((uint16_t)((((uint16_t)(p)[0]) << 8) | ((uint16_t)(p)[1])))
#define TcpIpRead32(p)                                                                             \
  (((uint32_t)(p)[0] << 24) | ((uint32_t)(p)[1] << 16) | ((uint32_t)(p)[2] << 8) |                 \
   ((uint32_t)(p)[3]))
#define TcpIpWrite16(p, v)                                                                         \
  do {                                                                                             \
    (p)[0] = (uint8_t)(((v) >> 8) & 0xFFu);                                                        \
    (p)[1] = (uint8_t)((v) & 0xFFu);                                                               \
  } while (0)
#define TcpIpWrite32(p, v)                                                                         \
  do {                                                                                             \
    (p)[0] = (uint8_t)(((v) >> 24) & 0xFFu);                                                       \
    (p)[1] = (uint8_t)(((v) >> 16) & 0xFFu);                                                       \
    (p)[2] = (uint8_t)(((v) >> 8) & 0xFFu);                                                        \
    (p)[3] = (uint8_t)((v) & 0xFFu);                                                               \
  } while (0)
/* ================================ [ TYPES     ] ============================================== */
/* Scalar/pointer members are sorted by size from big to small; array members go last. */
typedef struct {
  uint32_t Age;
  uint32_t IpAddr;
  uint8_t PhysAddr[6];
} TcpIp_ArpEntryType;

typedef struct {
  uint8_t *BufPtr;
  uint16_t Capacity;
  Eth_BufIdxType BufIdx;
  uint8_t Ttl;
} TcpIpV2_TxBufType;

typedef struct {
  uint32_t ArpPendingIp;
  uint32_t AssignedIpAddr;
  uint32_t AssignedNetmask;
  uint32_t AssignedRouter;
  uint16_t ArpPendingTimer;
  uint8_t ArpNextIdx;
  uint8_t ArpPendingSent;
  uint8_t ArpPendingRetry;
  uint8_t ComMode;
  uint8_t IpAssigned;
  uint8_t ArpAnnounced;
  TcpIp_ArpEntryType ArpCache[TCPIP_ARP_CACHE_SIZE];
  uint32_t MulticastGroups[TCPIP_MULTICAST_GROUP_SIZE];
} TcpIp_IpV4ContextType;

typedef struct {
  TcpIp_IpV4ContextType *Context;
  uint32_t IpAddr;
  uint32_t Netmask;
  uint32_t DefaultRouter;
  uint16_t Mtu;
  uint8_t CtrlIdx;
  uint8_t LocalAddrId;
  uint8_t IpAddrAssignmentType;
  uint8_t PhysAddr[6];
} TcpIp_IpV4CtrlConfigType;

typedef struct {
  uint32_t Seq;
  uint32_t Age;
  uint16_t Owner;
  uint16_t Len;
  uint8_t Data[TCPIP_TCP_REASSEMBLY_SLOT_SIZE];
} TcpIp_OooSlotType;

/* Generic socket descriptor shared by every socket role. Private points to
 * one of the static, type-specific context pools declared below. */
typedef struct {
  void *Private;
  uint16_t LocalPort;
  uint8_t State;
  TcpIp_SocketTypeType Type;
  uint8_t Protocol;
  uint8_t CtrlIdx;
} TcpIp_SocketContextType;

/* Private context for UDP_UNICAST and UDP_MULTICAST sockets. */
typedef struct {
  uint32_t GroupAddr;
  uint16_t GroupPort;
  uint8_t InUse;
} TcpIpV2_UdpCtxType;

/* Private context for TCP_LISTEN sockets: no TCP data buffers. */
typedef struct {
  uint16_t MaxChannels;
  uint16_t AcceptedCount;
  uint8_t InUse;
} TcpIpV2_TcpListenCtxType;

/* Private context for TCP_ACCEPTED and TCP_CLIENT connections.
 * Scalars big to small, bulk buffers last. */
typedef struct {
  uint32_t RemoteAddr;
  uint32_t SndNxt;
  uint32_t SndUna;
  uint32_t TxBase;
  uint32_t RxNextSeq;
  uint32_t RxLen;
  uint32_t TxLen;
  uint32_t TxOffset;
  uint32_t SndWnd;
  uint32_t RxWnd;
  uint32_t RtoMs;
  uint32_t RtoTimer;
  uint32_t TimeoutTimer;
  uint32_t RetrySeq;
  uint32_t RetryAck;
  uint32_t RetryLen;
  uint32_t Ssthresh;
  uint16_t ListenSocket;
  uint16_t RemotePort;
  uint16_t Cwnd;
  uint16_t ZeroWndProbeTimer;
  uint8_t TcpState;
  uint8_t PendingAccept;
  uint8_t RetryCount;
  uint8_t RetryDelay;
  uint8_t RetryFlags;
  uint8_t RetryHasData;
  uint8_t FinRetry;
  uint8_t LastError;
  uint8_t InUse;
  uint8_t TxBuffer[TCPIP_TCP_TX_BUFFER_SIZE];
} TcpIpV2_TcpConnCtxType;

typedef struct {
  void (*RxIndication)(TcpIp_SocketIdType, const TcpIp_SockAddrType *, const uint8_t *, uint16_t);
  BufReq_ReturnType (*CopyTxData)(TcpIp_SocketIdType, uint8_t *, PduLengthType *);
  void (*TxConfirmation)(TcpIp_SocketIdType, uint16_t);
  Std_ReturnType (*TcpAccepted)(TcpIp_SocketIdType, TcpIp_SocketIdType, const TcpIp_SockAddrType *);
  void (*TcpConnected)(TcpIp_SocketIdType);
  void (*TcpIpEvent)(TcpIp_SocketIdType, TcpIp_EventType);
  void (*PhysAddrTableChg)(uint8_t, const TcpIp_SockAddrType *, const uint8_t *, boolean);
  void (*LocalIpAddrAssignmentChg)(TcpIp_LocalAddrIdType, TcpIp_IpAddrStateType);
} TcpIp_UpperCallbacksType;

typedef struct {
  TcpIp_SocketContextType *Context;
  uint16_t Owner;
} TcpIp_SocketConfigType;

struct TcpIp_Config_s {
  const TcpIp_IpV4CtrlConfigType *Interfaces;
  const TcpIp_SocketConfigType *Sockets;
  TcpIp_OooSlotType *OooPool;
  const TcpIp_UpperCallbacksType *Callbacks;
  TcpIpV2_UdpCtxType *UdpPool;
  TcpIpV2_TcpListenCtxType *TcpListenPool;
  TcpIpV2_TcpConnCtxType *TcpConnPool;
  uint16_t NumOfSockets;
  uint16_t NumOfOooSlots;
  uint8_t NumOfInterfaces;
  uint8_t NumOfOwners;
  uint8_t NumOfUdpCtx;
  uint8_t NumOfTcpListenCtx;
  uint8_t NumOfTcpConnCtx;
};
/* ================================ [ DECLARES  ] ============================================== */
uint16_t TcpIpV2_Sum(uint16_t initialSum, const uint8_t *data, PduLengthType length);
uint16_t TcpIpV2_Checksum(uint16_t initialSum, const uint8_t *data, PduLengthType length);
uint16_t TcpIpV2_PseudoHeaderChecksum(uint32_t srcAddr, uint32_t dstAddr, TcpIp_ProtocolType protocol,
                                    PduLengthType length);
const TcpIp_ConfigType *TcpIpV2_GetConfig(void);
const TcpIp_UpperCallbacksType *TcpIpV2_GetSocketCallbacks(TcpIp_SocketIdType socketId);
uint32_t TcpIpV2_GetLocalIpAddr(const TcpIp_IpV4CtrlConfigType *itf);
void TcpIpV2_NotifyPhysAddrTableChg(uint8_t ctrlIdx, uint32_t ipAddr, const uint8_t *physAddr,
                                    boolean added);
void TcpIpV2_ReportDrop(TcpIp_ProtocolType protocol);
void TcpIpV2_ReportEvent(TcpIp_SocketIdType socketId, TcpIp_EventType event);
void TcpIpV2_ReportTxConfirmation(TcpIp_SocketIdType socketId, uint16_t length);
void TcpIpV2_CleanupSocket(TcpIp_SocketContextType *sock);
void TcpIpV2_ReleasePrivateCtx(TcpIp_SocketContextType *sock);
TcpIpV2_UdpCtxType *TcpIpV2_BindUdpCtx(TcpIp_SocketContextType *sock, uint8_t apiId);
TcpIpV2_TcpListenCtxType *TcpIpV2_BindTcpListenCtx(TcpIp_SocketContextType *sock, uint8_t apiId);
TcpIpV2_TcpConnCtxType *TcpIpV2_BindTcpConnCtx(TcpIp_SocketContextType *sock,
                                                TcpIp_SocketTypeType type, uint8_t apiId);
TcpIpV2_TcpConnCtxType *TcpIpV2_GetTcpConnCtx(const TcpIp_SocketContextType *sock);
TcpIpV2_TcpListenCtxType *TcpIpV2_GetTcpListenCtx(const TcpIp_SocketContextType *sock);
const TcpIp_IpV4CtrlConfigType *TcpIpV2_GetInterface(uint8_t ctrlIdx);
boolean TcpIpV2_IsMulticastGroup(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr);
Std_ReturnType TcpIpV2_SendFrame(uint8_t ctrlIdx, const uint8_t *dstMac, Eth_FrameType frameType,
                               const uint8_t *payload, PduLengthType len);
Std_ReturnType TcpIpV2_AcquireIpv4TxBuf(uint8_t ctrlIdx, uint32_t dstAddr, PduLengthType ipTotalLen,
                                        uint8_t *dstMac, const TcpIp_IpV4CtrlConfigType **itfPtr,
                                        TcpIpV2_TxBufType *txBuf);
Std_ReturnType TcpIpV2_CommitIpv4TxBuf(uint8_t ctrlIdx, const uint8_t *dstMac,
                                       const TcpIp_IpV4CtrlConfigType *itf,
                                       TcpIp_ProtocolType protocol, uint32_t dstAddr,
                                       TcpIpV2_TxBufType *txBuf, PduLengthType ipTotalLen);
Std_ReturnType TcpIpV2_Ipv4Send(uint8_t ctrlIdx, TcpIp_ProtocolType protocol, uint32_t dstAddr, const uint8_t *payload,
                              PduLengthType len);
Std_ReturnType TcpIpV2_Ipv4SendEx(uint8_t ctrlIdx, TcpIp_ProtocolType protocol, uint32_t dstAddr,
                                  const uint8_t *payload, PduLengthType len, uint8_t ttl);
void TcpIpV2_Ipv4RxIndication(const TcpIp_IpV4CtrlConfigType *itf, const uint8_t *data, uint16_t len);
void TcpIpV2_ArpUpdateCache(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr,
                            const uint8_t *physAddr);
void TcpIpV2_ArpInit(const TcpIp_IpV4CtrlConfigType *itf);
void TcpIpV2_ArpMainFunction(void);
void TcpIpV2_ArpRxIndication(const TcpIp_IpV4CtrlConfigType *itf, const uint8_t *data, uint16_t len);
Std_ReturnType TcpIpV2_ArpResolve(const TcpIp_IpV4CtrlConfigType *itf, uint32_t ipAddr,
                                uint8_t *physAddr);
void TcpIpV2_IcmpRxIndication(const TcpIp_IpV4CtrlConfigType *itf, uint32_t srcAddr,
                            const uint8_t *data, uint16_t len);
void TcpIpV2_UdpV4RxIndication(uint32_t srcAddr, uint32_t dstAddr, const uint8_t *data, uint16_t len);
Std_ReturnType TcpIpV2_UdpV4SendTo(TcpIp_SocketIdType SocketId, TcpIp_SocketContextType *sock,
                                 const TcpIp_SockAddrType *remoteAddrPtr, const uint8_t *bufPtr,
                                 uint16_t *totalLengthPtr);
void TcpIpV2_TcpV4RxIndication(uint8_t ctrlIdx, uint32_t srcAddr, uint32_t dstAddr,
                               const uint8_t *data, uint16_t len);
void TcpIpV2_TcpV4MainFunction(void);
void TcpIpV2_TcpV4IsnInit(void);
Std_ReturnType TcpIpV2_TcpFlush(uint16_t sockIdx);
Std_ReturnType TcpIpV2_TcpV4Send(TcpIp_SocketContextType *sock, const uint8_t *bufPtr, uint32_t length);
Std_ReturnType TcpIpV2_TcpV4Connect(TcpIp_SocketContextType *sock,
                                  const TcpIp_SockAddrType *remoteAddrPtr);
Std_ReturnType TcpIpV2_TcpV4Listen(TcpIp_SocketContextType *sock, uint16_t maxChannels);
Std_ReturnType TcpIpV2_TcpV4Close(TcpIp_SocketContextType *sock, boolean abort);
void TcpIpV2_TcpV4TxConfirmation(uint16_t sockIdx, Std_ReturnType result);
void TcpIpV2_TcpV4WindowUpdate(uint16_t sockIdx);
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#endif /* TCPIPV2_PRIV_H */
