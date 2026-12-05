/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2024 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of a Transport Layer for SAE J1939 AUTOSAR CP R23-11
 */
#ifndef J1939_TP_PRIV_H
#define J1939_TP_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "ComStack_Types.h"
#include "J1939Tp.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ================================ [ MACROS    ] ============================================== */
#ifndef DET_THIS_MODULE_ID
#define DET_THIS_MODULE_ID MODULE_ID_J1939TP
#endif

#define J1939TP_PACKET_CM ((J1939Tp_PacketType)0)
#define J1939TP_PACKET_DT ((J1939Tp_PacketType)1)
#define J1939TP_PACKET_DIRECT ((J1939Tp_PacketType)2)

#define J1939TP_RX_CHANNEL ((J1939Tp_ChannelTypeType)0)
#define J1939TP_TX_CHANNEL ((J1939Tp_ChannelTypeType)1)

/* J1939 transport protocol type BAM (Broadcast Announce Message).
 * This protocol uses two N-PDUs: The CmNPdu and the DtNPdu */
#define J1939TP_PROTOCOL_BAM ((J1939Tp_ProtocolType)0)

/* J1939 transport protocol type CMDT (Connection Mode Data Transfer).
 * This protocol uses three N-PDUs: The CmNPdu, the DtNPdu, and the FcNPdu. */
#define J1939TP_PROTOCOL_CMDT ((J1939Tp_ProtocolType)1)
/* ================================ [ TYPES     ] ============================================== */
typedef uint8_t J1939Tp_ChannelTypeType;

typedef uint8_t J1939Tp_ProtocolType;

typedef struct {
  uint32_t PgPGN;
  PduIdType PduR_RxPduId;
} J1939Tp_RxPgType;

typedef struct {
  PduInfoType PduInfo;
  uint32_t NextSN;
  PduLengthType TpSduLength;
  uint16_t PgIndex;
  uint16_t Timer;
  uint8_t MaxPacketsPerBlock;
  uint8_t NumPacketsThisBlock;
  uint8_t State;
  /* session was opened by a BAM announce message: the responder shall never
   * transmit CTS or EOMA in a BAM session (SAE J1939-21 5.10.2.4, J1939-22
   * 6.6.3.6) */
  boolean BamMode;
} J1939Tp_RxChannelContextType;

/* @ECUC_J1939Tp_00053 */
typedef struct {
  J1939Tp_RxChannelContextType *Context;
  uint8_t *Data; /* data buffer to TP frame transmission */

  const J1939Tp_RxPgType *RxPgs;
  uint16_t NumOfRxPgs;

  PduIdType CanIf_TxCmNPdu;

  uint16_t Tr;
  uint16_t T1;
  uint16_t T2;
  uint16_t T3;
  uint16_t T4;

  J1939Tp_ProtocolType RxProtocol;

  /* 0 ~ 253, Destination address (DA) of this channel. This parameter is only required for channels
   * with fixed DA which use N-PDUs with MetaData containing the DA. */
  // uint8_t RxDa;

  /* 0 .. 253, Source address (SA) of this channel. This parameter is only required for channels
   * with fixed SA which use N-PDUs with MetaData containing the SA. */
  // uint8_t RxSa;

  /* Number of TP.DT frames the receiving J1939Tp module allows the sender to send before waiting
   * for another TP.CM_CTS. This parameter is transmitted in the TP.CM_CTS frame, and is thus only
   * relevant for reception of messages via CMDT. When J1939TpRxDynamicBlockCalculation is enabled,
   * this parameter specifies a maximum for the calculated value. For further details on this
   * parameter value see SAE J1939/21. */
  uint8_t RxPacketsPerBlock;

  uint8_t LinkLayerDataLength;
  uint8_t S;      /* FD session */
  uint8_t ADType; /* Assurance Data Type  */
  uint8_t Padding;

  /* Enable receive cancellation using the API J1939Tp_CancelReceive() for this channel. */
  // boolean RxCancellationSupport;

  /* Enable dynamic calculation of "number of packets that can be sent" value in TP.CM_CTS, based on
   * the size of buffers in upper layers reported via StartOfReception and PduR_J1939TpCopyRxData.
   */
  // boolean RxDynamicBlockCalculation;
} J1939Tp_RxChannelType;

/* One shared context per Tx channel. It owns the single in-flight transfer;
 * PgIndex identifies the exact PG currently being sent, so resend and
 * confirmation never have to guess which N-SDU started it. */
typedef struct {
  PduInfoType PduInfo;
  uint32_t NextSN;
  PduLengthType TpSduLength;
  uint16_t PgIndex;
  uint16_t Timer;
  uint8_t NumPacketsToSend;
  uint8_t State;
} J1939Tp_TxChannelContextType;

typedef struct {
  uint32_t PgPGN;
  PduIdType PduR_TxPduId;
  PduIdType CanIf_TxDirectNPdu;
} J1939Tp_TxPgType;

typedef struct {
  PduIdType Channel;
  uint16_t PgIndex;
} J1939Tp_TxNSduType;

/* @ECUC_J1939Tp_00059 */
typedef struct {
  J1939Tp_TxChannelContextType *Context;
  uint8_t *Data; /* data buffer to TP frame transmission */

  const J1939Tp_TxPgType *TxPgs;
  uint16_t NumOfTxPgs;

  PduIdType CanIf_TxCmNPdu;
  PduIdType CanIf_TxDtNPdu;

  /* @SWS_J1939Tp_00234 */
  uint16_t STMin;
  uint16_t Tr;
  uint16_t T1;
  uint16_t T2;
  uint16_t T3;
  uint16_t T4;
  uint16_t T5;

  J1939Tp_ProtocolType TxProtocol;

  /* Destination address (DA) of this channel. This parameter is only required for channels with
   * fixed DA which use N-PDUs with MetaData containing the DA. */
  // uint8_t TxDa;

  /* Source address (SA) of this channel. This parameter is only required for channels with fixed SA
   * which use N-PDUs with MetaData containing the SA. */
  // uint8_t TxSa;

  /* Maximum number of TP.DT frames the transmitting J1939Tp module is ready to send before waiting
   * for another TP.CM_CTS. This parameter is transmitted in the TP.CM_RTS frame, and is thus only
   * relevant for transmission of messages via CMDT. When J1939TpTxDynamicBlockCalculation is
   * enabled, this parameter specifies a maximum for the calculated value. For further details on
   * this parameter value see SAE J1939/21. */
  uint8_t TxMaxPacketsPerBlock;

  uint8_t LinkLayerDataLength;
  uint8_t S;      /* FD session */
  uint8_t ADType; /* Assurance Data Type  */
  uint8_t Padding;

  /* Enable transmit cancellation using the API J1939Tp_CancelTransmit() for this channel. */
  // boolean TxCancellationSupport;

  /* Enable dynamic calculation of "maximum number of packets that can be sent" value in TP.CM_RTS,
   * based on the available amount of data in upper layers reported via PduR_ J1939TpCopyTxData. */
  // boolean TxDynamicBlockCalculation;
} J1939Tp_TxChannelType;

typedef uint8_t J1939Tp_PacketType;

typedef struct {
  uint16_t RxChannel;
  uint16_t PgIndex; /* DIRECT: index into RxPgs of that channel */
  J1939Tp_PacketType PacketType;
} J1939Tp_RxPduInfoType;

typedef struct {
  uint16_t TxChannel;
  uint16_t NSduIndex; /* DIRECT: index into TxNSdus of the in-flight PG */
  J1939Tp_PacketType PacketType;
} J1939Tp_TxPduInfoType;

typedef struct {
  union {
    const void *PduInfo;
    const J1939Tp_RxPduInfoType *RxPduInfo;
    const J1939Tp_TxPduInfoType *TxPduInfo;
  };
  J1939Tp_ChannelTypeType ChannelType;
} J1939Tp_PduInfoType;

struct J1939Tp_Config_s {
  const J1939Tp_RxChannelType *RxChannels;
  const J1939Tp_TxChannelType *TxChannels;
  const J1939Tp_TxNSduType *TxNSdus;
  const J1939Tp_PduInfoType *RxPduInfos;
  const J1939Tp_PduInfoType *TxPduInfos;
  uint16_t NumOfRxChannels;
  uint16_t NumOfTxChannels;
  uint16_t NumOfTxNSdus;
  uint16_t NumOfRxPduInfos;
  uint16_t NumOfTxPduInfos;
};
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#ifdef __cplusplus
}
#endif
#endif /* J1939_TP_PRIV_H */
