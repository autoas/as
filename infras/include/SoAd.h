/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Socket Adaptor AUTOSAR CP R23-11 (Document ID 416)
 */
#ifndef SOAD_H
#define SOAD_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "ComStack_Types.h"
#include "TcpIp.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
/* @SWS_SoAd_91010 */
#define SOAD_MEAS_DROP_TCP ((SoAd_MeasurementIdxType)0x01)
#define SOAD_MEAS_DROP_UDP ((SoAd_MeasurementIdxType)0x02)
#define SOAD_MEAS_ALL ((SoAd_MeasurementIdxType)0xFF)

/* @SWS_SoAd_00101: development errors */
#define SOAD_E_UNINIT 0x01
#define SOAD_E_PARAM_POINTER 0x02
#define SOAD_E_INV_ARG 0x03
#define SOAD_E_INV_PDUID 0x06
#define SOAD_E_INV_SOCKETID 0x07
#define SOAD_E_INIT_FAILED 0x08
#define SOAD_E_INV_METADATA 0x09

/* @SWS_SoAd_00759: runtime errors */
#define SOAD_E_NOBUFS 0x04
#define SOAD_E_INV_PDUHEADER_ID 0x05
#define SOAD_E_TCP_AUTOCONNECT_FAILED 0x10

/* PDU Header (SWS_SoAd_00198) */
#define SOAD_PDU_HEADER_LENGTH 8u
/* ================================ [ TYPES     ] ============================================== */
/* @SWS_SoAd_00518 */
typedef uint16 SoAd_SoConIdType;
#define SOAD_SOCONID_INVALID ((SoAd_SoConIdType)0xFFFFu)

/* @SWS_SoAd_00512 */
typedef uint8_t SoAd_SoConModeType;
#define SOAD_SOCON_ONLINE ((SoAd_SoConModeType)0x00u)
#define SOAD_SOCON_RECONNECT ((SoAd_SoConModeType)0x01u)
#define SOAD_SOCON_OFFLINE ((SoAd_SoConModeType)0x02u)

/* @SWS_SoAd_00519 */
typedef uint16 SoAd_RoutingGroupIdType;

/* @SWS_SoAd_91010 */
typedef uint8 SoAd_MeasurementIdxType;

/* @SWS_SoAd_00210 */
typedef struct SoAd_Config_s SoAd_ConfigType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
/* @SWS_SoAd_00096 */
void SoAd_GetVersionInfo(Std_VersionInfoType *versioninfo);

/* @SWS_SoAd_00093 */
void SoAd_Init(const SoAd_ConfigType *SoAdConfigPtr);

/* @SWS_SoAd_00091 */
Std_ReturnType SoAd_IfTransmit(PduIdType TxPduId, const PduInfoType *PduInfoPtr);

/* @SWS_SoAd_00656 */
Std_ReturnType SoAd_IfRoutingGroupTransmit(SoAd_RoutingGroupIdType id);

/* @SWS_SoAd_00711 */
Std_ReturnType SoAd_IfSpecificRoutingGroupTransmit(SoAd_RoutingGroupIdType id,
                                                   SoAd_SoConIdType SoConId);

/* @SWS_SoAd_00105 */
Std_ReturnType SoAd_TpTransmit(PduIdType TxPduId, const PduInfoType *PduInfoPtr);

/* @SWS_SoAd_00522 */
Std_ReturnType SoAd_TpCancelTransmit(PduIdType TxPduId);

/* @SWS_SoAd_00521 */
Std_ReturnType SoAd_TpCancelReceive(PduIdType RxPduId);

/* @SWS_SoAd_00509 */
Std_ReturnType SoAd_GetSoConId(PduIdType TxPduId, SoAd_SoConIdType *SoConIdPtr);

/* @SWS_SoAd_00510 */
Std_ReturnType SoAd_OpenSoCon(SoAd_SoConIdType SoConId);

/* @SWS_SoAd_00511 */
Std_ReturnType SoAd_CloseSoCon(SoAd_SoConIdType SoConId, boolean abort);

/* @SWS_SoAd_91001 */
void SoAd_GetSoConMode(SoAd_SoConIdType SoConId, SoAd_SoConModeType *ModePtr);

/* @SWS_SoAd_00520 */
Std_ReturnType SoAd_RequestIpAddrAssignment(SoAd_SoConIdType SoConId,
                                            TcpIp_IpAddrAssignmentType Type,
                                            const TcpIp_SockAddrType *LocalIpAddrPtr,
                                            uint8 Netmask,
                                            const TcpIp_SockAddrType *DefaultRouterPtr);

/* @SWS_SoAd_00536 */
Std_ReturnType SoAd_ReleaseIpAddrAssignment(SoAd_SoConIdType SoConId);

/* @SWS_SoAd_00506 */
Std_ReturnType SoAd_GetLocalAddr(SoAd_SoConIdType SoConId, TcpIp_SockAddrType *LocalAddrPtr,
                                 uint8_t *NetmaskPtr, TcpIp_SockAddrType *DefaultRouterPtr);

/* @SWS_SoAd_00507 */
Std_ReturnType SoAd_GetPhysAddr(SoAd_SoConIdType SoConId, uint8_t *PhysAddrPtr);

/* @SWS_SoAd_00655 */
Std_ReturnType SoAd_GetRemoteAddr(SoAd_SoConIdType SoConId, TcpIp_SockAddrType *IpAddrPtr);

/* @SWS_SoAd_00098 */
Std_ReturnType SoAd_EnableRouting(SoAd_RoutingGroupIdType id);

/* @SWS_SoAd_00714 */
Std_ReturnType SoAd_EnableSpecificRouting(SoAd_RoutingGroupIdType id, SoAd_SoConIdType SoConId);

/* @SWS_SoAd_00099 */
Std_ReturnType SoAd_DisableRouting(SoAd_RoutingGroupIdType id);

/* @SWS_SoAd_00715 */
Std_ReturnType SoAd_DisableSpecificRouting(SoAd_RoutingGroupIdType id, SoAd_SoConIdType SoConId);

/* @SWS_SoAd_00515 */
Std_ReturnType SoAd_SetRemoteAddr(SoAd_SoConIdType SoConId,
                                  const TcpIp_SockAddrType *RemoteAddrPtr);

/* @SWS_SoAd_00716 */
Std_ReturnType SoAd_SetUniqueRemoteAddr(SoAd_SoConIdType SoConId,
                                        const TcpIp_SockAddrType *RemoteAddrPtr,
                                        SoAd_SoConIdType *AssignedSoConIdPtr);

/* @SWS_SoAd_00717 */
void SoAd_ReleaseRemoteAddr(SoAd_SoConIdType SoConId);

/* @SWS_SoAd_00523 */
Std_ReturnType SoAd_TpChangeParameter(PduIdType id, TPParameterType parameter, uint16 value);

/* @SWS_SoAd_00517 */
Std_ReturnType SoAd_ReadDhcpHostNameOption(SoAd_SoConIdType SoConId, uint8 *length, uint8 *data);

/* @SWS_SoAd_00518 */
Std_ReturnType SoAd_WriteDhcpHostNameOption(SoAd_SoConIdType SoConId, uint8 length,
                                            const uint8 *data);

/* @SWS_SoAd_91009 */
Std_ReturnType SoAd_GetAndResetMeasurementData(SoAd_MeasurementIdxType MeasurementIdx,
                                               boolean MeasurementResetNeeded,
                                               uint32 *MeasurementDataPtr);

/* @SWS_SoAd_00647 */
TcpIp_ReturnType SoAd_IsConnectionReady(SoAd_SoConIdType SoConId,
                                        const TcpIp_SockAddrType *RemoteAddrPtr);

/* @SWS_SoAd_00121 */
void SoAd_MainFunction(void);

/* TcpIp -> SoAd callbacks (8.4) */
/* @SWS_SoAd_00524 */
void SoAd_RxIndication(TcpIp_SocketIdType SocketId, const TcpIp_SockAddrType *RemoteAddrPtr,
                       const uint8 *BufPtr, uint16 Length);
/* @SWS_SoAd_00525 */
BufReq_ReturnType SoAd_CopyTxData(TcpIp_SocketIdType SocketId, uint8 *BufPtr,
                                  PduLengthType *BufLengthPtr);
/* @SWS_SoAd_00526 */
void SoAd_TxConfirmation(TcpIp_SocketIdType SocketId, uint16 Length);
/* @SWS_SoAd_00527 */
Std_ReturnType SoAd_TcpAccepted(TcpIp_SocketIdType SocketId,
                                TcpIp_SocketIdType SocketIdConnected,
                                const TcpIp_SockAddrType *RemoteAddrPtr);
/* @SWS_SoAd_00528 */
void SoAd_TcpConnected(TcpIp_SocketIdType SocketId);
/* @SWS_SoAd_00529 */
void SoAd_TcpIpEvent(TcpIp_SocketIdType SocketId, TcpIp_EventType Event);
/* @SWS_SoAd_00530 */
void SoAd_LocalIpAddrAssignmentChg(TcpIp_LocalAddrIdType IpAddrId, TcpIp_IpAddrStateType State);

#ifndef USE_TCPIPV2
/* Legacy non-AUTOSAR helpers used by the lwIP-based SoAd. */
Std_ReturnType SoAd_TakeControl(SoAd_SoConIdType soConId);
Std_ReturnType SoAd_SetNonBlock(SoAd_SoConIdType soConId, boolean nonBlocked);
Std_ReturnType SoAd_SetTimeout(SoAd_SoConIdType soConId, uint32_t timeoutMs);
Std_ReturnType SoAd_ControlRecv(SoAd_SoConIdType soConId, uint8_t *data, uint32_t *length);
#endif
#ifdef __cplusplus
}
#endif
#endif /* SOAD_H */
