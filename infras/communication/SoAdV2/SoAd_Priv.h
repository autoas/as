/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of Socket Adaptor AUTOSAR CP R23-11 (Document ID 416)
 */
#ifndef SOAD_PRIV_H
#define SOAD_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "SoAd.h"
#include "SoAdV2_Cfg.h"
#include "Modules.h"
#include "SchM_SoAd.h"
/* Define module ID before including Det.h so DET_VALIDATE is active. */
#define DET_THIS_MODULE_ID MODULE_ID_SOAD
#include "Det.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_SOAD 0
#define AS_LOG_SOADE 2

#define SOAD_SID_GET_VERSION_INFO 0x02u
#define SOAD_SID_INIT 0x01u
#define SOAD_SID_IF_TRANSMIT 0x49u
#define SOAD_SID_IF_ROUTING_GROUP_TRANSMIT 0x1Du
#define SOAD_SID_IF_SPECIFIC_ROUTING_GROUP_TRANSMIT 0x1Fu
#define SOAD_SID_TP_TRANSMIT 0x53u
#define SOAD_SID_TP_CANCEL_TRANSMIT 0x54u
#define SOAD_SID_TP_CANCEL_RECEIVE 0x4Cu
#define SOAD_SID_GET_SOCON_ID 0x07u
#define SOAD_SID_OPEN_SOCON 0x08u
#define SOAD_SID_CLOSE_SOCON 0x09u
#define SOAD_SID_GET_SOCON_MODE 0x22u
#define SOAD_SID_REQUEST_IP_ADDR_ASSIGNMENT 0x0Au
#define SOAD_SID_RELEASE_IP_ADDR_ASSIGNMENT 0x0Bu
#define SOAD_SID_GET_LOCAL_ADDR 0x0Cu
#define SOAD_SID_GET_PHYS_ADDR 0x0Du
#define SOAD_SID_GET_REMOTE_ADDR 0x1Cu
#define SOAD_SID_ENABLE_ROUTING 0x0Eu
#define SOAD_SID_ENABLE_SPECIFIC_ROUTING 0x20u
#define SOAD_SID_DISABLE_ROUTING 0x0Fu
#define SOAD_SID_DISABLE_SPECIFIC_ROUTING 0x21u
#define SOAD_SID_SET_REMOTE_ADDR 0x10u
#define SOAD_SID_SET_UNIQUE_REMOTE_ADDR 0x1Eu
#define SOAD_SID_RELEASE_REMOTE_ADDR 0x23u
#define SOAD_SID_TP_CHANGE_PARAMETER 0x4Bu
#define SOAD_SID_READ_DHCP_HOST_NAME_OPTION 0x1Au
#define SOAD_SID_WRITE_DHCP_HOST_NAME_OPTION 0x1Bu
#define SOAD_SID_GET_AND_RESET_MEASUREMENT_DATA 0x45u
#define SOAD_SID_IS_CONNECTION_READY 0x55u
#define SOAD_SID_RX_INDICATION 0x12u
#define SOAD_SID_COPY_TX_DATA 0x13u

#define SOAD_SID_TX_CONFIRMATION 0x14u
#define SOAD_SID_TCP_ACCEPTED 0x15u
#define SOAD_SID_TCP_CONNECTED 0x16u
#define SOAD_SID_TCPIP_EVENT 0x17u
#define SOAD_SID_LOCAL_IP_ADDR_ASSIGNMENT_CHG 0x18u
#define SOAD_SID_MAIN_FUNCTION 0x19u

#define SOAD_INVALID_PDU_ID ((PduIdType)0xFFFFu)

/* Per-SoCon staging of either the 8-byte AUTOSAR PDU header
 * (SoAdPduHeaderEnable, @SWS_SoAd_00771) or the configured HeaderLen bytes of
 * the upper-layer protocol header (DoIP/SOME-IP/SD). Only the header is staged;
 * once more than HeaderLen bytes have arrived, SoAd queries the upper layer via
 * TpCopyRxData(SduLength=0) (@SWS_DoIP_00208) and streams the rest in-place. */
#define SOAD_TCP_RX_STAGE_SIZE SOAD_HEADER_MAX_LEN

/* Open request reference count (bits 0..6, SWS_SoAd_00510/00604) and the
 * latched close-request bit (bit 7) packed into one byte. The latch is needed
 * because SWS_SoAd_00588 / 7.1.3 requires close to win over an Open that is
 * issued before MainFunction executes the close. */
#define SOAD_OPENREF_MASK 0x7Fu
#define SOAD_CLOSE_PENDING 0x80u

#define SoAdRead32(p)                                                                              \
  (((uint32_t)(p)[0] << 24) | ((uint32_t)(p)[1] << 16) | ((uint32_t)(p)[2] << 8) |                 \
   ((uint32_t)(p)[3]))
#define SoAdWrite32(p, v)                                                                          \
  do {                                                                                             \
    (p)[0] = (uint8_t)(((v) >> 24) & 0xFFu);                                                       \
    (p)[1] = (uint8_t)(((v) >> 16) & 0xFFu);                                                       \
    (p)[2] = (uint8_t)(((v) >> 8) & 0xFFu);                                                        \
    (p)[3] = (uint8_t)((v) & 0xFFu);                                                               \
  } while (0)
/* ================================ [ TYPES     ] ============================================== */
/* Scalar/pointer members are sorted by size from big to small; array members go last. */
typedef struct {
  void (*IfRxIndication)(PduIdType, const PduInfoType *);
  Std_ReturnType (*IfTriggerTransmit)(PduIdType, PduInfoType *);
  void (*IfTxConfirmation)(PduIdType, Std_ReturnType);
  BufReq_ReturnType (*TpStartOfReception)(PduIdType, const PduInfoType *, PduLengthType,
                                          PduLengthType *);
  BufReq_ReturnType (*TpCopyRxData)(PduIdType, const PduInfoType *, PduLengthType *);
  void (*TpRxIndication)(PduIdType, Std_ReturnType);
  BufReq_ReturnType (*TpCopyTxData)(PduIdType, const PduInfoType *, const RetryInfoType *,
                                    PduLengthType *);
  void (*TpTxConfirmation)(PduIdType, Std_ReturnType);
  void (*SoConModeChg)(SoAd_SoConIdType, SoAd_SoConModeType);
} SoAd_UpperLayerCallbacksType;

/* Per-SoCon settings only; group-wide properties (Protocol, TcpInitiate,
 * AutomaticSoConSetup, LocalPort, LocalAddrId, ...) live in the group config. */
typedef struct {
  uint32_t RemoteAddr;
  uint16_t RemotePort;
  uint16_t RxPduId;
  uint16_t TxPduId;
  uint16_t GroupIdx;
  boolean RemoteAddrSet;
  boolean RemotePortSet;
} SoAd_SocketConnectionConfigType;

typedef struct {
  const SoAd_UpperLayerCallbacksType *UpperLayer;
  uint32_t RemoteAddr;
  uint16_t LocalPort;
  TcpIp_DomainType Domain;
  uint16_t RoutingGroupIdx;
  uint16_t SoConBase;
  uint16_t NumOfSoCons;
  TcpIp_LocalAddrIdType LocalAddrId;
  uint8_t HeaderLen;
  TcpIp_ProtocolType Protocol;
  boolean TcpInitiate;
  boolean AutomaticSoConSetup;
  boolean MsgAcceptanceFilterEnabled;
  boolean PduHeaderEnable;
  boolean TcpImmediateTpTxConfirmation;
  boolean TpRxEnable;
} SoAd_SocketConnectionGroupConfigType;

typedef struct {
  uint32_t HeaderId;
  uint16_t TxPduId;
  uint16_t GroupIdx;
  uint16_t DestSoConId;
  uint16_t RoutingGroupIdx;
} SoAd_PduRouteConfigType;

typedef struct {
  uint16_t RxPduId;
  uint16_t SoConId;
  uint16_t GroupIdx;
} SoAd_SocketRouteConfigType;

typedef struct {
  uint16_t Id;
  boolean Enabled;
} SoAd_RoutingGroupConfigType;

/* No payload buffers in SoAd: TCP Tx is pulled directly into the EthIf Tx
 * buffer via SoAd_CopyTxData(), UDP IF Tx pulls payload from the upper layer
 * into the EthIf Tx buffer on TcpIp_UdpTransmit(), and UDP Rx is delivered
 * in-place from the EthIf Rx buffer. For TP TCP upper layers with HeaderLen,
 * SoAd stages only HeaderLen bytes in RxStage/RxStageLen, then queries the
 * upper layer with TpCopyRxData(SduLength=0) and streams payload in-place
 * according to bufferSizePtr (@SWS_DoIP_00208/00259). TpStartOfReception() is
 * called once on connect (@SWS_DoIP_00207) and TpRxIndication() once on socket
 * close (@SWS_DoIP_00200). RxExpected holds the remaining upper-layer length
 * (also used by SoAdPduHeaderEnable to bound the inner PDU payload). */
typedef struct {
  const uint8_t *TxDataPtr;
  uint32_t RemoteAddr;
  uint32_t TxRemoteAddr;
  uint32_t TxHeaderId;
  PduLengthType TxLen;
  PduLengthType RxExpected;
  PduLengthType RxLen;
  uint16_t RemotePort;
  uint16_t TxRemotePort;
  uint16_t TxPduId;
  uint16_t TxConfirmPduId;
  TcpIp_SocketIdType SocketId;
  SoAd_SoConModeType Mode;
  uint8_t OpenRefCnt;
  uint8_t TxConfirmInfo;
  uint8_t RxStageLen;
  boolean TxIsIf;
  boolean TxHeaderEnable;
  boolean TpTxWait;
  boolean RxFrameActive;
  boolean SpecificRoutingEnabled;
  boolean RxTpActive;
  uint8_t RxStage[SOAD_TCP_RX_STAGE_SIZE];
} SoAd_SocketContextType;

/* Group-wide runtime state: the shared UDP socket (SWS_SoAd_00657) or TCP
 * listen socket (SWS_SoAd_00638) is owned by the group context, not by any
 * particular SoCon. SoCon contexts only hold references to SocketId for UDP
 * shared-socket members. */
typedef struct {
  TcpIp_SocketIdType SocketId;
} SoAd_GroupContextType;

struct SoAd_Config_s {
  const SoAd_SocketConnectionConfigType *SoCons;
  SoAd_SocketContextType *Contexts;
  const SoAd_SocketConnectionGroupConfigType *Groups;
  SoAd_GroupContextType *GroupContexts;
  const SoAd_PduRouteConfigType *PduRoutes;
  const SoAd_SocketRouteConfigType *SocketRoutes;
  const SoAd_RoutingGroupConfigType *RoutingGroups;
  boolean *RoutingGroupStates;
  const uint16_t *PduIdToRouteIdxMap;
  const uint16_t *RxPduIdToSocketRouteIdxMap;
  const uint8_t *RoutingGroupHasPduRoute;
  const uint16_t *TxPduIdToSoConIdxMap;
  const uint16_t *SocketRouteNextOnRxPduId;
  uint16_t NumOfSoCons;
  uint16_t NumOfGroups;
  uint16_t NumOfPduRoutes;
  uint16_t NumOfSocketRoutes;
  uint16_t NumOfRoutingGroups;
  uint16_t PduIdMapSize;
  uint16_t RxPduIdMapSize;
};
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#endif /* SOAD_PRIV_H */
