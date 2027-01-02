/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP R23-11 (Document ID 617)
 */
#ifndef TCPIP_H
#define TCPIP_H
/* ================================ [ INCLUDES  ] ============================================== */
#define STD_NO_ERRNO_H
#include "Std_Types.h"
#include "Eth.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* All TcpIp API declarations use TCPIP_API(name): TcpIpV2_##name under
 * USE_TCPIPV2, otherwise TcpIp_##name for the legacy lwIP/socket stack.
 * All constants (TCPIP_*) and types (TcpIp_*) stay identical for both stacks. */
#ifdef USE_TCPIPV2
#define TCPIP_API(name) TcpIpV2_##name
#else
#define TCPIP_API(name) TcpIp_##name
#endif

/* @SWS_TCPIP_00009 */
#define TCPIP_AF_INET ((TcpIp_DomainType)0x02)
#define TCPIP_AF_INET6 ((TcpIp_DomainType)0x1c)

#define TCPIP_IPPROTO_TCP ((TcpIp_ProtocolType)0x06u)
#define TCPIP_IPPROTO_UDP ((TcpIp_ProtocolType)0x11u)

/* Socket role stored in TcpIp_SocketContextType.Type; it selects the static
 * private context pool used by the low-RAM TcpIpV2 stack. */
#define TCPIP_SOCKET_TYPE_NONE ((TcpIp_SocketTypeType)0x00u)
#define TCPIP_SOCKET_TYPE_UDP_UNICAST ((TcpIp_SocketTypeType)0x01u)
#define TCPIP_SOCKET_TYPE_UDP_MULTICAST ((TcpIp_SocketTypeType)0x02u)
#define TCPIP_SOCKET_TYPE_TCP_LISTEN ((TcpIp_SocketTypeType)0x03u)
#define TCPIP_SOCKET_TYPE_TCP_ACCEPTED ((TcpIp_SocketTypeType)0x04u)
#define TCPIP_SOCKET_TYPE_TCP_CLIENT ((TcpIp_SocketTypeType)0x05u)

/* @SWS_TCPIP_00038 */
#define TCPIP_SOCKETID_INVALID ((TcpIp_SocketIdType)0xFFFFu)

/* @SWS_TCPIP_00133, @SWS_TCPIP_00132 */
#define TCPIP_IPADDR_ANY ((uint32_t)0x00000000u)
#define TCPIP_IP6ADDR_ANY ((uint32_t)0x00000000u)

/* @SWS_TCPIP_00134 */
#define TCPIP_PORT_ANY ((uint16_t)0x00)

/* @SWS_TCPIP_00135 */
#define TCPIP_LOCALADDRID_ANY ((TcpIp_LocalAddrIdType)0xFF)
#define TCPIP_LOCALADDRID_LOCALHOST ((TcpIp_LocalAddrIdType)0xFE)

#define TCPIP_IPV4_ADDR(b0, b1, b2, b3)                                                            \
  ((((uint32_t)b0) << 24) + (((uint32_t)b1) << 16) + (((uint32_t)b2) << 8) + b3)

/* @SWS_TCPIP_00042: development errors */
#define TCPIP_E_UNINIT 0x01
#define TCPIP_E_PARAM_POINTER 0x02
#define TCPIP_E_INV_ARG 0x03
#define TCPIP_E_NOBUFS 0x04
#define TCPIP_E_MSGSIZE 0x07
#define TCPIP_E_PROTOTYPE 0x08
#define TCPIP_E_ADDRINUSE 0x09
#define TCPIP_E_ADDRNOTAVAIL 0x0A
#define TCPIP_E_ISCONN 0x0B
#define TCPIP_E_NOTCONN 0x0C
#define TCPIP_E_NOPROTOOPT 0x0D
#define TCPIP_E_AFNOSUPPORT 0x0E
#define TCPIP_E_INIT_FAILED 0x0F

/* @SWS_TCPIP_00255: runtime errors (Det_ReportRuntimeError) */
#define TCPIP_E_TIMEDOUT 0x01
#define TCPIP_E_CONNREFUSED 0x02
#define TCPIP_E_HOSTUNREACH 0x03
#define TCPIP_E_PACKETTOBIG 0x04
#define TCPIP_E_DADCONFLICT 0x05

/* @SWS_TCPIP_00126: TcpIp_ParamIdType */
#define TCPIP_PARAMID_TCP_RXWND_MAX 0x00
#define TCPIP_PARAMID_FRAMEPRIO 0x01
#define TCPIP_PARAMID_TCP_NAGLE 0x02
#define TCPIP_PARAMID_TCP_KEEPALIVE 0x03
#define TCPIP_PARAMID_TTL 0x04
#define TCPIP_PARAMID_TCP_KEEPALIVE_TIME 0x05
#define TCPIP_PARAMID_TCP_KEEPALIVE_PROBES_MAX 0x06
#define TCPIP_PARAMID_TCP_KEEPALIVE_INTERVAL 0x07
#define TCPIP_PARAMID_TCP_OPTIONFILTER 0x08
#define TCPIP_PARAMID_PATHMTU_ENABLE 0x09
#define TCPIP_PARAMID_FLOWLABEL 0x0a
#define TCPIP_PARAMID_DSCP 0x0b
#define TCPIP_PARAMID_UDP_CHECKSUM 0x0c
#define TCPIP_PARAMID_TLS_CONNECTION_ASSIGNMENT 0x0d
#define TCPIP_PARAMID_TCP_RETRANSMIT_TIMEOUT 0x0e
#define TCPIP_PARAMID_VENDOR_SPECIFIC 0x80

/* @SWS_TCPIP_91010: TcpIp_MeasurementIdxType */
#define TCPIP_MEAS_DROP_TCP 0x01
#define TCPIP_MEAS_DROP_UDP 0x02
#define TCPIP_MEAS_DROP_IPV4 0x03
#define TCPIP_MEAS_DROP_IPV6 0x04
#define TCPIP_MEAS_ALL 0xFF

/* @SWS_TCPIP_91004 / @SWS_TCPIP_91003 */
#define TCPIP_ARP_ENTRY_STATIC 0x00
#define TCPIP_ARP_ENTRY_VALID 0x01
#define TCPIP_ARP_ENTRY_STALE 0x02
#define TCPIP_NDP_ENTRY_STATIC 0x00
#define TCPIP_NDP_ENTRY_VALID 0x01
#define TCPIP_NDP_ENTRY_STALE 0x02

#define TCPIP_E_NOSPACE ((Std_ReturnType)0x10)
/* ================================ [ TYPES     ] ============================================== */
/* @SWS_TCPIP_00038 */
typedef uint16_t TcpIp_SocketIdType;

/* @SWS_TCPIP_00030 */
typedef uint8_t TcpIp_LocalAddrIdType;

/* @SWS_TCPIP_00009 */
typedef uint16_t TcpIp_DomainType;

/* @SWS_TCPIP_00010 */
typedef uint8_t TcpIp_ProtocolType;

/* Socket role tag for TcpIpV2 static private context pools. */
typedef uint8_t TcpIp_SocketTypeType;

/* @SWS_TCPIP_00012 */
typedef struct {
  TcpIp_DomainType Domain;
  uint16_t Port;
  uint8_t Addr[4]; /* NOTE: IPv4 only */
} TcpIp_SockAddrType;

/* @SWS_TCPIP_00013 */
typedef struct {
  TcpIp_DomainType Domain;
  uint16_t Port;
  uint32_t Addr[1]; /* IPv4 address in network byte order */
} TcpIp_SockAddrInetType;

/* @SWS_TCPIP_00014 */
typedef struct {
  TcpIp_DomainType Domain;
  uint16_t Port;
  uint32_t Addr[4];
} TcpIp_SockAddrInet6Type;

/* @SWS_TCPIP_00065 */
typedef enum {
  TCPIP_IPADDR_ASSIGNMENT_STATIC,
  TCPIP_IPADDR_ASSIGNMENT_LINKLOCAL_DOIP,
  TCPIP_IPADDR_ASSIGNMENT_DHCP,
  TCPIP_IPADDR_ASSIGNMENT_LINKLOCAL,
  TCPIP_IPADDR_ASSIGNMENT_IPV6_ROUTER,
  TCPIP_IPADDR_ASSIGNMENT_ALL,
} TcpIp_IpAddrAssignmentType;

/* @SWS_TCPIP_00073 */
typedef enum {
  TCPIP_STATE_ONLINE = 0x00,
  TCPIP_STATE_ONHOLD = 0x01,
  TCPIP_STATE_OFFLINE = 0x02,
  TCPIP_STATE_STARTUP = 0x03,
  TCPIP_STATE_SHUTDOWN = 0x04,
} TcpIp_StateType;

/* @SWS_TCPIP_00082 */
typedef enum {
  TCPIP_IPADDR_STATE_ASSIGNED = 0x00,
  TCPIP_IPADDR_STATE_ONHOLD = 0x01,
  TCPIP_IPADDR_STATE_UNASSIGNED = 0x02,
} TcpIp_IpAddrStateType;

/* @SWS_TCPIP_00031 */
typedef enum {
  TCPIP_TCP_RESET = 0x01,
  TCPIP_TCP_CLOSED = 0x02,
  TCPIP_TCP_FIN_RECEIVED = 0x03,
  TCPIP_UDP_CLOSED = 0x04,
  TCPIP_TLS_HANDSHAKE_SUCCEEDED = 0x05,
} TcpIp_EventType;

/* @SWS_TCPIP_00066 */
typedef enum {
  TCPIP_E_OK = 0x00,
  TCPIP_E_NOT_OK = 0x01,
  TCPIP_E_PHYS_ADDR_MISS = 0x02,
  TCPIP_E_PENDING = 0x03,
} TcpIp_ReturnType;

/* @SWS_TCPIP_00126 */
typedef uint8_t TcpIp_ParamIdType;

/* @SWS_TCPIP_91010 */
typedef uint8_t TcpIp_MeasurementIdxType;

/* @SWS_TCPIP_91004 */
typedef struct {
  uint32_t InetAddr[1];
  uint8_t PhysAddr[6];
  uint8_t State;
} TcpIp_ArpCacheEntryType;

/* @SWS_TCPIP_91003 */
typedef struct {
  uint32_t Inet6Addr[4];
  uint8_t PhysAddr[6];
  uint8_t State;
} TcpIp_NdpCacheEntryType;

/* @SWS_TCPIP_91011 */
typedef uint16_t TcpIp_TlsConnectionIdType;
#define TCPIP_TLSCONNECTIONID_INVALID ((TcpIp_TlsConnectionIdType)0xFFFFu)

/* @SWS_TCPIP_00067 */
typedef struct TcpIp_Config_s TcpIp_ConfigType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
/* AUTOSAR TcpIp API, uniformly declared with TCPIP_API(name). */
/* @SWS_TCPIP_00002 */
void TCPIP_API(Init)(const TcpIp_ConfigType *ConfigPtr);

/* @SWS_TCPIP_00004 */
void TCPIP_API(GetVersionInfo)(Std_VersionInfoType *versioninfo);

/* @SWS_TCPIP_00018, @SWS_TCPIP_00222 */
Std_ReturnType TCPIP_API(SoAdGetSocket)(TcpIp_DomainType Domain, TcpIp_ProtocolType Protocol,
                                   TcpIp_SocketIdType *SocketIdPtr);

/* @SWS_TCPIP_00017 */
Std_ReturnType TCPIP_API(Close)(TcpIp_SocketIdType SocketId, boolean Abort);

/* @SWS_TCPIP_00015 */
Std_ReturnType TCPIP_API(Bind)(TcpIp_SocketIdType SocketId, TcpIp_LocalAddrIdType LocalAddrId,
                          uint16_t *PortPtr);

/* @SWS_TCPIP_00022 */
Std_ReturnType TCPIP_API(TcpConnect)(TcpIp_SocketIdType SocketId,
                                const TcpIp_SockAddrType *RemoteAddrPtr);

/* @SWS_TCPIP_00023 */
Std_ReturnType TCPIP_API(TcpListen)(TcpIp_SocketIdType SocketId, uint16_t MaxChannels);

/* @SWS_TCPIP_00024 */
Std_ReturnType TCPIP_API(TcpReceived)(TcpIp_SocketIdType SocketId, uint32_t Length);

/* @SWS_TCPIP_00036 */
Std_ReturnType TCPIP_API(RequestComMode)(uint8_t CtrlIdx, TcpIp_StateType State);

/* @SWS_TCPIP_00037 */
Std_ReturnType TCPIP_API(RequestIpAddrAssignment)(TcpIp_LocalAddrIdType LocalAddrId,
                                             TcpIp_IpAddrAssignmentType Type,
                                             const TcpIp_SockAddrType *LocalIpAddrPtr,
                                             uint8_t Netmask,
                                             const TcpIp_SockAddrType *DefaultRouterPtr);

/* @SWS_TCPIP_00164 */
Std_ReturnType TCPIP_API(ReleaseIpAddrAssignment)(TcpIp_LocalAddrIdType LocalAddrId);

/* @SWS_TCPIP_00086 */
Std_ReturnType TCPIP_API(ResetIpAssignment)(void);

/* @SWS_TCPIP_00035 */
Std_ReturnType TCPIP_API(IcmpTransmit)(TcpIp_LocalAddrIdType LocalIpAddrId,
                                  const TcpIp_SockAddrType *RemoteAddrPtr, uint8_t Ttl, uint8_t Type,
                                  uint8_t Code, uint16_t DataLength, const uint8_t *DataPtr);

/* @SWS_TCPIP_00187 */
Std_ReturnType TCPIP_API(IcmpV6Transmit)(TcpIp_LocalAddrIdType LocalIpAddrId,
                                    const TcpIp_SockAddrType *RemoteAddrPtr, uint8_t HopLimit,
                                    uint8_t Type, uint8_t Code, uint16_t DataLength, const uint8_t *DataPtr);

/* @SWS_TCPIP_00039 */
Std_ReturnType TCPIP_API(DhcpReadOption)(TcpIp_LocalAddrIdType LocalIpAddrId, uint8_t Option,
                                    uint8_t *DataLength, uint8_t *DataPtr);

/* @SWS_TCPIP_00188 */
Std_ReturnType TCPIP_API(DhcpV6ReadOption)(TcpIp_LocalAddrIdType LocalIpAddrId, uint16_t Option,
                                      uint16_t *DataLength, uint8_t *DataPtr);

/* @SWS_TCPIP_00040 */
Std_ReturnType TCPIP_API(DhcpWriteOption)(TcpIp_LocalAddrIdType LocalIpAddrId, uint8_t Option,
                                     uint8_t DataLength, const uint8_t *DataPtr);

/* @SWS_TCPIP_00189 */
Std_ReturnType TCPIP_API(DhcpV6WriteOption)(TcpIp_LocalAddrIdType LocalIpAddrId, uint16_t Option,
                                       uint16_t DataLength, const uint8_t *DataPtr);

/* @SWS_TCPIP_00041 */
Std_ReturnType TCPIP_API(ChangeParameter)(TcpIp_SocketIdType SocketId, TcpIp_ParamIdType ParameterId,
                                     const uint8_t *ParameterValue);

/* @SWS_TCPIP_00020 */
Std_ReturnType TCPIP_API(GetIpAddr)(TcpIp_LocalAddrIdType LocalAddrId, TcpIp_SockAddrType *IpAddrPtr,
                               uint8_t *NetmaskPtr, TcpIp_SockAddrType *DefaultRouterPtr);

/* @SWS_TCPIP_00021 */
Std_ReturnType TCPIP_API(GetPhysAddr)(TcpIp_LocalAddrIdType LocalAddrId, uint8_t *PhysAddrPtr);

/* @SWS_TCPIP_00083 */
TcpIp_ReturnType TCPIP_API(GetRemotePhysAddr)(uint8_t CtrlIdx, const TcpIp_SockAddrType *IpAddrPtr,
                                         uint8_t *PhysAddrPtr, boolean initRes);

/* @SWS_TCPIP_00084 */
Std_ReturnType TCPIP_API(GetCtrlIdx)(TcpIp_LocalAddrIdType LocalAddrId, uint8_t *CtrlIdxPtr);

/* @SWS_TCPIP_00155 / @SWS_TCPIP_00156 */
Std_ReturnType TCPIP_API(GetArpCacheEntries)(uint8_t ctrlIdx, uint32_t *numberOfElements,
                                        TcpIp_ArpCacheEntryType *entryListPtr);
Std_ReturnType TCPIP_API(GetNdpCacheEntries)(uint8_t ctrlIdx, uint32_t *numberOfElements,
                                        TcpIp_NdpCacheEntryType *entryListPtr);

/* @SWS_TCPIP_91009 */
Std_ReturnType TCPIP_API(GetAndResetMeasurementData)(TcpIp_MeasurementIdxType MeasurementIdx,
                                                boolean MeasurementResetNeeded,
                                                uint32_t *MeasurementDataPtr);

/* @SWS_TCPIP_00093 */
TcpIp_ReturnType TCPIP_API(IsConnectionReady)(TcpIp_SocketIdType SocketId,
                                         const TcpIp_SockAddrType *RemoteAddrPtr);

/* @SWS_TCPIP_00033 */
Std_ReturnType TCPIP_API(UdpTransmit)(TcpIp_SocketIdType SocketId, const uint8_t *DataPtr,
                                 const TcpIp_SockAddrType *RemoteAddrPtr, uint16_t TotalLength);

/* @SWS_TCPIP_00034 */
Std_ReturnType TCPIP_API(TcpTransmit)(TcpIp_SocketIdType SocketId, const uint8_t *DataPtr,
                                 uint32_t AvailableLength, boolean ForceRetrieve);

/* EthIf always binds to these fixed V2-shaped callbacks; the legacy stack
 * provides weak no-op aliases so the same EthIf object links against either
 * stack. Kept outside TCPIP_API to avoid duplicate declarations under
 * USE_TCPIPV2. */
/* @SWS_TCPIP_00029 */
void TcpIpV2_RxIndication(uint8_t CtrlIdx, Eth_FrameType FrameType, boolean IsBroadcast,
                          const uint8_t *PhysAddrPtr, const uint8_t *DataPtr, uint16_t LenByte);
/* @SWS_EthIf_00255 */
void TcpIpV2_TxConfirmation(uint8_t CtrlIdx, Eth_BufIdxType BufIdx, Std_ReturnType Result);

/* @SWS_TCPIP_00026 */
void TCPIP_API(MainFunction)(void);

/* Link state helper, selected by USE_TCPIPV2 (TcpIpV2_IsLinkedUp / TcpIp_IsLinkedUp). */
boolean TCPIP_API(IsLinkedUp)(void);

/* V1-only BSD-like socket helpers of the lwIP/socket stack (used by SoAd and
 * the host simulators). Also declared via TCPIP_API for uniform naming; these
 * have no TcpIpV2 counterpart. */
Std_ReturnType TCPIP_API(GetAdapterAddress)(uint32_t number, TcpIp_SockAddrType *addr);
Std_ReturnType TCPIP_API(SetupAddrFrom)(TcpIp_SockAddrType *remoteAddrPtr, uint32_t ipv4Addr,
                                        uint16_t port);
uint32_t TCPIP_API(InetAddr)(const char *ip);
Std_ReturnType TCPIP_API(GetLocalAddr)(TcpIp_SocketIdType socketId, TcpIp_SockAddrType *addr);
TcpIp_SocketIdType TCPIP_API(Create)(TcpIp_ProtocolType protocol);
Std_ReturnType TCPIP_API(SetNonBlock)(TcpIp_SocketIdType socketId, boolean nonBlocked);
Std_ReturnType TCPIP_API(SetTimeout)(TcpIp_SocketIdType socketId, uint32_t timeoutMs);
Std_ReturnType TCPIP_API(AddToMulticast)(TcpIp_SocketIdType socketId,
                                         TcpIp_SockAddrType *ipv4Addr);
Std_ReturnType TCPIP_API(SetMulticastIF)(TcpIp_SocketIdType socketId,
                                         TcpIp_LocalAddrIdType localAddrId);
Std_ReturnType TCPIP_API(TcpAccept)(TcpIp_SocketIdType socketId,
                                    TcpIp_SocketIdType *acceptSock,
                                    TcpIp_SockAddrType *remoteAddrPtr);
Std_ReturnType TCPIP_API(IsTcpStatusOK)(TcpIp_SocketIdType socketId);
Std_ReturnType TCPIP_API(Recv)(TcpIp_SocketIdType socketId, uint8_t *bufPtr,
                               uint32_t *length /* InOut */);
Std_ReturnType TCPIP_API(RecvFrom)(TcpIp_SocketIdType socketId,
                                   TcpIp_SockAddrType *remoteAddrPtr,
                                   uint8_t *bufPtr, uint32_t *length /* InOut */);
Std_ReturnType TCPIP_API(SendTo)(TcpIp_SocketIdType socketId,
                                 const TcpIp_SockAddrType *remoteAddrPtr,
                                 const uint8_t *bufPtr, uint32_t length);
Std_ReturnType TCPIP_API(Send)(TcpIp_SocketIdType socketId, const uint8_t *bufPtr,
                               uint32_t length);
Std_ReturnType TCPIP_API(TcpKeepAlive)(TcpIp_SocketIdType socketId, uint32_t idel,
                                       uint32_t interval, uint32_t count);
uint16_t TCPIP_API(Tell)(TcpIp_SocketIdType socketId);
#ifdef __cplusplus
}
#endif
#endif /* TCPIP_H */
