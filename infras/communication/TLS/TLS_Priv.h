/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2025 Parai Wang <parai@foxmail.com>
 */
#ifndef TLS_PRIV_H
#define TLS_PRIV_H
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Types.h"
#include "SoAd.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509.h"
#include "mbedtls/ssl.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/error.h"
#include "mbedtls/debug.h"
#if defined(MBEDTLS_SSL_CACHE_C)
#include "mbedtls/ssl_cache.h"
#endif
/* ================================ [ MACROS    ] ============================================== */
#define TLS_SERVER_IDLE ((TLS_ServerStateType)0)
#define TLS_SERVER_HANDSHAKE ((TLS_ServerStateType)1)
#define TLS_SERVER_READY ((TLS_ServerStateType)2)

/* Single in-flight ciphertext TX state machine, orthogonal to the session
 * State above. DRAIN states mean mbedtls still holds output to flush; WAIT_ACK
 * states mean one SoAd IF TX is in flight with no output tail, WAIT_DRAIN
 * states mean one SoAd IF TX is in flight with an output tail still pending.
 * PULL_* states additionally track an active upper-layer TP pull response so
 * that completion/cancellation can drive TpTxConfirmation(). */
#define TLS_TX_IDLE ((TLS_TxStateType)0)            /* no output in flight */
#define TLS_TX_DRAIN ((TLS_TxStateType)1)           /* output tail pending, no SoAd TX */
#define TLS_TX_WAIT_ACK ((TLS_TxStateType)2)        /* one SoAd TX in flight, no tail */
#define TLS_TX_WAIT_DRAIN ((TLS_TxStateType)3)      /* one SoAd TX in flight, tail pending */
#define TLS_TX_PULL ((TLS_TxStateType)4)            /* upper TP pull active, ready to pull */
#define TLS_TX_PULL_DRAIN ((TLS_TxStateType)5)      /* pull active, tail pending */
#define TLS_TX_PULL_WAIT_ACK ((TLS_TxStateType)6)   /* pull active, one SoAd TX in flight */
#define TLS_TX_PULL_WAIT_DRAIN ((TLS_TxStateType)7) /* pull active, TX in flight + tail */

#ifndef TLS_HEADER_MAX_LEN
/* Lower-layer framing of the upper-layer protocol header (DoIP). */
#define TLS_HEADER_MAX_LEN 8u
#endif
#define TLS_RX_HEADER 0u
#define TLS_RX_MESSAGE 1u
#ifndef TLS_RX_RING_SIZE
#define TLS_RX_RING_SIZE 2048u
#endif
#ifndef TLS_TX_CHUNK_SIZE
/* 480B plaintext + at most ~48B TLS record overhead <= TCPIP_TCP_TX_BUFFER_SIZE (560B) */
#define TLS_TX_CHUNK_SIZE 480u
#endif
#ifndef TLS_IF_TX_CHUNK_SIZE
/* Single SoAd IF TCP transmit is bounded by one TcpIp TxBuffer (560B default). */
#define TLS_IF_TX_CHUNK_SIZE 512u
#endif
/* ================================ [ TYPES     ] ============================================== */
typedef uint8_t TLS_ServerStateType;
typedef uint8_t TLS_TxStateType;
typedef void (*TLS_SoConModeChgNotificationFncType)(SoAd_SoConIdType, SoAd_SoConModeType);

typedef struct {
  BufReq_ReturnType (*TpStartOfReception)(PduIdType, const PduInfoType *, PduLengthType,
                                          PduLengthType *);
  BufReq_ReturnType (*TpCopyRxData)(PduIdType, const PduInfoType *, PduLengthType *);
  void (*TpRxIndication)(PduIdType, Std_ReturnType);
  BufReq_ReturnType (*TpCopyTxData)(PduIdType, const PduInfoType *, const RetryInfoType *,
                                    PduLengthType *);
  void (*TpTxConfirmation)(PduIdType, Std_ReturnType);
} TLS_UpperLayerType;

typedef struct {
  mbedtls_entropy_context Entropy;
  mbedtls_ctr_drbg_context Ctr_drbg;
  mbedtls_ssl_context Ssl;
  mbedtls_ssl_config Conf;
  mbedtls_x509_crt Srvcert;
  mbedtls_pk_context Pkey;
#if defined(MBEDTLS_SSL_CACHE_C)
  mbedtls_ssl_cache_context Cache;
#endif
  uint16_t RxHead;
  uint16_t RxTail;
  uint16_t RxLen;
  uint16_t RxHeaderLen;
  PduLengthType RxNeed;
  TLS_TxStateType TxState;
  TLS_ServerStateType State;
  uint8_t RxFrameState;
  uint8_t RxHeader[TLS_HEADER_MAX_LEN]; /* plaintext upper-layer header */
  uint8_t RxRing[TLS_RX_RING_SIZE];     /* ciphertext pushed by SoAd IF Rx */
} TLS_ServerContextType;

typedef struct {
  TLS_ServerContextType *Context;
  const char *Name;
  const TLS_UpperLayerType *IF;
  TLS_SoConModeChgNotificationFncType SoConModeChgNotification;
  const uint8_t *ServerCerts;
  const uint8_t *CasCerts; /* Concatenation of all available CA certificates in PEM format */
  const uint8_t *ServerKey;
  uint32_t ServerCertsLen;
  uint32_t CasCertsLen;
  uint32_t ServerKeyLen;
  SoAd_SoConIdType SoConId;
  PduIdType TxPduId;      /* SoAd TxPduId */
  PduIdType RxPduId;      /* SoAd RxPduId (TLS own namespace) */
  PduIdType UpperRxPduId; /* upper layer (DoIP) RxPduId */
  PduIdType UpperTxPduId; /* upper layer (DoIP) TxPduId for TpCopyTxData/TpTxConfirmation */
  uint8_t HeaderLen;      /* plaintext upper-layer header length owned by TLS */
} TLS_ServerConfigType;

typedef struct {
  uint16_t Idx;   /* index to server or client */
  boolean Server; /* server or cleint */
} TLS_TxPduIdType;

struct TLS_Config_s {
  const TLS_ServerConfigType *Servers;
  const TLS_TxPduIdType *TxPduIds;
  uint16_t NumOfServers;
  uint16_t NumOfTxPduIds;
};
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
#endif /* TLS_PRIV_H */
