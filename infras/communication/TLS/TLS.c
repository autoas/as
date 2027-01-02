/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2025 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "TLS.h"
#include "TLS_Cfg.h"
#include "TLS_Priv.h"
#include "Std_Debug.h"
#include <string.h>
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TLS 0
#define AS_LOG_TLSE 2
#define AS_LOG_MBEDTLS 0

#define MBEDTLS_DEBUG_LEVEL AS_LOG_LEVEL(MBEDTLS)

#ifdef TLS_USE_PB_CONFIG
#define TLS_CONFIG tlsConfig
#else
#define TLS_CONFIG (&TLS_Config)
#endif

#ifndef TLS_LOCAL_DATA_MAX_SIZE
#define TLS_LOCAL_DATA_MAX_SIZE 128u
#endif
#ifndef TLS_RX_CHUNKS_PER_CYCLE
#define TLS_RX_CHUNKS_PER_CYCLE 16u
#endif
#define TLS_EV_CYCLE 0u
#define TLS_EV_ACK_OK 1u
#define TLS_EV_ACK_ERR 2u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern const TLS_ConfigType TLS_Config;
/* ================================ [ DATAS     ] ============================================== */
#ifdef TLS_USE_PB_CONFIG
static const TLS_ConfigType *tlsConfig = NULL;
#endif
/* ================================ [ LOCALS    ] ============================================== */
static void TLS_ServerFail(const TLS_ServerConfigType *server);
static void TLS_ServerPullTx(const TLS_ServerConfigType *server);
static void TLS_ServerDispatch(const TLS_ServerConfigType *server, uint8_t event);

static boolean TLS_TxIsPull(TLS_TxStateType state) {
  return (state >= TLS_TX_PULL) ? TRUE : FALSE;
}

static boolean TLS_TxIsWaiting(TLS_TxStateType state) {
  boolean waiting = FALSE;

  if ((TLS_TX_WAIT_ACK == state) || (TLS_TX_WAIT_DRAIN == state) ||
      (TLS_TX_PULL_WAIT_ACK == state) || (TLS_TX_PULL_WAIT_DRAIN == state)) {
    waiting = TRUE;
  }

  return waiting;
}

static TLS_TxStateType TLS_TxDrainState(TLS_TxStateType state) {
  return TLS_TxIsPull(state) ? TLS_TX_PULL_DRAIN : TLS_TX_DRAIN;
}

static uint16_t TLS_RxFree(const TLS_ServerContextType *context) {
  return (uint16_t)(TLS_RX_RING_SIZE - context->RxLen);
}

static void TLS_RxPush(TLS_ServerContextType *context, const uint8_t *data, uint16_t len) {
  uint16_t i;

  for (i = 0u; i < len; i++) {
    context->RxRing[context->RxTail] = data[i];
    context->RxTail++;
    if (context->RxTail >= TLS_RX_RING_SIZE) {
      context->RxTail = 0u;
    }
  }
  context->RxLen = (uint16_t)(context->RxLen + len);
}

static uint16_t TLS_RxDrain(TLS_ServerContextType *context, uint8_t *data, uint16_t maxLen) {
  uint16_t n = (context->RxLen < maxLen) ? context->RxLen : maxLen;
  uint16_t i;

  for (i = 0u; i < n; i++) {
    data[i] = context->RxRing[context->RxHead];
    context->RxHead++;
    if (context->RxHead >= TLS_RX_RING_SIZE) {
      context->RxHead = 0u;
    }
  }
  context->RxLen = (uint16_t)(context->RxLen - n);
  return n;
}

static void TLS_RxReset(TLS_ServerContextType *context) {
  context->RxHead = 0u;
  context->RxTail = 0u;
  context->RxLen = 0u;
}

static void TLS_RxResetFrame(TLS_ServerContextType *context) {
  context->RxHeaderLen = 0u;
  context->RxNeed = 0u;
  context->RxFrameState = TLS_RX_HEADER;
}

static void TLS_Debug(void *ctx, int level, const char *file, int line, const char *str) {
  ((void)level);

  ASPRINT(TLS, ("%s:%04d: %s", file, line, str));
}

/* The sole transition point into the WAIT_* states: mbedtls BIO f_send is
 * called only from a DRAIN state, sends at most one SoAd IF ciphertext chunk,
 * and records whether mbedtls still owns an unsent tail. */
static int TLS_NetSend(void *ctx, const unsigned char *buf, size_t len) {
  int rc = MBEDTLS_ERR_SSL_WANT_WRITE;
  Std_ReturnType ret;
  PduInfoType PduInfo;
  const TLS_ServerConfigType *server = (const TLS_ServerConfigType *)ctx;
  TLS_ServerContextType *context = server->Context;
  TLS_TxStateType state = context->TxState;
  size_t chunk;
  boolean pull;

  if (FALSE == TLS_TxIsWaiting(state)) {
    chunk = (len > TLS_IF_TX_CHUNK_SIZE) ? TLS_IF_TX_CHUNK_SIZE : len;
    pull = TLS_TxIsPull(state);
    PduInfo.MetaDataPtr = NULL;
    PduInfo.SduDataPtr = (uint8_t *)buf;
    PduInfo.SduLength = (PduLengthType)chunk;

    ASHEXDUMP(TLS, ("%s send:", server->Name), buf, chunk);
    ret = SoAd_IfTransmit(server->TxPduId, &PduInfo);
    if (E_OK == ret) {
      if (len > chunk) {
        context->TxState = pull ? TLS_TX_PULL_WAIT_DRAIN : TLS_TX_WAIT_DRAIN;
      } else {
        context->TxState = pull ? TLS_TX_PULL_WAIT_ACK : TLS_TX_WAIT_ACK;
      }
      rc = (int)chunk;
    }
    ASPRINT(TLS, ("TLS_NetSend(%" PRIu64 "/%" PRIu64 ") = %d\n", chunk, len, rc));
  }

  return rc;
}

static int TLS_NetRecv(void *ctx, unsigned char *buf, size_t len) {
  const TLS_ServerConfigType *server = (const TLS_ServerConfigType *)ctx;
  TLS_ServerContextType *context = server->Context;
  uint16_t want = (len > TLS_RX_RING_SIZE) ? TLS_RX_RING_SIZE : (uint16_t)len;
  uint16_t got;
  int rc;

  got = TLS_RxDrain(context, buf, want);
  if (0u == got) {
    rc = MBEDTLS_ERR_SSL_WANT_READ;
  } else {
    ASHEXDUMP(TLS, ("%s recv:", server->Name), buf, got);
    rc = (int)got;
  }

  return rc;
}

static Std_ReturnType TLS_ServerInit(const TLS_ServerConfigType *server) {
  Std_ReturnType ret = E_OK;
  int rc;
  mbedtls_ssl_init(&server->Context->Ssl);
  mbedtls_ssl_config_init(&server->Context->Conf);
#if defined(MBEDTLS_SSL_CACHE_C)
  mbedtls_ssl_cache_init(&server->Context->Cache);
#endif
  mbedtls_x509_crt_init(&server->Context->Srvcert);
  mbedtls_pk_init(&server->Context->Pkey);
  mbedtls_entropy_init(&server->Context->Entropy);
  mbedtls_ctr_drbg_init(&server->Context->Ctr_drbg);

#if defined(MBEDTLS_USE_PSA_CRYPTO)
  {
    psa_status_t status = psa_crypto_init();
    if (status != PSA_SUCCESS) {
      ASLOG(TLSE, ("Failed to initialize PSA Crypto implementation: %d\n", (int)status));
      ret = E_NOT_OK;
    }
  }
#endif /* MBEDTLS_USE_PSA_CRYPTO */

#if defined(MBEDTLS_DEBUG_C)
  mbedtls_debug_set_threshold(MBEDTLS_DEBUG_LEVEL);
#endif

  ASLOG(TLS, ("Init TLS %s\n", server->Name));
  /*1. Seed the RNG*/
  if (E_OK == ret) {
    ASPRINT(TLS, (". Seeding the random number generator..."));
    rc = mbedtls_ctr_drbg_seed(&server->Context->Ctr_drbg, mbedtls_entropy_func,
                               &server->Context->Entropy, (const unsigned char *)server->Name,
                               strlen(server->Name));
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  ! mbedtls_ctr_drbg_seed returned %d\n", rc));
      ret = E_NOT_OK;
    } else {
      ASPRINT(TLS, (" ok\n"));
    }
  }

  /* 2. Load the certificates and private RSA key */
  if (E_OK == ret) {
    ASPRINT(TLS, (". Loading the server cert. and key..."));
    rc = mbedtls_x509_crt_parse(&server->Context->Srvcert,
                                (const unsigned char *)server->ServerCerts, server->ServerCertsLen);
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  !  mbedtls_x509_crt_parse server cert returned %d\n", rc));
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    rc = mbedtls_x509_crt_parse(&server->Context->Srvcert, (const unsigned char *)server->CasCerts,
                                server->CasCertsLen);
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  !  mbedtls_x509_crt_parse cas cert returned %d\n", rc));
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    rc = mbedtls_pk_parse_key(&server->Context->Pkey, (const unsigned char *)server->ServerKey,
                              server->ServerKeyLen, NULL, 0, mbedtls_ctr_drbg_random,
                              &server->Context->Ctr_drbg);
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  !  mbedtls_pk_parse_key returned %d\n", rc));
      ret = E_NOT_OK;
    } else {
      ASPRINT(TLS, (" ok\n"));
    }
  }

  if (E_OK == ret) {
    ASPRINT(TLS, (". Setting up the SSL data...."));
    rc = mbedtls_ssl_config_defaults(&server->Context->Conf, MBEDTLS_SSL_IS_SERVER,
                                     MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  !  mbedtls_ssl_config_defaults returned %d\n", rc));
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    mbedtls_ssl_conf_rng(&server->Context->Conf, mbedtls_ctr_drbg_random,
                         &server->Context->Ctr_drbg);
    mbedtls_ssl_conf_dbg(&server->Context->Conf, TLS_Debug, NULL);

#if defined(MBEDTLS_SSL_CACHE_C)
    mbedtls_ssl_conf_session_cache(&server->Context->Conf, &server->Context->Cache,
                                   mbedtls_ssl_cache_get, mbedtls_ssl_cache_set);
#endif

    mbedtls_ssl_conf_ca_chain(&server->Context->Conf, server->Context->Srvcert.next, NULL);
  }
  if (E_OK == ret) {
    rc = mbedtls_ssl_conf_own_cert(&server->Context->Conf, &server->Context->Srvcert,
                                   &server->Context->Pkey);
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  ! mbedtls_ssl_conf_own_cert returned %d\n\n", rc));
      ret = E_NOT_OK;
    }
  }

  if (E_OK == ret) {
    rc = mbedtls_ssl_setup(&server->Context->Ssl, &server->Context->Conf);
    if (rc != 0) {
      ASPRINT(TLS, (" failed\n  ! mbedtls_ssl_setup returned %d\n\n", rc));
      ret = E_NOT_OK;
    } else {
      ASPRINT(TLS, (" ok\n"));
    }
  }

  if (E_OK == ret) {
    mbedtls_ssl_session_reset(&server->Context->Ssl);
    mbedtls_ssl_set_bio(&server->Context->Ssl, (void *)server, TLS_NetSend, TLS_NetRecv, NULL);
    TLS_RxReset(server->Context);
    TLS_RxResetFrame(server->Context);
  }

  return ret;
}

static void TLS_ServerSwitchOnline(const TLS_ServerConfigType *server) {
  Std_ReturnType ret;
  TLS_ServerContextType *context = server->Context;

  if (TLS_SERVER_IDLE == context->State) {
    ret = TLS_ServerInit(server);
    if (E_OK == ret) {
      ASLOG(TLS, ("Server %s connected\n", server->Name));
      context->TxState = TLS_TX_IDLE;
      context->State = TLS_SERVER_HANDSHAKE;
    }
  } else {
    ASLOG(TLSE, ("Server %s in wrong state %u, reset\n", server->Name, context->State));
    mbedtls_ssl_session_reset(&context->Ssl);
    TLS_RxReset(context);
    TLS_RxResetFrame(context);
    context->TxState = TLS_TX_IDLE;
    context->State = TLS_SERVER_HANDSHAKE;
  }
}

static void TLS_ServerDeinit(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;

  /* SoAd may deliver OFFLINE reentrantly while aborting a socket. */
  if (TLS_SERVER_IDLE != context->State) {
    mbedtls_x509_crt_free(&context->Srvcert);
    mbedtls_pk_free(&context->Pkey);
    mbedtls_ssl_free(&context->Ssl);
    mbedtls_ssl_config_free(&context->Conf);
#if defined(MBEDTLS_SSL_CACHE_C)
    mbedtls_ssl_cache_free(&context->Cache);
#endif
    mbedtls_ctr_drbg_free(&context->Ctr_drbg);
    mbedtls_entropy_free(&context->Entropy);
    TLS_RxReset(context);
    TLS_RxResetFrame(context);
    context->TxState = TLS_TX_IDLE;
    context->State = TLS_SERVER_IDLE;
  }
}

/* Common teardown for OFFLINE indication and fatal errors: upper TP callbacks
 * are decided solely by the current session and TX state. */
static void TLS_ServerStop(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;

  if (TRUE == TLS_TxIsPull(context->TxState)) {
    server->IF->TpTxConfirmation(server->UpperTxPduId, E_NOT_OK);
  }
  /* @SWS_DoIP_00200: TpRxIndication is connection-level, once on close. */
  if (TLS_SERVER_READY == context->State) {
    server->IF->TpRxIndication(server->UpperRxPduId, E_NOT_OK);
  }
  TLS_ServerDeinit(server);
}

static void TLS_ServerFail(const TLS_ServerConfigType *server) {
  ASLOG(TLSE, ("%s: fatal error, close\n", server->Name));
  TLS_ServerStop(server);
  (void)SoAd_CloseSoCon(server->SoConId, TRUE);
  server->SoConModeChgNotification(server->SoConId, SOAD_SOCON_OFFLINE);
}

static void TLS_ServerSoConModeChg(const TLS_ServerConfigType *server, SoAd_SoConModeType mode) {
  if (SOAD_SOCON_ONLINE == mode) {
    TLS_ServerSwitchOnline(server);
  } else {
    TLS_ServerStop(server);
  }
}

/* Enter READY after handshake: call TpStartOfReception(TpSduLength=0) once for
 * the whole TLS session (@SWS_SoAd_00595, @SWS_DoIP_00207). */
static void TLS_ServerStartRx(const TLS_ServerConfigType *server) {
  PduLengthType available = 0u;
  BufReq_ReturnType bufRet = BUFREQ_E_NOT_OK;
  TLS_ServerContextType *context = server->Context;

  server->SoConModeChgNotification(server->SoConId, SOAD_SOCON_ONLINE);
  if ((NULL != server->IF) && (NULL != server->IF->TpStartOfReception)) {
    bufRet = server->IF->TpStartOfReception(server->UpperRxPduId, NULL, 0u, &available);
  }
  if (BUFREQ_OK == bufRet) {
    TLS_RxResetFrame(context);
    context->State = TLS_SERVER_READY;
  } else {
    TLS_ServerFail(server);
  }
}

static void TLS_ServerHandShake(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;
  int rc;

  context->TxState = TLS_TX_DRAIN;
  rc = mbedtls_ssl_handshake(&context->Ssl);
  if (0 == rc) {
    context->TxState = TLS_TX_IDLE;
    TLS_ServerStartRx(server);
  } else if ((rc != MBEDTLS_ERR_SSL_WANT_READ) && (rc != MBEDTLS_ERR_SSL_WANT_WRITE)) {
    ASLOG(TLSE, ("mbedtls_ssl_handshake returned %d\n", rc));
    TLS_ServerFail(server);
  } else {
    /* TLS_NetSend() has set the WAIT_* state or left DRAIN on SoAd busy. */
  }
}

/* Lower-layer HeaderLen framing of decrypted plaintext (@SWS_DoIP_00208/00200):
 * stage only HeaderLen bytes in RxHeader, then pass them with
 * TpCopyRxData(SduDataPtr=RxHeader, SduLength=0, *avail=HeaderLen) so DoIP parses
 * the header and returns the parsed payload length. Stream payload in-place
 * until *avail == 0; TpStartOfReception/TpRxIndication are session-level only. */
static void TLS_ServerDeliverRx(const TLS_ServerConfigType *server, const uint8_t *data,
                                uint16_t len) {
  TLS_ServerContextType *context = server->Context;
  PduInfoType info;
  PduLengthType available = 0u;
  BufReq_ReturnType bufRet = BUFREQ_OK;
  uint16_t off = 0u;
  uint16_t headerLen = server->HeaderLen;
  uint16_t take;

  if (headerLen > TLS_HEADER_MAX_LEN) {
    TLS_ServerFail(server);
  } else {
    info.MetaDataPtr = NULL;
    while ((off < len) && (BUFREQ_OK == bufRet) && (TLS_SERVER_READY == context->State)) {
      if (TLS_RX_HEADER == context->RxFrameState) {
        take = (uint16_t)(headerLen - context->RxHeaderLen);
        if (take > (uint16_t)(len - off)) {
          take = (uint16_t)(len - off);
        }
        memcpy(&context->RxHeader[context->RxHeaderLen], &data[off], take);
        context->RxHeaderLen = (uint16_t)(context->RxHeaderLen + take);
        off = (uint16_t)(off + take);
        if (context->RxHeaderLen == headerLen) {
          info.SduDataPtr = context->RxHeader;
          info.SduLength = 0u;
          available = headerLen;
          bufRet = server->IF->TpCopyRxData(server->UpperRxPduId, &info, &available);
          if (BUFREQ_OK == bufRet) {
            context->RxNeed = available;
            context->RxHeaderLen = 0u;
            if (0u != context->RxNeed) {
              context->RxFrameState = TLS_RX_MESSAGE;
            }
          }
        }
      }
      if ((TLS_RX_MESSAGE == context->RxFrameState) && (BUFREQ_OK == bufRet) && (off < len)) {
        take = (uint16_t)(len - off);
        if ((PduLengthType)take > context->RxNeed) {
          take = (uint16_t)context->RxNeed;
        }
        info.SduDataPtr = (uint8_t *)&data[off];
        info.SduLength = take;
        bufRet = server->IF->TpCopyRxData(server->UpperRxPduId, &info, &available);
        if (BUFREQ_OK == bufRet) {
          off = (uint16_t)(off + take);
          context->RxNeed = available;
          if (0u == context->RxNeed) {
            context->RxFrameState = TLS_RX_HEADER;
          }
        }
      }
    }
    if (BUFREQ_OK != bufRet) {
      TLS_ServerFail(server);
    }
  }
}

/* Decrypt one plaintext chunk and feed it into the TLS-owned framing state. */
static void TLS_ServerRecv(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;
  uint8_t cache[TLS_LOCAL_DATA_MAX_SIZE];
  int rc;

  rc = mbedtls_ssl_read(&context->Ssl, cache, sizeof(cache));
  if ((rc != MBEDTLS_ERR_SSL_WANT_READ) && (rc != MBEDTLS_ERR_SSL_WANT_WRITE)) {
    if (rc > 0) {
      TLS_ServerDeliverRx(server, cache, (uint16_t)rc);
      ASLOG(TLS, ("%s: read %d bytes\n", server->Name, rc));
    } else {
      ASLOG(TLSE, ("mbedtls_ssl_read returned %d\n", rc));
      TLS_ServerFail(server);
    }
  }
}

static void TLS_ServerReady(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;
  uint16_t i;
  uint16_t avail;

  for (i = 0u; (i < TLS_RX_CHUNKS_PER_CYCLE) && (TLS_SERVER_READY == context->State); i++) {
    avail = (uint16_t)mbedtls_ssl_get_bytes_avail(&context->Ssl);
    if ((0u == context->RxLen) && (0u == avail)) {
      break;
    }
    TLS_ServerRecv(server);
    if ((TLS_SERVER_READY != context->State) || (TRUE == TLS_TxIsWaiting(context->TxState))) {
      break;
    }
  }
}

/* Drain the ciphertext tail mbedtls kept in its output buffer after WANT_WRITE;
 * called only from a DRAIN state, so an empty application record is never sent. */
static void TLS_ServerFlush(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;
  TLS_TxStateType drainedState = TLS_TxIsPull(context->TxState) ? TLS_TX_PULL : TLS_TX_IDLE;
  int rc;

  context->TxState = TLS_TxDrainState(context->TxState);
  rc = mbedtls_ssl_write(&context->Ssl, NULL, 0u);
  if (0 == rc) {
    context->TxState = drainedState;
  } else if (rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
    TLS_ServerFail(server);
  } else {
    /* TLS_NetSend() set WAIT_ACK/WAIT_DRAIN or left DRAIN on SoAd busy. */
  }
}

/* One pull = one plaintext chunk = one TLS record = one in-flight SoAd IF TCP
 * transmit. The next chunk is driven by TLS_SoAdIfTxConfirmation() once the
 * peer ACKs the current ciphertext chunk. */
static void TLS_ServerPullTx(const TLS_ServerConfigType *server) {
  TLS_ServerContextType *context = server->Context;
  PduInfoType pduInfo;
  PduLengthType available = 0u;
  BufReq_ReturnType bufRet;
  uint8_t cache[TLS_TX_CHUNK_SIZE];
  size_t maxPayload;
  uint16_t want;
  int rc;

  pduInfo.MetaDataPtr = NULL;
  pduInfo.SduDataPtr = NULL;
  pduInfo.SduLength = 0u;
  bufRet = server->IF->TpCopyTxData(server->UpperTxPduId, &pduInfo, NULL, &available);
  if (BUFREQ_E_BUSY == bufRet) {
    /* upper layer temporarily has no data; retry next cycle */
  } else if (BUFREQ_OK != bufRet) {
    TLS_ServerFail(server);
  } else if (0u == available) {
    context->TxState = TLS_TX_IDLE;
    server->IF->TpTxConfirmation(server->UpperTxPduId, E_OK);
  } else {
    maxPayload = mbedtls_ssl_get_max_out_record_payload(&context->Ssl);
    want = TLS_TX_CHUNK_SIZE;
    if (maxPayload < want) {
      want = (uint16_t)maxPayload;
    }
    if (available < want) {
      want = (uint16_t)available;
    }
    pduInfo.SduDataPtr = cache;
    pduInfo.SduLength = want;
    bufRet = server->IF->TpCopyTxData(server->UpperTxPduId, &pduInfo, NULL, &available);
    if ((BUFREQ_OK != bufRet) || (0u == pduInfo.SduLength)) {
      TLS_ServerFail(server);
    } else {
      context->TxState = TLS_TX_PULL_DRAIN;
      rc = mbedtls_ssl_write(&context->Ssl, cache, pduInfo.SduLength);
      if ((rc != (int)pduInfo.SduLength) && (rc != MBEDTLS_ERR_SSL_WANT_WRITE)) {
        TLS_ServerFail(server);
      }
    }
  }
}

static Std_ReturnType TLS_ServerTransmit(uint16_t serverIdx, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_NOT_OK;
  int rc;
  const TLS_ServerConfigType *server = &TLS_CONFIG->Servers[serverIdx];
  TLS_ServerContextType *context = server->Context;

  if ((TLS_SERVER_READY == context->State) && (NULL != pduInfoPtr) &&
      (TLS_TX_IDLE == context->TxState)) {
    if (NULL == pduInfoPtr->SduDataPtr) {
      /* TP pull mode: start the DoIP response stream without sending here. */
      context->TxState = TLS_TX_PULL;
      TLS_ServerPullTx(server);
      if (TRUE == TLS_TxIsPull(context->TxState)) {
        ret = E_OK;
      }
    } else {
      /* Short DoIP control responses in a caller-owned static/stack buffer. */
      context->TxState = TLS_TX_DRAIN;
      rc = mbedtls_ssl_write(&context->Ssl, pduInfoPtr->SduDataPtr, pduInfoPtr->SduLength);
      if ((rc == (int)pduInfoPtr->SduLength) || (rc == MBEDTLS_ERR_SSL_WANT_WRITE)) {
        ret = E_OK;
      } else {
        TLS_ServerFail(server);
      }
    }
  }

  return ret;
}

/* Single event dispatcher for the ciphertext TX state machine.
 * TLS_EV_CYCLE is issued from TLS_MainFunction() when no SoAd TX is in flight;
 * TLS_EV_ACK_OK/ERR are issued from TLS_SoAdIfTxConfirmation(). */
static void TLS_ServerDispatch(const TLS_ServerConfigType *server, uint8_t event) {
  TLS_ServerContextType *context = server->Context;
  TLS_TxStateType state = context->TxState;

  if (TLS_EV_ACK_ERR == event) {
    TLS_ServerFail(server);
  } else if ((TLS_TX_WAIT_ACK == state) || (TLS_TX_WAIT_DRAIN == state)) {
    if (TLS_TX_WAIT_DRAIN == state) {
      context->TxState = TLS_TX_DRAIN;
      if (TLS_SERVER_HANDSHAKE == context->State) {
        TLS_ServerHandShake(server);
      } else {
        TLS_ServerFlush(server);
      }
    } else if (TLS_SERVER_HANDSHAKE == context->State) {
      context->TxState = TLS_TX_DRAIN;
      TLS_ServerHandShake(server);
    } else {
      context->TxState = TLS_TX_IDLE;
    }
  } else if ((TLS_TX_PULL_WAIT_ACK == state) || (TLS_TX_PULL_WAIT_DRAIN == state)) {
    context->TxState = (TLS_TX_PULL_WAIT_DRAIN == state) ? TLS_TX_PULL_DRAIN : TLS_TX_PULL;
    if (TLS_TX_PULL_DRAIN == context->TxState) {
      TLS_ServerFlush(server);
    }
    if (TLS_TX_PULL == context->TxState) {
      TLS_ServerPullTx(server);
    }
  } else if (TLS_TX_DRAIN == state) {
    if (TLS_SERVER_HANDSHAKE == context->State) {
      TLS_ServerHandShake(server);
    } else {
      TLS_ServerFlush(server);
    }
  } else if (TLS_TX_PULL_DRAIN == state) {
    TLS_ServerFlush(server);
    if (TLS_TX_PULL == context->TxState) {
      TLS_ServerPullTx(server);
    }
  } else if (TLS_TX_PULL == state) {
    TLS_ServerReady(server);
    if (TLS_TX_PULL == context->TxState) {
      TLS_ServerPullTx(server);
    }
  } else if (TLS_SERVER_HANDSHAKE == context->State) {
    TLS_ServerHandShake(server);
  } else if (TLS_SERVER_READY == context->State) {
    TLS_ServerReady(server);
  } else {
    /* TLS_SERVER_IDLE: nothing to drive */
  }
}
/* ================================ [ FUNCTIONS ] ============================================== */
void TLS_Init(const TLS_ConfigType *config) {
  uint16_t i;
#ifdef TLS_USE_PB_CONFIG
  if (NULL != config) {
    TLS_CONFIG = config;
  } else {
    TLS_CONFIG = &TLS_Config;
  }
#else
  (void)config;
#endif

  for (i = 0; i < TLS_CONFIG->NumOfServers; i++) {
    (void)memset(TLS_CONFIG->Servers[i].Context, 0, sizeof(TLS_ServerContextType));
  }
}

void TLS_SoConModeChg(SoAd_SoConIdType soConId, SoAd_SoConModeType mode) {
  uint16_t i;
  ASLOG(TLS, ("SoConId %u SoCon mode %u\n", soConId, mode));
  for (i = 0; i < TLS_CONFIG->NumOfServers; i++) {
    if (soConId == TLS_CONFIG->Servers[i].SoConId) {
      TLS_ServerSoConModeChg(&TLS_CONFIG->Servers[i], mode);
    }
  }
}

void TLS_MainFunction(void) {
  uint16_t i;
  for (i = 0; i < TLS_CONFIG->NumOfServers; i++) {
    if (FALSE == TLS_TxIsWaiting(TLS_CONFIG->Servers[i].Context->TxState)) {
      TLS_ServerDispatch(&TLS_CONFIG->Servers[i], TLS_EV_CYCLE);
    }
  }
}

Std_ReturnType TLS_IfTransmit(PduIdType txPduId, const PduInfoType *pduInfoPtr) {
  Std_ReturnType ret = E_NOT_OK;
  if (txPduId < TLS_CONFIG->NumOfTxPduIds) {
    if (TRUE == TLS_CONFIG->TxPduIds[txPduId].Server) {
      ret = TLS_ServerTransmit(TLS_CONFIG->TxPduIds[txPduId].Idx, pduInfoPtr);
    }
  }
  return ret;
}

/* Ciphertext push from SoAd V1/V2 IF Rx path into the per-server ring. */
void TLS_SoAdIfRxIndication(PduIdType rxPduId, const PduInfoType *pduInfoPtr) {
  const TLS_ServerConfigType *server = NULL;
  TLS_ServerContextType *context = NULL;
  uint16_t i;
  uint16_t len;

  for (i = 0u; i < TLS_CONFIG->NumOfServers; i++) {
    if (rxPduId == TLS_CONFIG->Servers[i].RxPduId) {
      server = &TLS_CONFIG->Servers[i];
      break;
    }
  }
  if ((NULL != server) && (TLS_SERVER_IDLE != server->Context->State) && (NULL != pduInfoPtr) &&
      (NULL != pduInfoPtr->SduDataPtr)) {
    context = server->Context;
    len = pduInfoPtr->SduLength;
    if (len <= TLS_RxFree(context)) {
      TLS_RxPush(context, pduInfoPtr->SduDataPtr, len);
    } else {
      /* Dropping ciphertext would desynchronize the TLS record stream. */
      ASLOG(TLSE, ("%s: rx ring overflow, close\n", server->Name));
      TLS_ServerFail(server);
    }
  }
}

/* TCP peer ACK (or SoAd failure) of the single in-flight ciphertext record:
 * drive the next plaintext pull, or confirm the whole DoIP TP PDU when done. */
void TLS_SoAdIfTxConfirmation(PduIdType txPduId, Std_ReturnType result) {
  const TLS_ServerConfigType *server = NULL;
  uint16_t i;

  for (i = 0u; i < TLS_CONFIG->NumOfServers; i++) {
    if (txPduId == TLS_CONFIG->Servers[i].TxPduId) {
      server = &TLS_CONFIG->Servers[i];
      break;
    }
  }
  if ((NULL != server) && (TRUE == TLS_TxIsWaiting(server->Context->TxState))) {
    TLS_ServerDispatch(server, (E_OK == result) ? TLS_EV_ACK_OK : TLS_EV_ACK_ERR);
  }
}
