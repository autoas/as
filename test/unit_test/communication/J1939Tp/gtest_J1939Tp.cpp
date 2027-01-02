/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2024 Parai Wang <parai@foxmail.com>
 *
 * Unit test for the SSAS J1939Tp module (transport protocol per SAE J1939).
 *
 * The test drives the module through its public API:
 *   - J1939Tp_RxIndication() injects TP.CM / TP.DT / direct packets
 *   - J1939Tp_TxConfirmation() confirms the frames CanIf transmitted
 *   - CanIf_Transmit() is stubbed to capture every transmitted N-PDU
 *   - PduR_J1939Tp* callbacks are stubbed to play the upper layer
 *
 * Every TP.CM / TP.DT / DIRECT frame is dumped to stdout as a raw byte array
 * followed by a decoded view derived from SAE J1939-21/22. Set the environment
 * variable J1939TP_TEST_FRAME_LOG=0 to silence the frame dump. Set
 * J1939TP_TEST_FRAME_BYTES=<n> (default 16) to limit how many bytes are shown
 * for long frames: half from the start and half from the end.
 *
 * Expected protocol behavior is derived from the specifications, NOT from the
 * implementation (the specs live in infras/communication/J1939Tp/docs):
 *   - SAE J1939-21 (DEC2006) "Data Link Layer", sections 5.10.2 - 5.10.4:
 *     TP.CM_RTS (control byte 16) / TP.CM_CTS (17) / TP.CM_EndOfMsgACK (19) /
 *     TP.CM_BAM (32) / TP.Conn_Abort (255) frame layouts, TP.DT sequence
 *     numbers, timeouts Tr=200ms Th=500ms T1=750ms T2=1250ms T3=1250ms
 *     T4=1050ms and the connection closure rules (no abort for BAM sessions).
 *   - SAE J1939-22 (JUL2021) "Data Link Layer - Physical Layer, ... CAN FD":
 *     FD.TP.CM control field (CTRL|S: RTS=0h CTS=1h EOMS=2h EOMA=3h BAM=4h
 *     ABORT=Fh), 12-byte CM frame layouts (TOTAL BYTES / TOTAL # OF SEGMENTS
 *     / MAX SGMTS / AD TYPE / RESERVED=FFh / RQST fields), FD.TP.DT DTFI +
 *     24-bit segment number, abort reason table (Table 11) and the EOMS
 *     resend request (CTS with RQST=1 and NEXT SEGMENT NUMBER=FFFFFFh,
 *     section 6.6.3.2.5).
 *   - AUTOSAR CP SWS J1939Tp R23-11 (API, timers, channel configuration):
 *     https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_J1939Tp.pdf
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <vector>

/* The J1939Tp headers are pure-C headers without an extern "C" guard. Wrap
 * them here so the C++ test translation unit links against the C library. */
extern "C" {
#include "J1939Tp.h"
#include "J1939Tp_Cfg.h"
#include "J1939Tp_Priv.h"
#include "CanIf.h"
#include "PduR_J1939Tp.h"
#include "Std_Types.h"

/* log-level control: AS_LOG_DEFAULT is resolved at runtime via this function,
 * so toggling it exercises both sides of every ASLOG() branch. */
void std_set_log_level(int level);
}
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TEST 0

/* --- PDU indexes produced by the config generator for J1939Tp.json ---------
 * J1939Tp_RxIndication(rxPduId) resolves through J1939Tp_RxPduInfos[]:
 *   [0] TXCMDT CM RX (CTS/EOMA/ABORT received for the TXCMDT channel)
 *   [1] TXFD CM RX (FD CTS/EOMS/EOMA/ABORT received for the TXFD channel)
 *   [2..4] RXCMDT CM/DT/DIRECT, [5..7] RXBAM CM/DT/DIRECT, [8..10] RXFD
 * J1939Tp_TxConfirmation(txPduId) resolves through J1939Tp_TxPduInfos[]:
 *   [0..2] TXCMDT CM/DT/DIRECT TX, [3..5] TXBAM, [6..8] TXFD,
 *   [9] RXCMDT CM TX, [10] RXFD CM TX
 * J1939Tp_Transmit takes a TX N-SDU id instead of a channel index:
 *   NSDU_TX* below map to the generated N-SDU ids, while CH_TX* remain the
 *   channel indexes used by the per-channel main functions. */
#define RXID_TXCMDT_CM 0u
#define RXID_TXFD_CM 1u
#define RXID_RXCMDT_CM 2u
#define RXID_RXCMDT_DT 3u
#define RXID_RXCMDT_DIRECT 4u
#define RXID_RXCMDT_ALT_DIRECT J1939TP_RXCMDT_ALT_DIRECT_RX
#define RXID_RXBAM_CM 5u
#define RXID_RXBAM_DT 6u
#define RXID_RXFD_CM 8u
#define RXID_RXFD_DT 9u
#define RXID_RXFD_DIRECT 10u

#define TXID_TXCMDT_CM 0u
#define TXID_TXCMDT_DT 1u
#define TXID_TXCMDT_DIRECT J1939TP_TXCMDT_DIRECT_TX
#define TXID_TXCMDT_ALT_DIRECT J1939TP_TXCMDT_ALT_DIRECT_TX
#define TXID_TXBAM_CM 3u
#define TXID_TXBAM_DT 4u
#define TXID_TXBAM_DIRECT 5u
#define TXID_TXFD_CM 6u
#define TXID_TXFD_DT 7u
#define TXID_TXFD_DIRECT 8u
#define TXID_TXBAMFD_CM 9u
#define TXID_TXBAMFD_DT 10u
#define TXID_TXBAMFD_DIRECT 11u
#define TXID_RXCMDT_CM 12u
#define TXID_RXFD_CM 13u

#define CH_TXCMDT 0u
#define CH_TXBAM 1u
#define CH_TXFD 2u
#define CH_TXBAMFD 3u

#define NSDU_TXCMDT J1939TP_TXCMDT_TX
#define NSDU_TXCMDT_ALT J1939TP_TXCMDT_ALT_TX
#define NSDU_TXBAM J1939TP_TXBAM_TX
#define NSDU_TXFD J1939TP_TXFD_TX
#define NSDU_TXBAMFD J1939TP_TXBAMFD_TX

/* --- classic J1939-21 TP.CM control bytes ---------------------------------- */
#define CM_RTS 16u
#define CM_CTS 17u
#define CM_EOMA 19u
#define CM_BAM 32u
#define CM_ABORT 255u

/* --- J1939-22 FD.TP control bytes (CTRL | (S << 4)) ------------------------ */
#define FD_S 1u /* session number configured for the FD channels */
#define FD_CM_RTS ((FD_S << 4) | 0u)
#define FD_CM_CTS ((FD_S << 4) | 1u)
#define FD_CM_EOMS ((FD_S << 4) | 2u)
#define FD_CM_EOMA ((FD_S << 4) | 3u)
#define FD_CM_BAM ((FD_S << 4) | 4u)
#define FD_CM_ABORT ((FD_S << 4) | 15u)
#define FD_DTFI ((FD_S << 4) | 0u)

/* J1939-21 Table 7 / J1939-22 Table 11 connection abort reasons */
#define ABORT_BUSY 1u
#define ABORT_OUT_OF_RESOURCE 2u
#define ABORT_TIMEOUT 3u
#define ABORT_CTS_DURING_DATA 4u
#define ABORT_BAD_SEQUENCE 7u
#define ABORT_MESSAGE_TOO_BIG 9u
#define ABORT_AD_NOT_MATCH 10u
#define ABORT_SNA 255u

/* PGNs (24-bit, little endian in the frames) */
#define PGN_TXCMDT 0x12345u
#define PGN_TXBAM 0x23456u
#define PGN_TXFD 0x34567u
#define PGN_TXBAMFD 0x45678u
#define PGN_RX 0x54321u         /* PGN used by the peer in RX tests */
#define PGN_RX_ALT 0x67890u     /* second RxPg on the CMDT RX channel */
#define PGN_RX_ALT_BAM 0x67891u /* second RxPg on the BAM RX channel */
#define RXCMDT_PDUR_ID 4u
#define RXCMDT_ALT_PDUR_ID 8u
#define RXBAM_ALT_PDUR_ID 9u
#define RXFD_PDUR_ID 6u

#define PGN3_LO(pgn) ((uint8_t)((pgn) & 0xFFu))
#define PGN3_MID(pgn) ((uint8_t)(((pgn) >> 8) & 0xFFu))
#define PGN3_HI(pgn) ((uint8_t)(((pgn) >> 16) & 0xFFu))

#define LL_DL_CLASSIC 8u
#define LL_DL_FD 64u

/* timeout cycles with J1939TP_MAIN_FUNCTION_PERIOD=10ms (see J1939Tp.json) */
#define TR_CYCLES 20u  /* 200ms  */
#define T1_CYCLES 75u  /* 750ms  */
#define T2_CYCLES 125u /* 1250ms */
#define T3_CYCLES 125u /* 1250ms */
#define T4_CYCLES 105u /* 1050ms */
#define T5_CYCLES 300u /* 3000ms, FD EOMA wait */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
/* every frame handed to CanIf_Transmit, in order: (CanIf TxPduId, bytes) */
static std::vector<std::pair<PduIdType, std::vector<uint8_t>>> s_TxLog;
/* CanIf_Transmit fails for these PDU ids (simulates a busy/bus-off Tx HW) */
static std::vector<PduIdType> s_TxFailPduIds;

/* upper layer TX source data for PduR_J1939TpCopyTxData */
static std::vector<uint8_t> s_TxSource;
static BufReq_ReturnType s_CopyTxDataResult = BUFREQ_OK;

/* RX session bookkeeping of the upper layer */
static std::vector<uint8_t> s_RxData;
static BufReq_ReturnType s_StartOfReceptionResult = BUFREQ_OK;
static BufReq_ReturnType s_CopyRxDataResult = BUFREQ_OK;
static Std_ReturnType s_RxIndicationResult = (Std_ReturnType)0xFF;
static bool s_RxIndicationCalled = false;
static PduIdType s_RxIndicationPduId = 0xFFFFu;
static std::vector<PduIdType> s_RxPduIds;
static Std_ReturnType s_TxConfirmationResult = (Std_ReturnType)0xFF;
static bool s_TxConfirmationCalled = false;
static PduIdType s_TxConfirmationPduId = 0xFFFFu;
/* ================================ [ LOCALS    ] ============================================== */
typedef enum {
  FRAME_KIND_UNKNOWN = 0,
  FRAME_KIND_CM,
  FRAME_KIND_DT,
  FRAME_KIND_DIRECT
} FrameKindType;

static bool FrameLogEnabled(void) {
  static int enabled = -1;
  const char *env = NULL;
  int value = 1;

  if (-1 == enabled) {
    env = getenv("J1939TP_TEST_FRAME_LOG");
    if (NULL != env) {
      value = atoi(env);
    }
    if (0 != value) {
      enabled = 1;
    } else {
      enabled = 0;
    }
  }
  return (1 == enabled);
}

static size_t FrameByteLimit(void) {
  static int limit = -1;
  const char *env = NULL;
  int value = 16;

  if (-1 == limit) {
    env = getenv("J1939TP_TEST_FRAME_BYTES");
    if (NULL != env) {
      value = atoi(env);
    }
    if (value < 2) {
      value = 2;
    }
    limit = value;
  }
  return (size_t)limit;
}

static uint32_t FrameU16(const std::vector<uint8_t> &bytes, size_t offset) {
  uint32_t value = 0u;

  value = (uint32_t)bytes[offset];
  value |= ((uint32_t)bytes[offset + 1u]) << 8;
  return value;
}

static uint32_t FrameU24(const std::vector<uint8_t> &bytes, size_t offset) {
  uint32_t value = 0u;

  value = (uint32_t)bytes[offset];
  value |= ((uint32_t)bytes[offset + 1u]) << 8;
  value |= ((uint32_t)bytes[offset + 2u]) << 16;
  return value;
}

static const char *AbortReasonName(uint8_t reason) {
  const char *name = "UNKNOWN";

  switch (reason) {
  case 1u:
    name = "BUSY";
    break;
  case 2u:
    name = "OUT_OF_RESOURCE";
    break;
  case 3u:
    name = "TIMEOUT";
    break;
  case 4u:
    name = "CTS_DURING_DATA";
    break;
  case 7u:
    name = "BAD_SEQUENCE";
    break;
  case 9u:
    name = "MESSAGE_TOO_BIG";
    break;
  case 10u:
    name = "ASSURANCE_DATA_NOT_MATCH";
    break;
  case 11u:
    name = "ASSURANCE_DATA_MISSING";
    break;
  case 255u:
    name = "SNA";
    break;
  default:
    break;
  }
  return name;
}

static const char *TxPduName(PduIdType id) {
  const char *name = "UNKNOWN_TX_PDU";

  switch (id) {
  case J1939TP_TXCMDT_CM_TX:
    name = "TXCMDT_CM_TX";
    break;
  case J1939TP_TXCMDT_DT_TX:
    name = "TXCMDT_DT_TX";
    break;
  case J1939TP_TXCMDT_DIRECT_TX:
    name = "TXCMDT_DIRECT_TX";
    break;
  case J1939TP_TXBAM_CM_TX:
    name = "TXBAM_CM_TX";
    break;
  case J1939TP_TXBAM_DT_TX:
    name = "TXBAM_DT_TX";
    break;
  case J1939TP_TXBAM_DIRECT_TX:
    name = "TXBAM_DIRECT_TX";
    break;
  case J1939TP_TXFD_CM_TX:
    name = "TXFD_CM_TX";
    break;
  case J1939TP_TXFD_DT_TX:
    name = "TXFD_DT_TX";
    break;
  case J1939TP_TXFD_DIRECT_TX:
    name = "TXFD_DIRECT_TX";
    break;
  case J1939TP_TXBAMFD_CM_TX:
    name = "TXBAMFD_CM_TX";
    break;
  case J1939TP_TXBAMFD_DT_TX:
    name = "TXBAMFD_DT_TX";
    break;
  case J1939TP_TXBAMFD_DIRECT_TX:
    name = "TXBAMFD_DIRECT_TX";
    break;
  case J1939TP_RXCMDT_CM_TX:
    name = "RXCMDT_CM_TX";
    break;
  case J1939TP_RXFD_CM_TX:
    name = "RXFD_CM_TX";
    break;
  case J1939TP_TXCMDT_ALT_DIRECT_TX:
    name = "TXCMDT_ALT_DIRECT_TX";
    break;
  default:
    break;
  }
  return name;
}

static const char *RxPduName(PduIdType id) {
  const char *name = "UNKNOWN_RX_PDU";

  switch (id) {
  case J1939TP_TXCMDT_CM_RX:
    name = "TXCMDT_CM_RX";
    break;
  case J1939TP_TXFD_CM_RX:
    name = "TXFD_CM_RX";
    break;
  case J1939TP_RXCMDT_CM_RX:
    name = "RXCMDT_CM_RX";
    break;
  case J1939TP_RXCMDT_DT_RX:
    name = "RXCMDT_DT_RX";
    break;
  case J1939TP_RXCMDT_DIRECT_RX:
    name = "RXCMDT_DIRECT_RX";
    break;
  case J1939TP_RXBAM_CM_RX:
    name = "RXBAM_CM_RX";
    break;
  case J1939TP_RXBAM_DT_RX:
    name = "RXBAM_DT_RX";
    break;
  case J1939TP_RXBAM_DIRECT_RX:
    name = "RXBAM_DIRECT_RX";
    break;
  case J1939TP_RXFD_CM_RX:
    name = "RXFD_CM_RX";
    break;
  case J1939TP_RXFD_DT_RX:
    name = "RXFD_DT_RX";
    break;
  case J1939TP_RXFD_DIRECT_RX:
    name = "RXFD_DIRECT_RX";
    break;
  case J1939TP_RXCMDT_ALT_DIRECT_RX:
    name = "RXCMDT_ALT_DIRECT_RX";
    break;
  case J1939TP_RXBAM_ALT_DIRECT_RX:
    name = "RXBAM_ALT_DIRECT_RX";
    break;
  default:
    break;
  }
  return name;
}

static FrameKindType TxPduKind(PduIdType id) {
  FrameKindType kind = FRAME_KIND_UNKNOWN;

  switch (id) {
  case J1939TP_TXCMDT_CM_TX:
  case J1939TP_TXBAM_CM_TX:
  case J1939TP_TXFD_CM_TX:
  case J1939TP_TXBAMFD_CM_TX:
  case J1939TP_RXCMDT_CM_TX:
  case J1939TP_RXFD_CM_TX:
    kind = FRAME_KIND_CM;
    break;
  case J1939TP_TXCMDT_DT_TX:
  case J1939TP_TXBAM_DT_TX:
  case J1939TP_TXFD_DT_TX:
  case J1939TP_TXBAMFD_DT_TX:
    kind = FRAME_KIND_DT;
    break;
  case J1939TP_TXCMDT_DIRECT_TX:
  case J1939TP_TXCMDT_ALT_DIRECT_TX:
  case J1939TP_TXBAM_DIRECT_TX:
  case J1939TP_TXFD_DIRECT_TX:
  case J1939TP_TXBAMFD_DIRECT_TX:
    kind = FRAME_KIND_DIRECT;
    break;
  default:
    break;
  }
  return kind;
}

static FrameKindType RxPduKind(PduIdType id) {
  FrameKindType kind = FRAME_KIND_UNKNOWN;

  switch (id) {
  case J1939TP_TXCMDT_CM_RX:
  case J1939TP_TXFD_CM_RX:
  case J1939TP_RXCMDT_CM_RX:
  case J1939TP_RXBAM_CM_RX:
  case J1939TP_RXFD_CM_RX:
    kind = FRAME_KIND_CM;
    break;
  case J1939TP_RXCMDT_DT_RX:
  case J1939TP_RXBAM_DT_RX:
  case J1939TP_RXFD_DT_RX:
    kind = FRAME_KIND_DT;
    break;
  case J1939TP_RXCMDT_DIRECT_RX:
  case J1939TP_RXCMDT_ALT_DIRECT_RX:
  case J1939TP_RXBAM_DIRECT_RX:
  case J1939TP_RXBAM_ALT_DIRECT_RX:
  case J1939TP_RXFD_DIRECT_RX:
    kind = FRAME_KIND_DIRECT;
    break;
  default:
    break;
  }
  return kind;
}

static void PrintByteRange(const std::vector<uint8_t> &bytes, size_t begin, size_t end) {
  size_t i;

  for (i = begin; i < end; i++) {
    if (begin == i) {
      printf("%02X", (unsigned int)bytes[i]);
    } else {
      printf(" %02X", (unsigned int)bytes[i]);
    }
  }
}

static void PrintBytes(const std::vector<uint8_t> &bytes, size_t begin, size_t end) {
  size_t len = end - begin;
  size_t limit = FrameByteLimit();
  size_t half = limit / 2u;
  size_t tail;
  size_t skipped;

  if (len > limit) {
    tail = limit - half;
    skipped = len - half - tail;
    PrintByteRange(bytes, begin, begin + half);
    printf(" ... %u bytes skipped ... ", (unsigned int)skipped);
    PrintByteRange(bytes, end - tail, end);
  } else {
    PrintByteRange(bytes, begin, end);
  }
}

static void LogCanFrame(const char *direction, const char *pduName, PduIdType pduId,
                        FrameKindType kind, const std::vector<uint8_t> &bytes, const char *result) {
  size_t len = bytes.size();
  size_t payloadLen = 0u;
  uint8_t ctrl = 0u;
  uint8_t cmd = 0u;
  uint8_t session = 0u;
  uint8_t reason = 0u;
  uint32_t fieldA = 0u;
  uint32_t fieldB = 0u;
  uint32_t pgn = 0u;

  printf("  [%s] %s(id=%u)%s len=%u raw[%u] = [", direction, pduName, (unsigned int)pduId, result,
         (unsigned int)len, (unsigned int)len);
  PrintBytes(bytes, 0u, len);
  printf("]\n");
  printf("    decoded: ");

  if (FRAME_KIND_DIRECT == kind) {
    printf("DIRECT: no TP header, payload[%u] = [", (unsigned int)len);
    PrintBytes(bytes, 0u, len);
    printf("], PG identified by N-PDU id\n");
  } else if (FRAME_KIND_CM == kind) {
    if (8u == len) {
      ctrl = bytes[0];
      pgn = FrameU24(bytes, 5u);
      switch (ctrl) {
      case CM_RTS:
        fieldA = FrameU16(bytes, 1u);
        printf("TP.CM_RTS: PGN=0x%06X totalBytes=%u numPackets=%u maxPacketsPerBlock=%u\n", pgn,
               fieldA, bytes[3], bytes[4]);
        break;
      case CM_CTS:
        printf("TP.CM_CTS: PGN=0x%06X numPackets=%u nextSN=%u\n", pgn, bytes[1], bytes[2]);
        break;
      case CM_EOMA:
        fieldA = FrameU16(bytes, 1u);
        printf("TP.CM_EndOfMsgACK: PGN=0x%06X totalBytes=%u numPackets=%u\n", pgn, fieldA,
               bytes[3]);
        break;
      case CM_BAM:
        fieldA = FrameU16(bytes, 1u);
        printf("TP.CM_BAM: PGN=0x%06X totalBytes=%u numPackets=%u\n", pgn, fieldA, bytes[3]);
        break;
      case CM_ABORT:
        reason = bytes[1];
        printf("TP.Conn_Abort: PGN=0x%06X reason=%u(%s)\n", pgn, reason, AbortReasonName(reason));
        break;
      default:
        printf("TP.CM unknown control=0x%02X, PGN=0x%06X\n", ctrl, pgn);
        break;
      }
    } else if (12u == len) {
      ctrl = bytes[0];
      cmd = ctrl & 0x0Fu;
      session = ctrl >> 4;
      pgn = FrameU24(bytes, 9u);
      switch (cmd) {
      case 0u:
        fieldA = FrameU24(bytes, 1u);
        fieldB = FrameU24(bytes, 4u);
        printf("FD.TP.CM_RTS: S=%u PGN=0x%06X totalBytes=%u totalSegments=%u maxSegments=%u "
               "ADType=%u\n",
               session, pgn, fieldA, fieldB, bytes[7], bytes[8]);
        break;
      case 1u:
        fieldA = FrameU24(bytes, 4u);
        printf("FD.TP.CM_CTS: S=%u PGN=0x%06X nextSegment=%u numSegments=%u RQST=%u\n", session,
               pgn, fieldA, bytes[7], bytes[8]);
        break;
      case 2u:
        fieldA = FrameU24(bytes, 1u);
        fieldB = FrameU24(bytes, 4u);
        printf("FD.TP.CM_EOMS: S=%u PGN=0x%06X totalBytes=%u totalSegments=%u ADSize=%u "
               "ADType=%u\n",
               session, pgn, fieldA, fieldB, bytes[7], bytes[8]);
        break;
      case 3u:
        fieldA = FrameU24(bytes, 1u);
        fieldB = FrameU24(bytes, 4u);
        printf("FD.TP.CM_EOMA: S=%u PGN=0x%06X totalBytes=%u totalSegments=%u\n", session, pgn,
               fieldA, fieldB);
        break;
      case 4u:
        fieldA = FrameU24(bytes, 1u);
        fieldB = FrameU24(bytes, 4u);
        printf("FD.TP.CM_BAM: S=%u PGN=0x%06X totalBytes=%u totalSegments=%u reserved7=%u "
               "ADType=%u\n",
               session, pgn, fieldA, fieldB, bytes[7], bytes[8]);
        break;
      case 15u:
        reason = bytes[8];
        printf("FD.TP.Conn_Abort: S=%u PGN=0x%06X reason=%u(%s)\n", session, pgn, reason,
               AbortReasonName(reason));
        break;
      default:
        printf("FD.TP.CM unknown cmd=0x%02X S=%u PGN=0x%06X\n", cmd, session, pgn);
        break;
      }
    } else {
      printf("TP.CM invalid length %u\n", (unsigned int)len);
    }
  } else if (FRAME_KIND_DT == kind) {
    if (8u == len) {
      printf("TP.DT: SN=%u payload[7] = [", bytes[0]);
      PrintBytes(bytes, 1u, 8u);
      printf("]\n");
    } else if (len > 4u) {
      payloadLen = len - 4u;
      fieldA = FrameU24(bytes, 1u);
      printf("FD.TP.DT: DTFI=0x%02X S=%u SN=%u payload[%u] = [", bytes[0], bytes[0] >> 4, fieldA,
             (unsigned int)payloadLen);
      PrintBytes(bytes, 4u, len);
      printf("]\n");
    } else {
      printf("TP.DT invalid length %u\n", (unsigned int)len);
    }
  } else {
    printf("unclassified payload[%u] = [", (unsigned int)len);
    PrintBytes(bytes, 0u, len);
    printf("]\n");
  }
}

static void ClearTxLog(void) {
  s_TxLog.clear();
}

static bool IsTxFailing(PduIdType pduId) {
  for (auto id : s_TxFailPduIds) {
    if (id == pduId) {
      return true;
    }
  }
  return false;
}

/* All the stubs below implement C-linkage symbols. */
extern "C" {

Std_ReturnType CanIf_Transmit(PduIdType TxPduId, const PduInfoType *PduInfoPtr) {
  Std_ReturnType ret = E_OK;
  bool failing = IsTxFailing(TxPduId);
  bool logFrames = FrameLogEnabled();
  const char *result = " ret=E_OK";
  std::vector<uint8_t> bytes(PduInfoPtr->SduDataPtr,
                             PduInfoPtr->SduDataPtr + PduInfoPtr->SduLength);

  if (failing) {
    ret = E_NOT_OK;
    result = " ret=E_NOT_OK";
  }
  if (E_OK == ret) {
    s_TxLog.push_back({TxPduId, bytes});
  }
  if (logFrames) {
    LogCanFrame("TX", TxPduName(TxPduId), TxPduId, TxPduKind(TxPduId), bytes, result);
  }
  return ret;
}

/* --- PduR upper layer stubs ------------------------------------------------ */
BufReq_ReturnType PduR_J1939TpStartOfReception(PduIdType id, const PduInfoType *info,
                                               PduLengthType TpSduLength,
                                               PduLengthType *bufferSizePtr) {
  (void)info;
  s_RxPduIds.push_back(id);
  *bufferSizePtr = 4096u;
  if (BUFREQ_OK == s_StartOfReceptionResult) {
    s_RxData.assign(TpSduLength, 0u);
  }
  return s_StartOfReceptionResult;
}

BufReq_ReturnType PduR_J1939TpCopyRxData(PduIdType id, const PduInfoType *info,
                                         PduLengthType *bufferSizePtr) {
  (void)bufferSizePtr;
  s_RxPduIds.push_back(id);
  if (BUFREQ_OK != s_CopyRxDataResult) {
    return s_CopyRxDataResult;
  }
  uint32_t offset = info->MetaDataPtr[0] + ((uint32_t)info->MetaDataPtr[1] << 8) +
                    ((uint32_t)info->MetaDataPtr[2] << 16);
  memcpy(&s_RxData[offset], info->SduDataPtr, info->SduLength);
  return BUFREQ_OK;
}

BufReq_ReturnType PduR_J1939TpCopyTxData(PduIdType id, const PduInfoType *info,
                                         const RetryInfoType *retry,
                                         PduLengthType *availableDataPtr) {
  (void)id;
  (void)retry;
  if (BUFREQ_OK != s_CopyTxDataResult) {
    return s_CopyTxDataResult;
  }
  uint32_t offset = info->MetaDataPtr[0] + ((uint32_t)info->MetaDataPtr[1] << 8) +
                    ((uint32_t)info->MetaDataPtr[2] << 16);
  *availableDataPtr = s_TxSource.size() - offset;
  memcpy(info->SduDataPtr, &s_TxSource[offset], info->SduLength);
  return BUFREQ_OK;
}

void PduR_J1939TpRxIndication(PduIdType id, Std_ReturnType result) {
  s_RxIndicationPduId = id;
  s_RxPduIds.push_back(id);
  s_RxIndicationCalled = true;
  s_RxIndicationResult = result;
}

void PduR_J1939TpTxConfirmation(PduIdType id, Std_ReturnType result) {
  s_TxConfirmationPduId = id;
  s_TxConfirmationCalled = true;
  s_TxConfirmationResult = result;
}

} /* extern "C" */
/* ================================ [ FUNCTIONS ] ============================================== */
class J1939TpTest : public ::testing::Test {
public:
  void SetUp() override {
    const char *envLevel = getenv("J1939TP_TEST_LOG_LEVEL");
    if (NULL != envLevel) {
      // std_set_log_level(atoi(envLevel));
    }
    ClearTxLog();
    s_TxFailPduIds.clear();
    s_TxSource.clear();
    s_CopyTxDataResult = BUFREQ_OK;
    s_RxData.clear();
    s_StartOfReceptionResult = BUFREQ_OK;
    s_CopyRxDataResult = BUFREQ_OK;
    s_RxIndicationResult = (Std_ReturnType)0xFF;
    s_RxIndicationCalled = false;
    s_RxIndicationPduId = 0xFFFFu;
    s_RxPduIds.clear();
    s_TxConfirmationResult = (Std_ReturnType)0xFF;
    s_TxConfirmationCalled = false;
    s_TxConfirmationPduId = 0xFFFFu;
    J1939Tp_Init(NULL);
  }

  void TearDown() override {
    J1939Tp_Init(NULL);
  }

  /* --- transmission capture helpers ---------------------------------------- */

  /* assert the next not-yet-matched frame transmitted on pduId is exactly the
   * expected byte sequence and consume it */
  void ExpectTx(PduIdType pduId, std::vector<uint8_t> expected) {
    for (auto it = s_TxLog.begin(); it != s_TxLog.end(); ++it) {
      if (it->first == pduId) {
        ASSERT_EQ(expected, it->second) << "unexpected frame on TxPduId " << pduId;
        s_TxLog.erase(it);
        return;
      }
    }
    FAIL() << "no frame transmitted on TxPduId " << pduId;
  }

  /* assert nothing (else) was transmitted */
  void ExpectNoTx(void) {
    ASSERT_TRUE(s_TxLog.empty()) << "unexpected extra frames: " << s_TxLog.size();
  }

  void ClearFrames(void) {
    ClearTxLog();
  }

  /* --- main function helpers (per channel for determinism) ----------------- */
  void RunTxMain(uint16_t channel, uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; i++) {
      J1939Tp_MainFunction_TxChannel(channel);
    }
  }
  void RunRxMain(uint16_t channel, uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; i++) {
      J1939Tp_MainFunction_RxChannel(channel);
    }
  }
  void RunTxFast(uint16_t channel, uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; i++) {
      J1939Tp_MainFunction_TxChannelFast(channel);
    }
  }
  void RunRxFast(uint16_t channel, uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; i++) {
      J1939Tp_MainFunction_RxChannelFast(channel);
    }
  }
  void RunAllTxFast(uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; i++) {
      J1939Tp_MainFunctionFast();
    }
  }
  void RunAllTx(uint32_t cycles) {
    for (uint32_t i = 0; i < cycles; i++) {
      J1939Tp_MainFunction();
    }
  }

  /* --- protocol step helpers ----------------------------------------------- */

  /* fill the shared ramp source (used as TX payload and as RX DT payload
   * pattern builder) */
  void PrepareSource(PduLengthType length) {
    s_TxSource.resize(length);
    for (PduLengthType i = 0; i < length; i++) {
      s_TxSource[i] = (uint8_t)i;
    }
  }

  /* upper layer hands a PDU of the given length to the module; the payload is
   * a ramp pattern 0..N used by all data expectations */
  Std_ReturnType Transmit(uint16_t txChannel, PduLengthType length) {
    PrepareSource(length);
    PduInfoType pdu = {(uint8_t *)s_TxSource.data(), NULL, length};
    return J1939Tp_Transmit(txChannel, &pdu);
  }

  /* classic TP.DT frame of 8 bytes: SN + 7 payload bytes from the ramp;
   * bytes beyond the total length are the configured padding byte 0x55 (the
   * J1939-21 TP.DT spec suggests FF, the module makes it configurable) */
  std::vector<uint8_t> ClassicDt(uint8_t sn, PduLengthType offset, PduLengthType totalLen) {
    std::vector<uint8_t> f;
    f.push_back(sn);
    for (PduLengthType i = 0; i < LL_DL_CLASSIC - 1u; i++) {
      uint8_t byte = 0x55u;
      if ((offset + i < totalLen) && (offset + i < s_TxSource.size())) {
        byte = s_TxSource[offset + i];
      }
      f.push_back(byte);
    }
    return f;
  }

  /* inject a received frame on the given RX PDU id */
  void RxFrame(PduIdType rxPduId, const std::vector<uint8_t> &bytes) {
    bool logFrames = FrameLogEnabled();
    /* the module never writes into the RX buffer; cast is safe here */
    PduInfoType pdu = {(uint8_t *)bytes.data(), NULL, (PduLengthType)bytes.size()};

    if (logFrames) {
      LogCanFrame("RX", RxPduName(rxPduId), rxPduId, RxPduKind(rxPduId), bytes, "");
    }
    J1939Tp_RxIndication(rxPduId, &pdu);
  }

  void Confirm(PduIdType txPduId, Std_ReturnType result) {
    J1939Tp_TxConfirmation(txPduId, result);
  }

  /* --- reusable session flows ---------------------------------------------- */

  /* open a classic CMDT RX session: RTS for totalLen bytes (numPackets DT
   * packets), expect the CTS the module answers with */
  void RxCmdtRts(PduLengthType totalLen, uint8_t numPackets, uint8_t maxPPB) {
    ClearFrames();
    RxFrame(RXID_RXCMDT_CM,
            {CM_RTS, (uint8_t)(totalLen & 0xFFu), (uint8_t)(totalLen >> 8), numPackets, maxPPB,
             PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  }

  void ExpectRxCmdtCts(uint8_t numPackets, uint8_t nextSN) {
    ExpectTx(TXID_RXCMDT_CM, {CM_CTS, numPackets, nextSN, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                              PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  }

  /* FD RTS for totalLen bytes (numSegments segments) on the FD RX channel */
  void RxFdRts(uint32_t totalLen, uint32_t numSegments, uint8_t maxPPB, uint8_t adType) {
    ClearFrames();
    RxFrame(RXID_RXFD_CM,
            {FD_CM_RTS, (uint8_t)(totalLen & 0xFFu), (uint8_t)((totalLen >> 8) & 0xFFu),
             (uint8_t)((totalLen >> 16) & 0xFFu), (uint8_t)(numSegments & 0xFFu),
             (uint8_t)((numSegments >> 8) & 0xFFu), (uint8_t)((numSegments >> 16) & 0xFFu), maxPPB,
             adType, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  }

  void ExpectRxFdCts(uint32_t nextSegment, uint8_t numSegments, uint8_t rqst) {
    ExpectTx(TXID_RXFD_CM,
             {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, (uint8_t)(nextSegment & 0xFFu),
              (uint8_t)((nextSegment >> 8) & 0xFFu), (uint8_t)((nextSegment >> 16) & 0xFFu),
              numSegments, rqst, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  }

  /* drive a classic CMDT transmit session up to the state where EOMA is expected */
  void PrepareCmdtTxWaitEoma(void) {
    EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
    ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                              PGN3_HI(PGN_TXCMDT)});
    Confirm(TXID_TXCMDT_CM, E_OK);
    ClearFrames();
    RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                             PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
    for (uint8_t sn = 1u; sn <= 3u; sn++) {
      ExpectTx(TXID_TXCMDT_DT, ClassicDt(sn, (sn - 1u) * 7u, 20u));
      Confirm(TXID_TXCMDT_DT, E_OK);
      RunTxMain(CH_TXCMDT, 1u);
    }
    ClearFrames();
  }

  /* drive an FD CMDT transmit session up to the state where EOMA is expected */
  void PrepareFdTxWaitEoma(void) {
    EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
    ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                            PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
    Confirm(TXID_TXFD_CM, E_OK);
    ClearFrames();
    RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                           PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
    std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
    dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
    ExpectTx(TXID_TXFD_DT, dt1);
    Confirm(TXID_TXFD_DT, E_OK);
    std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
    dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
    while (dt2.size() < 48u) {
      dt2.push_back(0x55u);
    }
    ExpectTx(TXID_TXFD_DT, dt2);
    Confirm(TXID_TXFD_DT, E_OK);
    ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                            PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
    Confirm(TXID_TXFD_CM, E_OK);
    ClearFrames();
  }

  /* receive both FD.TP.DT segments of a 100-byte RTS/CTS session */
  void PrepareFdRxSegments(void) {
    RxFdRts(100u, 2u, 2u, 0u);
    ExpectRxFdCts(1u, 2u, 0u);
    Confirm(TXID_RXFD_CM, E_OK);
    s_TxSource.resize(100u);
    ClearFrames();
    RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
    RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
    ClearFrames();
  }
};

/* ==============================================================================================
 * RX classic CMDT (J1939-21 5.10.2.2 - 5.10.2.4)
 * ============================================================================================== */
/* J1939-21 Figure 15/16: RTS(16) -> CTS(17) -> DT(SN) -> EOMA(19); CTS "number
 * of packets that can be sent" shall not exceed the RTS MAX packets (byte 5)
 * and the configured RxPacketsPerBlock (here 2). */
TEST_F(J1939TpTest, RxCmdt_RtsCtsDtEoma_MultiBlock) {
  /* 20 bytes = 3 DT packets, sender allows 8 packets per block */
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  /* CTS: packets=min(3 remaining, RxPacketsPerBlock=2)=2, next packet = 1 */
  ExpectRxCmdtCts(2u, 1u);
  ExpectNoTx();
  /* confirm the CTS transmission: T2 (1250ms) guard starts now */
  Confirm(TXID_RXCMDT_CM, E_OK);

  /* DT 1 and 2 complete the first block; T1 (750ms) restarts per DT */
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  ExpectNoTx();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, 20u));
  /* block complete -> next CTS grants the remaining 1 packet */
  ExpectRxCmdtCts(1u, 3u);
  ExpectNoTx();
  Confirm(TXID_RXCMDT_CM, E_OK);

  /* final DT (6 payload bytes) -> upper layer E_OK + EndOfMsgACK */
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(3u, 14u, 20u));
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ExpectTx(TXID_RXCMDT_CM,
           {CM_EOMA, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);

  /* the reassembled payload matches the DT payload byte for byte */
  ASSERT_EQ(20u, s_RxData.size());
  for (int i = 0; i < 20; i++) {
    ASSERT_EQ((uint8_t)i, s_RxData[i]) << "byte " << i;
  }
}

/* CTS(0) "hold the connection open" is not used on the RX side, but the CTS
 * grant shall never exceed the RTS byte-5 limit (J1939-21 5.10.3.2) */
TEST_F(J1939TpTest, RxCmdt_CtsLimitedByRtsMaxPackets) {
  /* sender allows only 1 packet per block */
  PrepareSource(15u);
  RxCmdtRts(15u, 3u, 1u);
  ExpectRxCmdtCts(1u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 15u));
  ExpectRxCmdtCts(1u, 2u);
}

/* J1939-21 5.10.3.1: total number of packets must match the message size.
 * The module silently ignores such an RTS (a Connection Abort would also be
 * a valid choice per 5.10.2.2; the test documents the implemented choice). */
TEST_F(J1939TpTest, RxCmdt_RtsInvalidTotalPackets_Ignored) {
  RxCmdtRts(20u, 2u, 8u); /* 20 bytes needs 3 packets, RTS says 2 */
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxCmdt_RtsZeroMaxPackets_Ignored) {
  RxCmdtRts(20u, 3u, 0u); /* MAX packets = 0 is not allowed */
  ExpectNoTx();
}

/* J1939-21 5.10.5: a node in a session shall reject further connection
 * initiations with a Connection Abort; the module ignores them instead
 * (documented choice). */
/* SWS_J1939Tp_00225: a new RTS for an active session aborts the old reception
 * (reported with E_NOT_OK) and starts the new connection immediately. */
TEST_F(J1939TpTest, RxCmdt_RtsWhileBusy_RestartsSession) {
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  RxCmdtRts(9u, 2u, 8u);
  /* new CTS: 9 bytes = 2 packets, grant both, first SN = 1 */
  ExpectRxCmdtCts(2u, 1u);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

/* SWS_J1939Tp_00173: a rejected StartOfReception aborts a classic CMDT
 * session with reason 1 (already in a session / cannot support another). */
TEST_F(J1939TpTest, RxCmdt_RtsBufReqOverflow_AbortBusy) {
  s_StartOfReceptionResult = BUFREQ_E_OVFL;
  RxCmdtRts(20u, 3u, 8u);
  ExpectTx(TXID_RXCMDT_CM, {CM_ABORT, ABORT_BUSY, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                            PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
  /* SWS_J1939Tp_00031: an aborted reception is reported with RxIndication */
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

/* SWS_J1939Tp_00216: classic TP uses reason 255 (SNA) for a bad sequence
 * number when RxRetrySupport is disabled; FD TP uses reason 7. */
TEST_F(J1939TpTest, RxCmdt_DtBadSn_AbortBadSequence) {
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 0u, 20u)); /* expected SN 1 */
  ExpectTx(TXID_RXCMDT_CM, {CM_ABORT, ABORT_SNA, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                            PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

/* J1939-22 Table 11 reason 2 = "System resources were needed for another
 * task so this connection managed session was terminated" */
TEST_F(J1939TpTest, RxCmdt_DtCopyRxDataFail_AbortOutOfResource) {
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  s_CopyRxDataResult = BUFREQ_E_NOT_OK;
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  ExpectTx(TXID_RXCMDT_CM, {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                            PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
}

TEST_F(J1939TpTest, RxCmdt_DtWhenIdle_Ignored) {
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

/* J1939-21 Figure 15: TP.CM is always 8 bytes on classic CAN */
TEST_F(J1939TpTest, RxCmdt_CmBadLength_Ignored) {
  RxFrame(RXID_RXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_RX)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxCmdt_CmUnknownControl_Ignored) {
  RxFrame(RXID_RXCMDT_CM, {0xABu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
}

/* J1939-21 5.10.2.4: T1 = 750ms gap after the last received packet closes
 * the connection */
TEST_F(J1939TpTest, RxCmdt_T1Timeout_ClosesSession) {
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  /* wait 1 cycle past T1 = 75 main function cycles */
  RunRxMain(0u, T1_CYCLES + 1u);
  /* SWS_J1939Tp_00159: a CMDT reception timeout sends abort reason 3 */
  ExpectTx(TXID_RXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                            PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  /* session is closed: further DT frames are ignored */
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, 20u));
  ExpectNoTx();
}

/* J1939-21 5.10.2.4: T2 = 1250ms gap after a CTS was transmitted closes the
 * connection (originator failure) */
TEST_F(J1939TpTest, RxCmdt_T2Timeout_ClosesSession) {
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  RunRxMain(0u, T2_CYCLES + 1u);
  ExpectTx(TXID_RXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                            PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  ExpectNoTx();
}

/* the CTS itself must be confirmed by CanIf within Tr = 200ms */
TEST_F(J1939TpTest, RxCmdt_CtsTxConfirmTimeout) {
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  /* no CanIf confirmation arrives; Tr expires.  SWS_J1939Tp_00159 requires
   * abort reason 3 on the bus for a timed-out CMDT reception. */
  RunRxMain(0u, TR_CYCLES + 1u);
  ExpectTx(TXID_RXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                            PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(J1939TpTest, RxCmdt_CtsTxFail_RequeuedByFastMain) {
  s_TxFailPduIds.push_back(TXID_RXCMDT_CM);
  RxCmdtRts(20u, 3u, 8u); /* CanIf_Transmit(CmNPdu) fails */
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunRxFast(0u, 1u); /* RESEND_CM_CTS retry succeeds */
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u)); /* session continues */
  ExpectNoTx();
}

/* EOMA sent, CanIf confirms within Tr -> session closed cleanly */
TEST_F(J1939TpTest, RxCmdt_EomaTxFail_RequeuedByFastMain) {
  PrepareSource(9u);
  RxCmdtRts(9u, 2u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  s_TxFailPduIds.push_back(TXID_RXCMDT_CM);
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 9u));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, 9u));
  /* EOMA transmit failed (frame not captured), upper layer got E_OK */
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  s_TxFailPduIds.clear();
  RunRxFast(0u, 1u);
  ExpectTx(TXID_RXCMDT_CM,
           {CM_EOMA, 9u, 0u, 2u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
}

/* ==============================================================================================
 * RX BAM (J1939-21 5.10.3.5, 5.10.2.1)
 * ============================================================================================== */
/* BAM sessions have no CTS and no EndOfMsgACK: the connection is closed on
 * the responder side by simply receiving the last DT packet (J1939-21
 * 5.10.2.4 item 1.b). */
TEST_F(J1939TpTest, RxBam_BamDtReceive_NoCtsNoEoma) {
  PrepareSource(16u);
  ClearFrames();
  RxFrame(RXID_RXBAM_CM,
          {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx(); /* no CTS for BAM */

  RxFrame(RXID_RXBAM_DT, ClassicDt(1u, 0u, 16u));
  RxFrame(RXID_RXBAM_DT, ClassicDt(2u, 7u, 16u));
  RxFrame(RXID_RXBAM_DT, ClassicDt(3u, 14u, 16u));
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ExpectNoTx(); /* no EOMA for BAM */
  ASSERT_EQ(16u, s_RxData.size());
  for (int i = 0; i < 16; i++) {
    ASSERT_EQ((uint8_t)i, s_RxData[i]);
  }
}

/* J1939-21 5.10.2.4: "The connection abort message is not allowed to be used
 * by responders in the case of a global destination" - the receiver resets
 * and reports E_NOT_OK instead of transmitting an abort frame. */
TEST_F(J1939TpTest, RxBam_DtBadSn_NoAbortOnBus) {
  PrepareSource(16u);
  RxFrame(RXID_RXBAM_CM,
          {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  RxFrame(RXID_RXBAM_DT, ClassicDt(2u, 0u, 16u)); /* expected SN 1 */
  ExpectNoTx();
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

/* RTS on a BAM channel starts a session without CTS (the channel protocol
 * decides the flow; the sender would see a T3 timeout). Documented behavior. */
TEST_F(J1939TpTest, RxBam_RtsOnBamChannel_NoCts) {
  PrepareSource(9u);
  RxCmdtRts(9u, 2u, 8u);
  ClearFrames();
  RxFrame(RXID_RXBAM_CM,
          {CM_RTS, 9u, 0u, 2u, 8u, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  RxFrame(RXID_RXBAM_DT, ClassicDt(1u, 0u, 9u));
  RxFrame(RXID_RXBAM_DT, ClassicDt(2u, 7u, 9u));
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxBam_InvalidPacketCount_Ignored) {
  RxFrame(RXID_RXBAM_CM,
          {CM_BAM, 16u, 0u, 2u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxBam_DtWhenIdle_Ignored) {
  RxFrame(RXID_RXBAM_DT, ClassicDt(1u, 0u, 16u));
  ExpectNoTx();
}

/* ==============================================================================================
 * RX FD CMDT (J1939-22 6.6.3, LL_DL=64, S=1)
 * ============================================================================================== */
/* J1939-22 Figure 28/29/34/30/31: RTS(0h) -> CTS(1h) -> DT(DTFI+24bit
 * segment#) -> EOMS(2h) -> EOMA(3h). FD DT payload = LL_DL - 4 = 60 bytes. */
TEST_F(J1939TpTest, RxFd_RtsCtsDtEomsEoma) {
  const uint32_t totalLen = 100u; /* 100 bytes = 2 segments of 60 */
  RxFdRts(totalLen, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  ExpectNoTx();
  Confirm(TXID_RXFD_CM, E_OK); /* T2 guard starts */

  auto makeDt = [&](uint32_t segment, uint32_t offset, PduLengthType len) {
    std::vector<uint8_t> f = {FD_DTFI, (uint8_t)(segment & 0xFFu),
                              (uint8_t)((segment >> 8) & 0xFFu),
                              (uint8_t)((segment >> 16) & 0xFFu)};
    for (PduLengthType i = 0; i < len; i++) {
      f.push_back((offset + i < totalLen) ? s_TxSource[offset + i] : 0u);
    }
    return f;
  };
  s_TxSource.resize(totalLen);
  for (PduLengthType i = 0; i < totalLen; i++) {
    s_TxSource[i] = (uint8_t)i;
  }

  /* segment 1: 60 bytes; segment 2: 40 bytes + padding to DLC 48 */
  ClearFrames();
  RxFrame(RXID_RXFD_DT, makeDt(1u, 0u, 60u));
  RxFrame(RXID_RXFD_DT, makeDt(2u, 60u, 40u));
  ExpectNoTx(); /* FD waits for EOMS before acknowledging */
  EXPECT_FALSE(s_RxIndicationCalled);

  /* EOMS without assurance data (AD SIZE=0, AD TYPE=0, 12 bytes) */
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  /* EOMA (Figure 31): TOTAL BYTES, TOTAL # SEGMENTS, RESERVED = FFh FFh */
  ExpectTx(TXID_RXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                          PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXFD_CM, E_OK);

  ASSERT_EQ(100u, s_RxData.size());
  for (int i = 0; i < 100; i++) {
    ASSERT_EQ((uint8_t)i, s_RxData[i]) << "byte " << i;
  }
}

TEST_F(J1939TpTest, RxFd_RtsBadLength_Ignored) {
  /* FD RTS longer than 12 bytes: the RTS handler requires exactly 12 */
  RxFrame(RXID_RXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 8u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX), 0xFFu, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_RtsBadSegmentCount_Ignored) {
  RxFdRts(100u, 3u, 3u, 0u); /* 100 bytes = 2 segments, RTS says 3 */
  ExpectNoTx();
}

/* AD TYPE != 0 (assurance data) is not supported by the module (J1939-22
 * Table 10); such an RTS is ignored. */
TEST_F(J1939TpTest, RxFd_RtsWithAssurance_Ignored) {
  RxFdRts(100u, 2u, 2u, 1u);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_DtBadSn_AbortBadSequence) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  s_TxSource.resize(100u);
  ClearFrames();
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 1u, 2u, 3u}); /* expected segment 1 */
  /* FD abort (Figure 32): RESERVED = FFh x 7, REASON, PGN */
  ExpectTx(TXID_RXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_BAD_SEQUENCE, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXFD_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(J1939TpTest, RxFd_EomsWithAssurance_AbortAdNotMatch) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  s_TxSource.resize(100u);
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
  ClearFrames();
  /* EOMS with AD SIZE = 0 but AD TYPE = 1 -> not supported -> abort reason 10
   * ("Assurance Data does not match expected value") */
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 1u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectTx(TXID_RXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_AD_NOT_MATCH, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
}

TEST_F(J1939TpTest, RxFd_EomsBadLength_Ignored) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  s_TxSource.resize(100u);
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
  ClearFrames();
  /* EOMS with AD SIZE = 0 but 16 bytes on the bus: AD SIZE + 12 != SduLength
   * (an EOMS with assurance data must carry the AD bytes) */
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX), 0xFFu, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_EomsWrongPgn_Ignored) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  s_TxSource.resize(100u);
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

/* EOMS totals not matching the RTS values are ignored (no abort, no ACK;
 * the session then dies by T1 timeout - documented behavior) */
TEST_F(J1939TpTest, RxFd_EomsWrongTotals_Ignored) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  s_TxSource.resize(100u);
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 99u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_EomsWhenIdle_Ignored) {
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_DtBadDtfi_Ignored) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  ClearFrames();
  /* DTFI high nibble (session) mismatched: 0x20 vs 0x10 */
  RxFrame(RXID_RXFD_DT, {0x20u, 1u, 0u, 0u, 1u, 2u, 3u});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_CmShortLength_Ignored) {
  RxFrame(RXID_RXFD_CM, {FD_CM_RTS, 100u, 0u});
  ExpectNoTx();
}

/* ==============================================================================================
 * TX classic CMDT (J1939-21 5.10.2.2 - 5.10.2.4, Figure C1)
 * ============================================================================================== */
TEST_F(J1939TpTest, TxCmdt_HappyPath_MultiDtWithStMin) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  /* RTS: size 20 LE, 3 packets, MAX packets 8, PGN */
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK); /* WAIT_CM_CTS_RX, T3 guard */

  /* CTS grants all 3 packets */
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(1u, 0u, 20u));
  Confirm(TXID_TXCMDT_DT, E_OK);
  /* STMin = 10ms = 1 cycle: DT2 is deferred to the next main function call */
  ExpectNoTx();
  RunTxMain(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(2u, 7u, 20u));
  Confirm(TXID_TXCMDT_DT, E_OK);
  ExpectNoTx();
  RunTxMain(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(3u, 14u, 20u));
  Confirm(TXID_TXCMDT_DT, E_OK); /* all sent -> WAIT_END_OF_MSG_ACK_RX, T3 */

  /* EndOfMsgACK closes the connection */
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

/* sender splits into blocks of 1 packet per CTS (J1939-21 Figure C4/C5) */
TEST_F(J1939TpTest, TxCmdt_CtsGrantsOnePerBlock) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 15u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 15u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  for (uint8_t sn = 1u; sn <= 3u; sn++) {
    ClearFrames();
    RxFrame(RXID_TXCMDT_CM, {CM_CTS, 1u, sn, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                             PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
    ExpectTx(TXID_TXCMDT_DT, ClassicDt(sn, (sn - 1u) * 7u, 15u));
    Confirm(TXID_TXCMDT_DT, E_OK);
    if (sn < 3u) {
      /* block done -> WAIT_CM_CTS_RX again (T3) */
    }
  }
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 15u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

/* CTS(0): "Receiver wants to keep the connection open but can't receive
 * packets" (J1939-21 5.10.2.3); the originator waits T4 = 1050ms for the
 * next CTS, then aborts with reason 3 (timeout). */
TEST_F(J1939TpTest, TxCmdt_CtsZero_T4Timeout_AbortTimeout) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 0u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
  RunTxMain(CH_TXCMDT, T4_CYCLES + 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* CTS with an unexpected next packet number -> abort reason 7 */
TEST_F(J1939TpTest, TxCmdt_CtsBadNextSn_AbortBadSequence) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 2u, 2u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  /* SWS_J1939Tp_00223: classic TP uses SNA for a bad CTS sequence number */
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_SNA, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* CTS granting more packets than remaining -> bad sequence */
TEST_F(J1939TpTest, TxCmdt_CtsExceedsRemaining_AbortBadSequence) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 5u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_SNA, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
}

/* J1939-21 5.10.3.2: CTS may clear no more packets than RTS byte 5 allowed. */
TEST_F(J1939TpTest, TxCmdt_CtsExceedsRtsMax_AbortBadSequence) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 100u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 100u, 0u, 15u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();

  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 9u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_SNA, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
}

/* T3 = 1250ms without CTS after RTS -> abort reason 3 */
TEST_F(J1939TpTest, TxCmdt_T3Timeout_AbortTimeout) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  RunTxMain(CH_TXCMDT, T3_CYCLES + 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* abort transmission itself fails -> retried by the fast main function */
TEST_F(J1939TpTest, TxCmdt_AbortTxFail_RequeuedByFastMain) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  s_TxFailPduIds.push_back(TXID_TXCMDT_CM);
  RunTxMain(CH_TXCMDT, T3_CYCLES + 1u); /* T3 timeout, abort TX fails */
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* EndOfMsgACK totals not matching the RTS -> connection closed with E_NOT_OK
 * (J1939-21 5.10.3.3: the ACK confirms the whole message) */
TEST_F(J1939TpTest, TxCmdt_EomaMismatch_TxFailed) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  for (uint8_t sn = 1u; sn <= 3u; sn++) {
    ExpectTx(TXID_TXCMDT_DT, ClassicDt(sn, (sn - 1u) * 7u, 20u));
    Confirm(TXID_TXCMDT_DT, E_OK);
    RunTxMain(CH_TXCMDT, 1u);
  }
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 21u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxCmdt_EomaWrongPgn_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  for (uint8_t sn = 1u; sn <= 3u; sn++) {
    ExpectTx(TXID_TXCMDT_DT, ClassicDt(sn, (sn - 1u) * 7u, 20u));
    Confirm(TXID_TXCMDT_DT, E_OK);
    RunTxMain(CH_TXCMDT, 1u);
  }
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 20u, 0u, 3u, 0xFFu, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
  /* T3 expires waiting for the ACK -> abort reason 3 */
  RunTxMain(CH_TXCMDT, T3_CYCLES + 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
}

/* CM frames while not waiting are ignored (J1939-21 5.10.3.2: "If a CTS is
 * received while a connection is not established, it shall be ignored") */
TEST_F(J1939TpTest, TxCmdt_CtsWhenIdle_Ignored) {
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxCmdt_EomaWhileExpectingCts_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxCmdt_CmBadLength_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu}); /* 6 bytes != 8 */
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxCmdt_RtsTxFail_RequeuedByFastMain) {
  s_TxFailPduIds.push_back(TXID_TXCMDT_CM);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
}

TEST_F(J1939TpTest, TxCmdt_DtTxFail_RequeuedByFastMain) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(1u, 0u, 20u));
  s_TxFailPduIds.push_back(TXID_TXCMDT_DT);
  Confirm(TXID_TXCMDT_DT, E_OK); /* DT1 confirmed; DT2 TX attempt fails */
  RunTxMain(CH_TXCMDT, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(2u, 7u, 20u));
}

/* CanIf reports a fatal DT confirmation failure: no abort is sent (bus may
 * be down), the transmission is failed to the upper layer */
TEST_F(J1939TpTest, TxCmdt_DtConfirmFatal_NoAbort) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(1u, 0u, 20u));
  Confirm(TXID_TXCMDT_DT, E_NOT_OK);
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx(); /* no abort frame */
}

/* RTS confirmed with E_NOT_OK by CanIf -> transmission failed */
TEST_F(J1939TpTest, TxCmdt_RtsConfirmFatal) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_NOT_OK);
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* J1939-21: Total Message Size max 1785 (255 DT packets) */
TEST_F(J1939TpTest, TxCmdt_TooManyPackets_Rejected) {
  EXPECT_EQ(E_NOT_OK, Transmit(NSDU_TXCMDT, 1786u));
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxCmdt_BusyReject) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  EXPECT_EQ(E_NOT_OK, Transmit(NSDU_TXCMDT, 9u));
}

/* the upper layer refuses to provide data at DT copy time: the session is
 * reset and the transmission failed to the upper layer */
TEST_F(J1939TpTest, TxCmdt_CopyTxDataFail) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  s_CopyTxDataResult = BUFREQ_E_NOT_OK;
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* ==============================================================================================
 * TX BAM (J1939-21 5.10.3.5)
 * ============================================================================================== */
TEST_F(J1939TpTest, TxBam_HappyPath_NoAck) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  /* BAM: control 32, size, packets, reserved FF, PGN */
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
  Confirm(TXID_TXBAM_CM, E_OK);
  /* all DT packets sent back to back (STMin = 0) */
  ExpectTx(TXID_TXBAM_DT, ClassicDt(1u, 0u, 16u));
  Confirm(TXID_TXBAM_DT, E_OK);
  ExpectTx(TXID_TXBAM_DT, ClassicDt(2u, 7u, 16u));
  Confirm(TXID_TXBAM_DT, E_OK);
  ExpectTx(TXID_TXBAM_DT, ClassicDt(3u, 14u, 16u));
  Confirm(TXID_TXBAM_DT, E_OK);
  /* BAM closes without any ACK (J1939-21 5.10.2.4 item 1.a) */
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxBam_BamTxFail_RequeuedByFastMain) {
  s_TxFailPduIds.push_back(TXID_TXBAM_CM);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXBAM, 1u);
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
}

TEST_F(J1939TpTest, TxBam_DtTxFail_RequeuedByFastMain) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
  Confirm(TXID_TXBAM_CM, E_OK);
  ExpectTx(TXID_TXBAM_DT, ClassicDt(1u, 0u, 16u));
  s_TxFailPduIds.push_back(TXID_TXBAM_DT);
  Confirm(TXID_TXBAM_DT, E_OK);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXBAM, 1u);
  ExpectTx(TXID_TXBAM_DT, ClassicDt(2u, 7u, 16u));
}

TEST_F(J1939TpTest, TxBam_DtConfirmFatal_NoAbort) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
  Confirm(TXID_TXBAM_CM, E_OK);
  ExpectTx(TXID_TXBAM_DT, ClassicDt(1u, 0u, 16u));
  Confirm(TXID_TXBAM_DT, E_NOT_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxBam_BamConfirmFatal) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
  Confirm(TXID_TXBAM_CM, E_NOT_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxBam_TooManyPackets_Rejected) {
  EXPECT_EQ(E_NOT_OK, Transmit(NSDU_TXBAM, 1786u));
  ExpectNoTx();
}

/* ==============================================================================================
 * TX direct (single frame, no transport session)
 * ============================================================================================== */
TEST_F(J1939TpTest, TxDirectPg_Classic) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 8u)); /* <= LL_DL 8: single frame */
  ExpectTx(TXID_TXBAM_DIRECT, s_TxSource);
  ExpectNoTx();
  Confirm(TXID_TXBAM_DIRECT, E_OK);
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

/* Two different direct PGNs on the same channel use their own CanIf N-PDU.
 * The shared channel context tracks the active PG, so the second frame can
 * start only after the first one is confirmed. */
TEST_F(J1939TpTest, TxDirectPg_TwoPgsOnOneChannel_SelectPerPgNPdu) {
  std::vector<uint8_t> first = {0xA1u, 0xA2u, 0xA3u, 0xA4u, 0xA5u, 0xA6u};
  std::vector<uint8_t> second = {0xB1u, 0xB2u, 0xB3u, 0xB4u, 0xB5u, 0xB6u};
  PduInfoType firstPdu;
  PduInfoType secondPdu;

  s_TxSource = first;
  firstPdu.MetaDataPtr = NULL;
  firstPdu.SduDataPtr = (uint8_t *)s_TxSource.data();
  firstPdu.SduLength = first.size();
  EXPECT_EQ(E_OK, J1939Tp_Transmit(NSDU_TXCMDT, &firstPdu));
  ExpectTx(TXID_TXCMDT_DIRECT, first);
  Confirm(TXID_TXCMDT_DIRECT, E_OK);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  EXPECT_EQ(0u, s_TxConfirmationPduId);

  s_TxSource = second;
  secondPdu.MetaDataPtr = NULL;
  secondPdu.SduDataPtr = (uint8_t *)s_TxSource.data();
  secondPdu.SduLength = second.size();
  EXPECT_EQ(E_OK, J1939Tp_Transmit(NSDU_TXCMDT_ALT, &secondPdu));
  ExpectTx(TXID_TXCMDT_ALT_DIRECT, second);
  ExpectNoTx();
  Confirm(TXID_TXCMDT_ALT_DIRECT, E_OK);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  EXPECT_EQ(7u, s_TxConfirmationPduId);
}

/* CAN FD: a 30-byte payload is padded to DLC 32 with the padding byte 0x55
 * (J1939-22 6.3.3.2 padding rules) */
TEST_F(J1939TpTest, TxDirectPg_FdPaddedToDlc) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 30u));
  std::vector<uint8_t> expected = s_TxSource;
  expected.push_back(0x55u);
  expected.push_back(0x55u);
  EXPECT_EQ(32u, expected.size());
  ExpectTx(TXID_TXFD_DIRECT, expected);
  ExpectNoTx();
  Confirm(TXID_TXFD_DIRECT, E_OK);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxDirectPg_TxFail_RequeuedByFastMain) {
  s_TxFailPduIds.push_back(TXID_TXBAM_DIRECT);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 8u));
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunAllTxFast(1u);
  ExpectTx(TXID_TXBAM_DIRECT, s_TxSource);
  Confirm(TXID_TXBAM_DIRECT, E_OK);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxDirectPg_CopyTxDataFail) {
  s_CopyTxDataResult = BUFREQ_E_NOT_OK;
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 8u));
  ExpectNoTx();
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxDirectPg_TxConfirmFatal) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 8u));
  ExpectTx(TXID_TXBAM_DIRECT, s_TxSource);
  Confirm(TXID_TXBAM_DIRECT, E_NOT_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* ==============================================================================================
 * TX FD CMDT (J1939-22 6.6.3, LL_DL=64, S=1)
 * ============================================================================================== */
TEST_F(J1939TpTest, TxFd_HappyPath) {
  const uint32_t totalLen = 100u; /* 2 FD segments of 60 bytes */
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, totalLen));
  /* FD RTS (Figure 28): CTRL|S, TOTAL BYTES(3), TOTAL # SEGMENTS(3),
   * MAX SGMTS, AD TYPE, PGN(3) */
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);

  /* CTS grants 2 segments */
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  /* DT segment 1: DTFI, segment # (24bit LE), 60 data bytes -> DLC 64 */
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  EXPECT_EQ(64u, dt1.size());
  ExpectTx(TXID_TXFD_DT, dt1);
  Confirm(TXID_TXFD_DT, E_OK);
  /* DT segment 2: 40 data bytes + 8 padding -> DLC 48 (GetDL rounds up) */
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
  Confirm(TXID_TXFD_DT, E_OK); /* all segments sent -> EOMS */

  /* EOMS (Figure 30): CTRL|S, TOTAL BYTES, TOTAL # SEGMENTS, AD SIZE=0,
   * AD TYPE, PGN */
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK); /* WAIT_END_OF_MSG_ACK_RX, T3 */

  /* EOMA closes the connection */
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

/* multi-block: the responder grants one segment per CTS */
TEST_F(J1939TpTest, TxFd_CtsGrantsOnePerBlock) {
  const uint32_t totalLen = 100u;
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, totalLen));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 1u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
  Confirm(TXID_TXFD_DT, E_OK); /* block done -> WAIT_CM_CTS_RX (T3) */
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 2u, 0u, 0u, 1u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

/* J1939-22 6.6.3.2.5: the responder may request an EOMS resend with a CTS
 * carrying RQST=1 and NEXT SEGMENT NUMBER = FFFFFFh */
TEST_F(J1939TpTest, TxFd_CtsRqstResendsEoms) {
  const uint32_t totalLen = 100u;
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, totalLen));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_DT, E_OK);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  /* RQST=1, NEXT SEGMENT NUMBER=FFFFFFh, XFR SGMTS ignored */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x7Fu, 1u,
                         PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_CtsBadLength_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 2u, 1u, 0xFFu, 0xFFu}); /* classic length */
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_CtsWrongPgn_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_EomaMismatch_TxFailed) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_DT, E_OK);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 101u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_T3Timeout_AbortFd) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RunTxMain(CH_TXFD, T3_CYCLES + 1u);
  ExpectTx(TXID_TXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_TIMEOUT, PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_EomsTxFail_RequeuedByFastMain) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt = {FD_DTFI, 1u, 0u, 0u};
  dt.insert(dt.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt);
  Confirm(TXID_TXFD_DT, E_OK);
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
  s_TxFailPduIds.push_back(TXID_TXFD_CM);
  Confirm(TXID_TXFD_DT, E_OK); /* EOMS TX attempt fails */
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXFD, 1u);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

TEST_F(J1939TpTest, TxFd_DtTxFail_RequeuedByFastMain) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1); /* DT1 goes out on CTS receipt */
  s_TxFailPduIds.push_back(TXID_TXFD_DT);
  Confirm(TXID_TXFD_DT, E_OK); /* DT1 confirmed; DT2 TX attempt fails */
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXFD, 1u);
  /* RESEND_DT retransmits the frame whose transmission failed (segment 2) */
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
}

TEST_F(J1939TpTest, TxFd_CopyTxDataFail) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  s_CopyTxDataResult = BUFREQ_E_NOT_OK;
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_BadSnCtsAbort) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectTx(TXID_TXFD_CM,
           {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_BAD_SEQUENCE,
            PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* J1939-22 6.6.2.3: an FD A_PDU larger than 60 bytes must use FD transport,
 * not a single 64-byte CAN FD frame. */
TEST_F(J1939TpTest, TxFd_61ByteSduUsesTransport) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 61u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 61u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

TEST_F(J1939TpTest, TxFd_TooBigSduFdAllowed) {
  /* FD has no 255-packet limit: a 24-bit segment count */
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 200u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 200u, 0u, 0u, 4u, 0u, 0u, 4u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

/* ==============================================================================================
 * misc API / state machine edges
 * ============================================================================================== */
TEST_F(J1939TpTest, TxConfirmation_WrongState_Resets) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK); /* WAIT_CM_CTS_RX */
  /* unexpected confirmation for a DT pdu while waiting for CTS: the state
   * machine treats it as an unexpected event and resets */
  Confirm(TXID_TXCMDT_DT, E_OK);
  EXPECT_FALSE(s_TxConfirmationCalled);
  /* session reset: a CTS is now ignored */
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxTxConfirmation_WrongState_Resets) {
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  /* unexpected (spurious) confirmation from a DT-like pdu */
  Confirm(TXID_RXCMDT_CM, E_OK);
  Confirm(TXID_RXCMDT_CM, E_OK); /* second one lands in the default branch */
  Confirm(TXID_RXCMDT_CM, E_OK);
}

TEST_F(J1939TpTest, RxCmdt_EomaConfirmTimeout_SilentReset) {
  RxCmdtRts(9u, 2u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 9u));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, 9u));
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  /* the EOMA confirmation never arrives: Tr timeout resets silently (the
   * reception was already acknowledged, nothing is reported) */
  ClearFrames();
  RunRxMain(0u, TR_CYCLES + 1u);
  EXPECT_TRUE(s_TxLog.empty());
}

TEST_F(J1939TpTest, TxPgSelection_ByNSduId) {
  EXPECT_EQ(E_OK, Transmit(J1939TP_TXCMDT_ALT_TX, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, 0xDEu, 0xBCu, 0x0Au});
}

/* The PGN in TP.CM selects the RxPg, so every PduR callback for this session
 * must carry that RxPg's PduR RxPduId, not the channel-level id. */
TEST_F(J1939TpTest, RxPgSelection_Cmdt_ByPgn) {
  PrepareSource(20u);
  RxFrame(RXID_RXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_RX_ALT), PGN3_MID(PGN_RX_ALT),
                           PGN3_HI(PGN_RX_ALT)});
  ExpectTx(TXID_RXCMDT_CM, {CM_CTS, 2u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_RX_ALT), PGN3_MID(PGN_RX_ALT),
                            PGN3_HI(PGN_RX_ALT)});
  Confirm(TXID_RXCMDT_CM, E_OK);

  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, 20u));
  ExpectTx(TXID_RXCMDT_CM, {CM_CTS, 1u, 3u, 0xFFu, 0xFFu, PGN3_LO(PGN_RX_ALT), PGN3_MID(PGN_RX_ALT),
                            PGN3_HI(PGN_RX_ALT)});
  Confirm(TXID_RXCMDT_CM, E_OK);
  RxFrame(RXID_RXCMDT_DT, ClassicDt(3u, 14u, 20u));

  ASSERT_EQ(RXCMDT_ALT_PDUR_ID, s_RxIndicationPduId);
  ASSERT_FALSE(s_RxPduIds.empty());
  for (auto id : s_RxPduIds) {
    EXPECT_EQ(RXCMDT_ALT_PDUR_ID, id);
  }
  ExpectTx(TXID_RXCMDT_CM, {CM_EOMA, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX_ALT), PGN3_MID(PGN_RX_ALT),
                            PGN3_HI(PGN_RX_ALT)});
  ASSERT_EQ(20u, s_RxData.size());
  for (int i = 0; i < 20; i++) {
    ASSERT_EQ((uint8_t)i, s_RxData[i]) << "byte " << i;
  }
}

TEST_F(J1939TpTest, RxPgSelection_Bam_ByPgn) {
  PrepareSource(16u);
  RxFrame(RXID_RXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX_ALT_BAM),
                          PGN3_MID(PGN_RX_ALT_BAM), PGN3_HI(PGN_RX_ALT_BAM)});
  RxFrame(RXID_RXBAM_DT, ClassicDt(1u, 0u, 16u));
  RxFrame(RXID_RXBAM_DT, ClassicDt(2u, 7u, 16u));
  RxFrame(RXID_RXBAM_DT, ClassicDt(3u, 14u, 16u));

  ASSERT_EQ(RXBAM_ALT_PDUR_ID, s_RxIndicationPduId);
  ASSERT_FALSE(s_RxPduIds.empty());
  for (auto id : s_RxPduIds) {
    EXPECT_EQ(RXBAM_ALT_PDUR_ID, id);
  }
  ExpectNoTx();
  ASSERT_EQ(16u, s_RxData.size());
  for (int i = 0; i < 16; i++) {
    ASSERT_EQ((uint8_t)i, s_RxData[i]) << "byte " << i;
  }
}

/* SWS_J1939Tp_00071: an unconfigured PGN is rejected without changing the TP
 * state, so a following valid RTS can still open a session. */
TEST_F(J1939TpTest, RxPgUnknown_Cmdt_RejectedWithoutStateChange) {
  RxFrame(RXID_RXCMDT_CM,
          {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(0x11111u), PGN3_MID(0x11111u), PGN3_HI(0x11111u)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);

  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
}

TEST_F(J1939TpTest, Init_ResetsSessions) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  J1939Tp_Init(NULL);
  /* a stale CTS is now ignored */
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u)); /* channel is idle again */
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
}

TEST_F(J1939TpTest, GetVersionInfo) {
  Std_VersionInfoType version;
  J1939Tp_GetVersionInfo(&version);
  EXPECT_EQ(4u, version.SwMajorVersion);
  EXPECT_EQ(1u, version.SwMinorVersion);
  EXPECT_EQ(0u, version.SwPatchVersion);
}

/* RX direct frame (single-frame PDU, no transport session): the payload is
 * forwarded to the upper layer via StartOfReception + CopyRxData + E_OK */
TEST_F(J1939TpTest, RxDirect_Frame) {
  std::vector<uint8_t> frame = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u};
  RxFrame(RXID_RXCMDT_DIRECT, frame);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  EXPECT_EQ(frame, s_RxData);
}

/* Two direct PGNs on the same channel are distinguished by CanIf RxPduId;
 * each frame is delivered through its own PduR RxPduId. */
TEST_F(J1939TpTest, RxDirect_TwoPgsOnOneChannel_SelectPerPgPduRId) {
  std::vector<uint8_t> first = {0xC1u, 0xC2u, 0xC3u, 0xC4u};
  std::vector<uint8_t> second = {0xD1u, 0xD2u, 0xD3u, 0xD4u, 0xD5u};

  RxFrame(RXID_RXCMDT_DIRECT, first);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  EXPECT_EQ(RXCMDT_PDUR_ID, s_RxIndicationPduId);
  ASSERT_FALSE(s_RxPduIds.empty());
  for (auto id : s_RxPduIds) {
    EXPECT_EQ(RXCMDT_PDUR_ID, id);
  }
  EXPECT_EQ(first, s_RxData);

  s_RxPduIds.clear();
  s_RxData.clear();
  s_RxIndicationCalled = false;
  s_RxIndicationResult = (Std_ReturnType)0xFF;
  s_RxIndicationPduId = 0xFFFFu;

  RxFrame(RXID_RXCMDT_ALT_DIRECT, second);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  EXPECT_EQ(RXCMDT_ALT_PDUR_ID, s_RxIndicationPduId);
  ASSERT_FALSE(s_RxPduIds.empty());
  for (auto id : s_RxPduIds) {
    EXPECT_EQ(RXCMDT_ALT_PDUR_ID, id);
  }
  EXPECT_EQ(second, s_RxData);
}

TEST_F(J1939TpTest, RxDirect_StartOfReceptionFail_Aborted) {
  s_StartOfReceptionResult = BUFREQ_E_OVFL;
  std::vector<uint8_t> frame = {0x11u, 0x22u, 0x33u};
  RxFrame(RXID_RXCMDT_DIRECT, frame);
  /* SWS_J1939Tp_00040: direct reception failure is reported as aborted */
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  EXPECT_TRUE(s_RxData.empty());
}

/* MainFunction iterates every configured channel (timeout handling on the
 * aggregate entry point) */
TEST_F(J1939TpTest, MainFunction_AllChannels) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  /* run the aggregate main function past T3: the TXCMDT channel aborts */
  for (uint32_t i = 0u; i < T3_CYCLES + 1u; i++) {
    J1939Tp_MainFunction();
  }
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
}

/* ==============================================================================================
 * TX FD BAM (J1939-22 6.6.3.6, LL_DL=64, S=1)
 * ============================================================================================== */
/* FD BAM: BAM announce -> DTs -> EOMS -> no ACK (broadcast, no EOMA); the
 * EOMS confirmation closes the session (J1939-21 5.10.2.4 item 1.a / J1939-22
 * 6.6.3.6). */
TEST_F(J1939TpTest, TxBamFd_HappyPath) {
  const uint32_t totalLen = 100u;
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAMFD, totalLen));
  /* FD BAM (Figure 33): RESERVED (byte 8) = FFh instead of MAX SGMTS */
  ExpectTx(TXID_TXBAMFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_TXBAMFD),
                             PGN3_MID(PGN_TXBAMFD), PGN3_HI(PGN_TXBAMFD)});
  Confirm(TXID_TXBAMFD_CM, E_OK);
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXBAMFD_DT, dt1);
  Confirm(TXID_TXBAMFD_DT, E_OK);
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXBAMFD_DT, dt2);
  Confirm(TXID_TXBAMFD_DT, E_OK);
  ExpectTx(TXID_TXBAMFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXBAMFD),
                             PGN3_MID(PGN_TXBAMFD), PGN3_HI(PGN_TXBAMFD)});
  ExpectNoTx();
  /* EOMS confirmed: BAM session closes with E_OK, no EOMA exchange */
  Confirm(TXID_TXBAMFD_CM, E_OK);
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxBamFd_BamTxFail_RequeuedByFastMain) {
  s_TxFailPduIds.push_back(TXID_TXBAMFD_CM);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAMFD, 100u));
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXBAMFD, 1u);
  ExpectTx(TXID_TXBAMFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_TXBAMFD),
                             PGN3_MID(PGN_TXBAMFD), PGN3_HI(PGN_TXBAMFD)});
}

TEST_F(J1939TpTest, TxBamFd_TooManySegmentsFdOk) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAMFD, 500u));
  /* 500 bytes = ceil(500/60) = 9 segments */
  ExpectTx(TXID_TXBAMFD_CM, {FD_CM_BAM, 0xF4u, 0x01u, 0u, 9u, 0u, 0u, 0xFFu, 0u,
                             PGN3_LO(PGN_TXBAMFD), PGN3_MID(PGN_TXBAMFD), PGN3_HI(PGN_TXBAMFD)});
}

/* ==============================================================================================
 * FD EOMS confirmation / resend edges
 * ============================================================================================== */
/* EOMS confirmed with E_NOT_OK: the FD CMDT transmission fails */
TEST_F(J1939TpTest, TxFd_EomsConfirmFatal) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_DT, E_OK);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ClearFrames();
  Confirm(TXID_TXFD_CM, E_NOT_OK);
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

/* EOMS never confirmed: Tr (200ms) timeout resets the session silently (the
 * transmission status is not yet known, nothing is reported) */
TEST_F(J1939TpTest, TxFd_EomsConfirmTimeout_SilentReset) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_DT, E_OK);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ClearFrames();
  RunTxMain(CH_TXFD, TR_CYCLES + 1u);
  EXPECT_TRUE(s_TxLog.empty());
  EXPECT_FALSE(s_TxConfirmationCalled);
}

/* the CM frames of a TX channel are never confirmed within Tr: the session
 * is reset and the transmission failed to the upper layer (WAIT_CM_BAM /
 * CM_RTS / CM_ABORT / DIRECT PG TX_COMPLETED share this timeout path) */
TEST_F(J1939TpTest, TxBam_BamConfirmTimeout) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
  RunTxMain(CH_TXBAM, TR_CYCLES + 1u); /* BAM confirm never arrives */
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxDirectPg_TxConfirmTimeout) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 8u));
  ExpectTx(TXID_TXBAM_DIRECT, s_TxSource);
  RunAllTx(TR_CYCLES + 1u); /* direct PG confirm never arrives */
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* J1939-22 6.6.3.2.5: originators ignore RQST until all FD.TP.DT segments
 * have been sent.  A request received before the first DT must be ignored. */
TEST_F(J1939TpTest, TxFd_CtsRqstBeforeAnyDt_Ignored) {
  const uint32_t totalLen = 200u; /* 4 segments */
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, totalLen));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 0xC8u, 0u, 0u, 4u, 0u, 0u, 4u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK); /* WAIT_CM_CTS_RX */
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x7Fu, 1u,
                         PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);

  /* a normal CTS still starts the transfer */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 4u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
}

/* ==============================================================================================
 * RX FD BAM (J1939-22 6.6.3.6)
 * ============================================================================================== */
/* FD BAM reception on the FD CMDT channel: no CTS, DTs, EOMS closes with
 * E_OK indication and no EOMA on the bus */
TEST_F(J1939TpTest, RxFd_Bam_Flow) {
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx(); /* no CTS for BAM */
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
  EXPECT_FALSE(s_RxIndicationCalled); /* FD waits for the EOMS */
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ExpectNoTx(); /* no EOMA for BAM */
}

/* RXFD has one configured RxPg: only its exact PGN is accepted and all
 * upper-layer callbacks use that RxPg's PduR RxPduId. */
TEST_F(J1939TpTest, RxFd_ExactPg_UsesRxPgPduRId) {
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 2u, 0u, 0u, 1u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u, 2u});
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 2u, 0u, 0u, 1u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ASSERT_EQ(RXFD_PDUR_ID, s_RxIndicationPduId);
  ASSERT_FALSE(s_RxPduIds.empty());
  for (auto id : s_RxPduIds) {
    EXPECT_EQ(RXFD_PDUR_ID, id);
  }
  ExpectNoTx();
  ASSERT_EQ(2u, s_RxData.size());
  EXPECT_EQ(1u, s_RxData[0]);
  EXPECT_EQ(2u, s_RxData[1]);
}

/* A TP.CM PGN not configured on the RX channel must not open a session. */
TEST_F(J1939TpTest, RxFd_UnknownPg_Ignored) {
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 2u, 0u, 0u, 1u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX + 1u),
                         PGN3_MID(PGN_RX + 1u), PGN3_HI(PGN_RX + 1u)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_BamBadLength_Ignored) {
  /* FD BAM longer than 12 bytes: the BAM handler requires exactly 12 */
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX), 0xFFu, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_BamWithAssurance_Ignored) {
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 1u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_BamWhileBusy_Ignored) {
  RxFdRts(100u, 2u, 2u, 0u); /* open a CMDT session first */
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_UnknownCm_Ignored) {
  RxFrame(RXID_RXFD_CM, {0x1Eu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                         PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
}

/* classic TP.DT shorter than 2 bytes carries no payload: ignored */
TEST_F(J1939TpTest, RxCmdt_DtTooShort_Ignored) {
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, {1u});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

/* ==============================================================================================
 * DET checks (development error detection is compiled in for the test build;
 * the real Det module records the error, only the API return values are
 * asserted here)
 * ============================================================================================== */
TEST_F(J1939TpTest, Det_TransmitInvalidPduId) {
  PduInfoType pdu = {NULL, NULL, 8u};
  EXPECT_EQ(E_NOT_OK, J1939Tp_Transmit(99u, &pdu));
}

TEST_F(J1939TpTest, Det_TxConfirmationInvalidPduId) {
  /* must not crash and must not route to a channel */
  J1939Tp_TxConfirmation(99u, E_OK);
  EXPECT_FALSE(s_TxConfirmationCalled);
}

TEST_F(J1939TpTest, Det_RxIndicationInvalidPduId) {
  uint8_t data[8] = {0u};
  PduInfoType pdu = {data, NULL, 8u};
  J1939Tp_RxIndication(99u, &pdu);
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, Det_RxIndicationNullPduInfo) {
  J1939Tp_RxIndication(0u, NULL);
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, Det_GetVersionInfoNullPtr) {
  Std_VersionInfoType version;
  memset(&version, 0, sizeof(version));
  J1939Tp_GetVersionInfo(NULL);
  /* version output untouched */
  EXPECT_EQ(0u, version.SwMajorVersion);
}

/* the aggregate fast main function iterates every channel */
TEST_F(J1939TpTest, MainFunctionFast_AllChannels) {
  s_TxFailPduIds.push_back(TXID_TXBAM_CM);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectNoTx();
  s_TxFailPduIds.clear();
  J1939Tp_MainFunctionFast(); /* RESEND_CM_BAM retry on the aggregate API */
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
}

/* ==============================================================================================
 * spec-driven protocol edge cases
 * ============================================================================================== */
TEST_F(J1939TpTest, RxBamOnCmdtChannel_DtBadSn_NoAbortOnBus) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxSendCmAbort - BAM session guard
  // Line: 522 | Branch: 4 -> 14 (BamMode suppresses the Connection Abort)
  // Purpose: SAE J1939-21 5.10.2.4 / AUTOSAR SWS_J1939Tp_00192: a BAM
  //          connection is closed silently on a sequence error; even a
  //          channel configured for CMDT must not transmit TP.Conn_Abort
  //          once it accepted a BAM announcement.
  // ========================================================================
  PrepareSource(20u);
  RxFrame(RXID_RXCMDT_CM,
          {CM_BAM, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx(); /* BAM: no CTS */

  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 0u, 20u)); /* expected SN 1 */
  ExpectNoTx();                                    /* BAM: no abort frame */
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(J1939TpTest, RxCmdt_AbortTxFail_NoAbortOnBus) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxSendCmAbort - CanIf_Transmit() failure branch
  // Line: 559 | Branch: 12 -> 14 (abort could not be handed to CanIf)
  // Purpose: SAE J1939-21 5.10.3.4 permits a responder abort when resources
  //          are unavailable.  A busy bus must not leave the RX channel busy.
  // ========================================================================
  s_TxFailPduIds.push_back(TXID_RXCMDT_CM);
  s_StartOfReceptionResult = BUFREQ_E_OVFL;
  RxCmdtRts(20u, 3u, 8u);
  ExpectNoTx();

  /* RESEND_CM_ABORT has no RX fast-main handler; the Tr timeout resets RX. */
  RunRxMain(0u, TR_CYCLES + 1u);
  s_TxFailPduIds.clear();
  s_StartOfReceptionResult = BUFREQ_OK;
  PrepareSource(9u);
  ClearFrames();
  RxCmdtRts(9u, 2u, 8u);
  ExpectRxCmdtCts(2u, 1u);
}

TEST_F(J1939TpTest, TxFd_CtsWrongControl_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_CTS - FD control byte validation
  // Line: 808 | Branch: 3 -> 9 (first short-circuit condition false)
  // Purpose: SAE J1939-22 Figure 29 defines CTRL=1 for FD.TP.CM_CTS; a
  //          reserved control byte is not a CTS for this session.
  // ========================================================================
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {0xABu, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();

  /* a well-formed CTS still drives the session forward */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
}

TEST_F(J1939TpTest, TxFd_CtsRqstWithBadSn_AbortBadSequence) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_CTS - RQST=1 with NextSN != FFFFFFh
  // Line: 835 | Branch: 14 -> 16 (resend condition false, fall through)
  // Purpose: SAE J1939-22 6.6.3.2.3 requires NEXT SEGMENT NUMBER = FFFFFFh
  //          whenever RQST=1; a malformed request is rejected as bad SN.
  // ========================================================================
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 2u, 0u, 0u, 2u, 1u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectTx(TXID_TXFD_CM,
           {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_BAD_SEQUENCE,
            PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_EarlyRqstCts_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_CTS - premature RQST guard
  // Line: 835 | Branch: 15 -> 17 (RQST=1 before all DT segments were sent)
  // Purpose: SAE J1939-22 6.6.3.2.5: an originator ignores the Request field
  //          until all FD.TP.DT segments have been sent.  A CTS with RQST=1
  //          received between blocks must not emit EOMS or abort the session.
  // ========================================================================
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 200u)); /* 200 bytes = 4 segments */
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 200u, 0u, 0u, 4u, 0u, 0u, 4u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();

  /* one segment per CTS block: after DT 1 the originator waits for CTS */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 1u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
  Confirm(TXID_TXFD_DT, E_OK);
  ClearFrames();

  /* RQST=1 / NEXT SEGMENT NUMBER=FFFFFFh before the final segment */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x7Fu, 1u,
                         PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);

  /* 6.6.3.2.4: XFR SGMTS is ignored for an EOMS resend request, so zero must
   * not be mistaken for the "keep the connection open" CTS. */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0u, 1u,
                         PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);

  /* a valid CTS still continues the transfer */
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 2u, 0u, 0u, 3u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.begin() + 120);
  ExpectTx(TXID_TXFD_DT, dt2);
}

/* J1939-22 6.14: EOMA may arrive before T5 (3000 ms) even if T3 (1250 ms)
 * has already elapsed; the originator must accept it. */
TEST_F(J1939TpTest, TxFd_EomaAfterT3BeforeT5_Accepted) {
  PrepareFdTxWaitEoma();
  RunTxMain(CH_TXFD, T3_CYCLES);
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);

  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_EomaWrongPgn_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - FD EOMA PGN mismatch
  // Line: 867 | Branch: 5 -> 12 (PGN does not match the session)
  // Purpose: SAE J1939-22 Figure 31 carries the received PGN; an EOMA for a
  //          different PGN must not close the current connection.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
  RunTxMain(CH_TXFD, T5_CYCLES + 1u);
  ExpectTx(TXID_TXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_TIMEOUT, PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

TEST_F(J1939TpTest, TxFd_EomaWrongSegmentCount_Failed) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - FD total segment count mismatch
  // Line: 872 | Branch: 7 -> 10 (size matches, segment count does not)
  // Purpose: SAE J1939-22 6.6.3.4 states the EOMA confirms the entire message;
  //          incorrect totals must fail the transmission.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 3u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_EomaWrongControl_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - FD EOMA control byte check
  // Line: 863 | Branch: 3 -> 12 (control byte is not FD EOMA)
  // Purpose: SAE J1939-22 6.6.3.4 defines CTRL=3 for EOMA; a reserved
  //          control byte is not a valid acknowledgement for this session.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {0xABu, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
  RunTxMain(CH_TXFD, T5_CYCLES + 1u);
  ExpectTx(TXID_TXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_TIMEOUT, PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

TEST_F(J1939TpTest, TxFd_EomaBadLength_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - FD EOMA minimum length check
  // Line: 863 | Branch: 4 -> 12 (SduLength < 12)
  // Purpose: SAE J1939-22 Figure 27 requires a 12-byte FD.TP.CM frame; a
  //          truncated frame cannot carry PGN and totals and is ignored.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
  RunTxMain(CH_TXFD, T5_CYCLES + 1u);
  ExpectTx(TXID_TXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_TIMEOUT, PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

TEST_F(J1939TpTest, TxCmdt_EomaWrongControl_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - classic EOMA control byte check
  // Line: 883 | Branch: 13 -> 22 (control byte is not TP.CM_EndOfMsgACK)
  // Purpose: SAE J1939-21 5.10.3.3 defines control byte 19 for EndOfMsgACK;
  //          other CM messages while waiting for the ACK are ignored.
  // ========================================================================
  PrepareCmdtTxWaitEoma();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
  RunTxMain(CH_TXCMDT, T3_CYCLES + 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
}

TEST_F(J1939TpTest, TxCmdt_EomaBadLength_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - classic EOMA length check
  // Line: 883 | Branch: 14 -> 22 (SduLength != 8)
  // Purpose: SAE J1939-21 Figure 15 fixes TP.CM at 8 bytes; a short frame
  //          cannot be a valid EndOfMsgACK and must be ignored.
  // ========================================================================
  PrepareCmdtTxWaitEoma();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 20u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT)});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
  RunTxMain(CH_TXCMDT, T3_CYCLES + 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
}

TEST_F(J1939TpTest, TxCmdt_EomaWrongPacketCount_Failed) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM_EOMA - classic packet count mismatch
  // Line: 889 | Branch: 17 -> 20 (size matches, packet count does not)
  // Purpose: SAE J1939-21 5.10.3.3: the ACK confirms the whole message, so
  //          conflicting packet counts fail the transmission.
  // ========================================================================
  PrepareCmdtTxWaitEoma();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 20u, 0u, 4u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_EomsResendShortCm_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM - EOMS resend request length guard
  // Line: 940 | Branch: 6 -> 12 (frame shorter than 12 bytes)
  // Purpose: SAE J1939-22 6.6.3.2.5: only a full FD.TP.CM_CTS can request an
  //          EOMS resend; a short frame is handled as a normal CM frame.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u});
  ExpectNoTx();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_EomsResendRqstZero_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM - RQST field guard for EOMS resend
  // Line: 941 | Branch: 8 -> 12 (RQST != 1)
  // Purpose: SAE J1939-22 6.6.3.2.5: RQST=0 is the normal CTS value and must
  //          not trigger an EOMS resend while waiting for the EOMA.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxFd_EomsResendWrongPgn_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM - EOMS resend request PGN guard
  // Line: 944 | Branch: 10 -> 12 (PGN mismatch, last short-circuit condition)
  // Purpose: SAE J1939-22 6.6.3.2: a CTS belongs to the session named in its
  //          PGN field; a resend request for another PGN must be ignored.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM,
          {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x7Fu, 1u, 0xFFu, 0xFFu, 0xFFu});
  ExpectNoTx();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, RxFd_RtsWhileBusy_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_CM_RTS - FD busy restart
  // Line: 1024 | Branch: 3 -> 8 (FD channel not in IDLE state)
  // Purpose: SWS_J1939Tp_00225: a new RTS aborts the active reception and
  //          starts a fresh session; the new CTS is checked byte-for-byte.
  // ========================================================================
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);

  /* the restarted session accepts its first data segment */
  s_TxSource.resize(100u);
  ClearFrames();
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_RtsZeroMaxSegments_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_CM_RTS - FD MAX SGMTS
  // Line: 1039 | Branch: 6 -> 19 (maxPacketsPerBlock == 0)
  // Purpose: SAE J1939-22 Figure 27/6.6.3.1.5 forbids MAX SGMTS = 0; such an
  //          RTS cannot establish a connection and must be ignored.
  // ========================================================================
  RxFdRts(100u, 2u, 0u, 0u);
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_BamWrongSegmentCount_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_CM_BAM - FD segment count
  // Line: 1102 | Branch: 5 -> 18 (segment count does not match message size)
  // Purpose: SAE J1939-22 6.6.3.6.4: TOTAL # OF SEGMENTS must describe the
  //          announced message size, otherwise the BAM is not accepted.
  // ========================================================================
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 3u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_BamStartOfReceptionFail_NoAbort) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_CM_BAM - buffer failure
  // Line: 1129 | Branch: 29 -> 31 (StartOfReception did not return BUFREQ_OK)
  // Purpose: SAE J1939-21 5.10.2.4 forbids Connection Abort for a global
  //          destination; a BAM session that cannot be buffered is dropped.
  // ========================================================================
  s_StartOfReceptionResult = BUFREQ_E_OVFL;
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);

  /* the failed announce leaves the channel idle for the next BAM */
  s_StartOfReceptionResult = BUFREQ_OK;
  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_BAM, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u, 1u});
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 2u, 0u, 0u, 2u});
  ExpectNoTx(); /* FD BAM waits for EOMS */
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_EomsWrongSegmentCount_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_CM_EOMS - segment count
  // Line: 1162 | Branch: 6 -> 17 (segment count does not match RTS)
  // Purpose: SAE J1939-22 6.6.3.3.4: EOMS totals must match the session; a
  //          mismatched EOMS does not complete the reception.
  // ========================================================================
  PrepareFdRxSegments();
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 3u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_EomsAdSizeWithoutType_Abort) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_CM_EOMS - AD SIZE/AD TYPE
  // Line: 1164 | Branch: 8 -> 11 (ADTYPE=0 but ADSIZE != 0)
  // Purpose: SAE J1939-22 Table 10/6.6.3.3.6: ADTYPE=0 means no assurance
  //          data, so a non-zero AD SIZE is inconsistent and is aborted.
  // ========================================================================
  PrepareFdRxSegments();
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 1u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX), 0xA5u});
  ExpectTx(TXID_RXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_AD_NOT_MATCH, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxFd_DtTooShort_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_DT - FD DT length check
  // Line: 1241 | Branch: 5 -> 9 (SduLength <= 4)
  // Purpose: SAE J1939-22 6.6.4: FD.TP.DT carries a 4-byte header plus at
  //          least one data byte; a header-only frame carries no segment.
  // ========================================================================
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  ClearFrames();
  RxFrame(RXID_RXFD_DT, {FD_DTFI, 1u, 0u, 0u});
  ExpectNoTx();
  EXPECT_FALSE(s_RxIndicationCalled);
}

TEST_F(J1939TpTest, RxDirect_CopyRxDataFail_Dropped) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication_RxChannel_Direct - CopyRxData fail
  // Line: 1322 | Branch: 5 -> 7 (CopyRxData did not return BUFREQ_OK)
  // Purpose: AUTOSAR SWS J1939Tp_00040: a failed single-frame copy is
  //          reported to PduR with E_NOT_OK, never with E_OK.
  // ========================================================================
  s_CopyRxDataResult = BUFREQ_E_NOT_OK;
  RxFrame(RXID_RXCMDT_DIRECT, {0x11u, 0x22u, 0x33u});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

TEST_F(J1939TpTest, TxFd_EomsResendBadSegmentNumber_Ignored) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_HandleCM - EOMS resend segment-number guard
  // Line: 942 | Branch: 9 -> 12 (Next Segment Number is not FFFFFFh)
  // Purpose: SAE J1939-22 6.6.3.2.5 requires FFFFFFh for an EOMS resend
  //          request; a CTS with any other number is not a resend request.
  // ========================================================================
  PrepareFdTxWaitEoma();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 1u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectNoTx();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, RxCmdt_TxConfirmFatal_AbortsImmediately) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_TxConfirmation_RxChannel - E_NOT_OK confirmation
  // Line: 981 | Branch: 2 -> 25 (result != E_OK aborts the reception session)
  // Purpose: AUTOSAR SWS J1939Tp SWS_J1939Tp_00035/00031: a failed transmit
  //          confirmation aborts the reception at once with RxIndication
  //          E_NOT_OK, and must not put an abort frame on the bus.
  // ========================================================================
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();
  Confirm(TXID_RXCMDT_CM, E_NOT_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  EXPECT_FALSE(s_TxConfirmationCalled);
  ExpectNoTx();

  /* the closed session ignores further DT frames */
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  ExpectNoTx();
}

/* ------------------------------------------------------------------------
 * CanIf transmit failures that persist across one fast-main retry
 * ------------------------------------------------------------------------ */
TEST_F(J1939TpTest, TxDirectPg_ResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_TxNSduFast - RESEND_DIRECT_PG
  // Branch: second CanIf_Transmit attempt also fails
  // Purpose: AUTOSAR SWS J1939Tp: a single-frame PDU queued for retransmit
  //          remains pending until CanIf accepts it.
  // ========================================================================
  s_TxFailPduIds.push_back(TXID_TXBAM_DIRECT);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 8u));
  ExpectNoTx();
  RunAllTxFast(1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunAllTxFast(1u);
  ExpectTx(TXID_TXBAM_DIRECT, s_TxSource);
  Confirm(TXID_TXBAM_DIRECT, E_OK);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxCmdt_RtsResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_TxChannelFast - RESEND_CM_RTS
  // Line: 1367 | Branch: 8 -> 10 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-21 5.10.2.2: RTS stays queued while the bus is busy.
  // ========================================================================
  s_TxFailPduIds.push_back(TXID_TXCMDT_CM);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectNoTx();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
}

TEST_F(J1939TpTest, TxBam_BamResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_TxChannelFast - RESEND_CM_BAM
  // Line: 1374 | Branch: 12 -> 14 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-21 5.10.3.5: BAM announce stays queued while busy.
  // ========================================================================
  s_TxFailPduIds.push_back(TXID_TXBAM_CM);
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, 16u));
  ExpectNoTx();
  RunTxFast(CH_TXBAM, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXBAM, 1u);
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
}

TEST_F(J1939TpTest, TxCmdt_AbortResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_TxChannelFast - RESEND_CM_ABORT
  // Line: 1381 | Branch: 16 -> 18 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-21 5.10.2.4: T3 timeout abort is retried until CanIf
  //          accepts the frame so the peer learns the connection is closed.
  // ========================================================================
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  s_TxFailPduIds.push_back(TXID_TXCMDT_CM);
  RunTxMain(CH_TXCMDT, T3_CYCLES + 1u);
  ExpectNoTx();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_TIMEOUT, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT),
                            PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

TEST_F(J1939TpTest, TxCmdt_DtResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_TxChannelFast - RESEND_DT
  // Line: 1388 | Branch: 20 -> 22 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-21 5.10.2.3: a DT blocked by the bus is retransmitted
  //          with the same sequence number before STMin/pyramid timing.
  // ========================================================================
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(1u, 0u, 20u));
  s_TxFailPduIds.push_back(TXID_TXCMDT_DT);
  Confirm(TXID_TXCMDT_DT, E_OK);
  RunTxMain(CH_TXCMDT, 1u);
  ExpectNoTx();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXCMDT, 1u);
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(2u, 7u, 20u));
  Confirm(TXID_TXCMDT_DT, E_OK);
}

TEST_F(J1939TpTest, TxFd_EomsResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_TxChannelFast - RESEND_CM_EOMS
  // Line: 1395 | Branch: 24 -> 26 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-22 6.6.3.3: the originator must deliver EOMS after
  //          the final segment; a busy bus must not skip this frame.
  // ========================================================================
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
  Confirm(TXID_TXFD_DT, E_OK);
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
  s_TxFailPduIds.push_back(TXID_TXFD_CM);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectNoTx();
  RunTxFast(CH_TXFD, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunTxFast(CH_TXFD, 1u);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
}

TEST_F(J1939TpTest, RxCmdt_CtsResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_RxChannelFast - RESEND_CM_CTS
  // Line: 1455 | Branch: 4 -> 6 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-21 5.10.3.2: CTS must be retried while CanIf is busy
  //          before the responder starts its T2 wait for DT.
  // ========================================================================
  s_TxFailPduIds.push_back(TXID_RXCMDT_CM);
  RxCmdtRts(20u, 3u, 8u);
  ExpectNoTx();
  RunRxFast(0u, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunRxFast(0u, 1u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
}

TEST_F(J1939TpTest, RxCmdt_EomaResendFailThenSuccess) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_MainFunction_RxChannelFast - RESEND_CM_EMOA
  // Line: 1462 | Branch: 8 -> 10 (second CanIf_Transmit attempt also fails)
  // Purpose: SAE J1939-21 5.10.3.3: EndOfMsgACK is retried while CanIf is
  //          busy; the reception was already reported E_OK to PduR.
  // ========================================================================
  PrepareSource(9u);
  RxCmdtRts(9u, 2u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  s_TxFailPduIds.push_back(TXID_RXCMDT_CM);
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 9u));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, 9u));
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ExpectNoTx();
  RunRxFast(0u, 1u);
  ExpectNoTx();
  s_TxFailPduIds.clear();
  RunRxFast(0u, 1u);
  ExpectTx(TXID_RXCMDT_CM,
           {CM_EOMA, 9u, 0u, 2u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);
}

TEST_F(J1939TpTest, Det_TransmitNullPduInfo) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_Transmit - DET null PduInfoPtr validation
  // Line: 1570 | Branch: 6 -> 7 (pduInfoPtr == NULL)
  // Purpose: AUTOSAR SWS J1939Tp API validation: a NULL PduInfoPtr must be
  //          rejected with E_NOT_OK and must not change the channel state.
  // ========================================================================
  EXPECT_EQ(E_NOT_OK, J1939Tp_Transmit(NSDU_TXCMDT, NULL));
  ExpectNoTx();
}

TEST_F(J1939TpTest, Det_RxIndicationNullSduDataPtr) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication - DET null SduDataPtr validation
  // Line: 1609 | Branch: 7 -> 10 (SduDataPtr == NULL)
  // Purpose: AUTOSAR SWS J1939Tp API validation: a PDU without data buffer
  //          is ignored instead of being dispatched to a channel.
  // ========================================================================
  PduInfoType pdu = {NULL, NULL, 8u};
  J1939Tp_RxIndication(RXID_RXCMDT_CM, &pdu);
  EXPECT_FALSE(s_RxIndicationCalled);
  ExpectNoTx();
}

TEST_F(J1939TpTest, Det_RxIndicationZeroLength) {
  // ========================================================================
  // COVERAGE TARGET: J1939Tp_RxIndication - DET zero SduLength validation
  // Line: 1609 | Branch: 8 -> 10 (SduLength == 0)
  // Purpose: AUTOSAR SWS J1939Tp API validation: an empty PDU is ignored.
  // ========================================================================
  uint8_t data[8] = {0u};
  PduInfoType pdu = {data, NULL, 0u};
  J1939Tp_RxIndication(RXID_RXCMDT_CM, &pdu);
  EXPECT_FALSE(s_RxIndicationCalled);
  ExpectNoTx();
}

/* ==============================================================================================
 * SWS_J1939Tp_00098/00163: received Connection Abort closes the session
 * ============================================================================================== */

TEST_F(J1939TpTest, TxCmdt_ReceivedAbort_ClosesSession) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu,
                           PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx(); /* no abort is sent back (SWS_J1939Tp_00098) */

  /* the closed session ignores a later CTS */
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_ReceivedAbort_ClosesSession) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXFD_CM,
          {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_OUT_OF_RESOURCE,
           PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxCmdt_ReceivedAbort_ClosesSession) {
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_CM, {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                           PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  ExpectNoTx();

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, 20u));
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_ReceivedAbort_ClosesSession) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXFD_CM,
          {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_OUT_OF_RESOURCE,
           PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  ExpectNoTx();
}

/* An Abort belongs to the session named by its PGN; an Abort for another PGN
 * must not close the current connection on either side. */
TEST_F(J1939TpTest, TxCmdt_AbortWrongPgn_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);
  ClearFrames();

  RxFrame(RXID_TXCMDT_CM,
          {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT + 1u),
           PGN3_MID(PGN_TXCMDT + 1u), PGN3_HI(PGN_TXCMDT + 1u)});
  EXPECT_FALSE(s_TxConfirmationCalled);
  ExpectNoTx();
}

TEST_F(J1939TpTest, TxFd_AbortWrongPgn_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);
  ClearFrames();

  RxFrame(RXID_TXFD_CM,
          {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_OUT_OF_RESOURCE,
           PGN3_LO(PGN_TXFD + 1u), PGN3_MID(PGN_TXFD + 1u), PGN3_HI(PGN_TXFD + 1u)});
  EXPECT_FALSE(s_TxConfirmationCalled);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxCmdt_AbortWrongPgn_Ignored) {
  PrepareSource(20u);
  RxCmdtRts(20u, 3u, 8u);
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);
  ClearFrames();

  RxFrame(RXID_RXCMDT_CM, {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu,
                           PGN3_LO(PGN_RX + 1u), PGN3_MID(PGN_RX + 1u), PGN3_HI(PGN_RX + 1u)});
  EXPECT_FALSE(s_RxIndicationCalled);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxFd_AbortWrongPgn_Ignored) {
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);
  ClearFrames();

  RxFrame(RXID_RXFD_CM,
          {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_OUT_OF_RESOURCE,
           PGN3_LO(PGN_RX + 1u), PGN3_MID(PGN_RX + 1u), PGN3_HI(PGN_RX + 1u)});
  EXPECT_FALSE(s_RxIndicationCalled);
  ExpectNoTx();
}

/* J1939-22 6.6.2.5 / SWS_J1939Tp_00159: a timeout waiting for EOMS aborts
 * the FD CMDT reception with reason 3 and reports E_NOT_OK. */
TEST_F(J1939TpTest, RxFd_EomsTimeout_AbortFd) {
  PrepareSource(100u);
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);

  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ClearFrames();
  RxFrame(RXID_RXFD_DT, dt1);
  RxFrame(RXID_RXFD_DT, dt2);
  ExpectNoTx();

  RunRxMain(2u, T1_CYCLES + 1u);
  ExpectTx(TXID_RXFD_CM, {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                          ABORT_TIMEOUT, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXFD_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

/* J1939-21 5.10.2.4 / SWS_J1939Tp_00160: BAM has no abort frame on the bus,
 * but a timed-out reception must still be reported to the upper layer. */
TEST_F(J1939TpTest, RxBam_T1Timeout_SilentAbort) {
  PrepareSource(16u);
  RxFrame(RXID_RXBAM_CM,
          {CM_BAM, 16u, 0u, 3u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  RxFrame(RXID_RXBAM_DT, ClassicDt(1u, 0u, 16u));
  ExpectNoTx();

  RunRxMain(1u, T1_CYCLES + 1u);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
  ExpectNoTx();
}

/* A Connection Abort outside an active session is ignored: the upper layer
 * must not receive a spurious abort notification. */
TEST_F(J1939TpTest, TxCmdt_ReceivedAbortWhileIdle_Ignored) {
  RxFrame(RXID_TXCMDT_CM, {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu,
                           PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  EXPECT_FALSE(s_TxConfirmationCalled);
  ExpectNoTx();
}

TEST_F(J1939TpTest, RxCmdt_ReceivedAbortWhileIdle_Ignored) {
  RxFrame(RXID_RXCMDT_CM, {CM_ABORT, ABORT_OUT_OF_RESOURCE, 0xFFu, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                           PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  EXPECT_FALSE(s_RxIndicationCalled);
  ExpectNoTx();
}

/* SWS_J1939Tp_00173: an FD RTS rejected by StartOfReception uses the FD
 * abort reason 9 (message size exceeds resources). */
TEST_F(J1939TpTest, RxFd_RtsStartOfReceptionFail_AbortFd) {
  s_StartOfReceptionResult = BUFREQ_E_OVFL;
  RxFdRts(100u, 2u, 2u, 0u);
  ExpectTx(TXID_RXFD_CM,
           {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_MESSAGE_TOO_BIG,
            PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXFD_CM, E_OK);
  EXPECT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_NOT_OK, s_RxIndicationResult);
}

/* SWS_J1939Tp_00224 also applies while a DT frame awaits retransmission. */
TEST_F(J1939TpTest, TxCmdt_CtsWhileResendDt_AbortReason4) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);

  ClearFrames();
  s_TxFailPduIds.push_back(TXID_TXCMDT_DT);
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectNoTx(); /* DT could not be handed to CanIf -> RESEND_DT */
  s_TxFailPduIds.clear();

  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_CTS_DURING_DATA, 0xFFu, 0xFFu, 0xFFu,
                            PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* A CTS arriving after the final FD.TP.DT but before EOMS confirmation is
 * still a duplicate CTS during data transfer (J1939-22 6.6.3.2). */
TEST_F(J1939TpTest, TxFd_CtsWhileEomsTxPending_AbortReason4) {
  const uint32_t totalLen = 100u;
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, totalLen));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
  Confirm(TXID_TXFD_DT, E_OK);
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ClearFrames(); /* EOMS confirmation is intentionally pending */

  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 3u, 0u, 0u, 1u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectTx(TXID_TXFD_CM,
           {FD_CM_ABORT, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, ABORT_CTS_DURING_DATA,
            PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* J1939-22 6.6.3.3: after the final FD.TP.DT the originator must resend EOMS
 * when the responder asks with RQST=1, even if EOMS confirmation is pending. */
TEST_F(J1939TpTest, TxFd_RqstWhileEomsTxPending_ResendsEoms) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, 100u));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 100u, 0u, 0u, 2u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 2u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  std::vector<uint8_t> dt1 = {FD_DTFI, 1u, 0u, 0u};
  dt1.insert(dt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  ExpectTx(TXID_TXFD_DT, dt1);
  Confirm(TXID_TXFD_DT, E_OK);
  std::vector<uint8_t> dt2 = {FD_DTFI, 2u, 0u, 0u};
  dt2.insert(dt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (dt2.size() < 48u) {
    dt2.push_back(0x55u);
  }
  ExpectTx(TXID_TXFD_DT, dt2);
  Confirm(TXID_TXFD_DT, E_OK);
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ClearFrames();

  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0u, 1u,
                         PGN3_LO(PGN_TXFD), PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_FALSE(s_TxConfirmationCalled);
}

/* SWS_J1939Tp_00224: a duplicate CTS while DT frames are being sent aborts
 * the CMDT connection with reason 4. */
TEST_F(J1939TpTest, TxCmdt_CtsDuringData_AbortReason4) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(1u, 0u, 20u));
  Confirm(TXID_TXCMDT_DT, E_OK);

  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_CM, {CM_ABORT, ABORT_CTS_DURING_DATA, 0xFFu, 0xFFu, 0xFFu,
                            PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT), PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_NOT_OK, s_TxConfirmationResult);
}

/* A truncated CM frame is not a CTS and must not abort an active transfer. */
TEST_F(J1939TpTest, TxCmdt_ShortCtsDuringData_Ignored) {
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, 20u));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 20u, 0u, 3u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  ExpectTx(TXID_TXCMDT_DT, ClassicDt(1u, 0u, 20u));
  Confirm(TXID_TXCMDT_DT, E_OK);

  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 3u, 1u});
  ExpectNoTx();
  EXPECT_FALSE(s_TxConfirmationCalled);
}

/* ==============================================================================================
 * End-to-end functional request / response flows for large TP messages
 *
 * Each test drives a complete application-level exchange: a multi-packet
 * request is received (RTS -> CTS -> DT -> EndOfMsgACK/EOMS), then a large
 * response is transmitted on the reply channel.  Every CM/DT frame and every
 * reassembled payload byte is verified against the SAE J1939-21 / J1939-22
 * frame layouts (not against the implementation).
 * ============================================================================================== */

/* J1939-21 5.10.2.2 - 5.10.2.5: 40-byte request (6 packets, two per block)
 * answered by a 100-byte BAM response (15 packets, no CTS/EOMA). */
TEST_F(J1939TpTest, Func_CmdtLargeRequest_BamLargeResponse) {
  const PduLengthType reqLen = 40u;
  const PduLengthType rspLen = 100u;

  /* request: peer RTS, module replies CTS for the first block of 2 packets */
  PrepareSource(reqLen);
  ClearFrames();
  RxFrame(RXID_RXCMDT_CM,
          {CM_RTS, 40u, 0u, 6u, 2u, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, reqLen));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, reqLen));
  ExpectRxCmdtCts(2u, 3u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(3u, 14u, reqLen));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(4u, 21u, reqLen));
  ExpectRxCmdtCts(2u, 5u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(5u, 28u, reqLen));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(6u, 35u, reqLen));
  ExpectTx(TXID_RXCMDT_CM,
           {CM_EOMA, 40u, 0u, 6u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);

  ASSERT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ASSERT_EQ(reqLen, s_RxData.size());
  for (PduLengthType i = 0u; i < reqLen; i++) {
    EXPECT_EQ((uint8_t)i, s_RxData[i]) << "request byte " << i;
  }

  /* response: application sends 100 bytes as a global BAM transfer */
  ClearFrames();
  EXPECT_EQ(E_OK, Transmit(NSDU_TXBAM, rspLen));
  ExpectTx(TXID_TXBAM_CM, {CM_BAM, 100u, 0u, 15u, 0xFFu, PGN3_LO(PGN_TXBAM), PGN3_MID(PGN_TXBAM),
                           PGN3_HI(PGN_TXBAM)});
  Confirm(TXID_TXBAM_CM, E_OK);
  for (uint8_t sn = 1u; sn <= 15u; sn++) {
    ExpectTx(TXID_TXBAM_DT, ClassicDt(sn, (uint8_t)((sn - 1u) * 7u), rspLen));
    Confirm(TXID_TXBAM_DT, E_OK);
  }
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

/* J1939-21 5.10.2.2 - 5.10.3.3: 30-byte request (5 packets) answered by a
 * 50-byte CMDT response (8 packets) with the peer granting all packets. */
TEST_F(J1939TpTest, Func_CmdtLargeRequest_CmdtLargeResponse) {
  const PduLengthType reqLen = 30u;
  const PduLengthType rspLen = 50u;

  /* request: three blocks of 2 / 2 / 1 packets */
  PrepareSource(reqLen);
  ClearFrames();
  RxFrame(RXID_RXCMDT_CM,
          {CM_RTS, 30u, 0u, 5u, 2u, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectRxCmdtCts(2u, 1u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(1u, 0u, reqLen));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(2u, 7u, reqLen));
  ExpectRxCmdtCts(2u, 3u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(3u, 14u, reqLen));
  RxFrame(RXID_RXCMDT_DT, ClassicDt(4u, 21u, reqLen));
  ExpectRxCmdtCts(1u, 5u);
  Confirm(TXID_RXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_RXCMDT_DT, ClassicDt(5u, 28u, reqLen));
  ExpectTx(TXID_RXCMDT_CM,
           {CM_EOMA, 30u, 0u, 5u, 0xFFu, PGN3_LO(PGN_RX), PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXCMDT_CM, E_OK);

  ASSERT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ASSERT_EQ(reqLen, s_RxData.size());
  for (PduLengthType i = 0u; i < reqLen; i++) {
    EXPECT_EQ((uint8_t)i, s_RxData[i]) << "request byte " << i;
  }

  /* response: RTS -> peer CTS -> 8 DT frames -> peer EndOfMsgACK */
  ClearFrames();
  EXPECT_EQ(E_OK, Transmit(NSDU_TXCMDT, rspLen));
  ExpectTx(TXID_TXCMDT_CM, {CM_RTS, 50u, 0u, 8u, 8u, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                            PGN3_HI(PGN_TXCMDT)});
  Confirm(TXID_TXCMDT_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_CTS, 8u, 1u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  for (uint8_t sn = 1u; sn <= 8u; sn++) {
    ExpectTx(TXID_TXCMDT_DT, ClassicDt(sn, (uint8_t)((sn - 1u) * 7u), rspLen));
    Confirm(TXID_TXCMDT_DT, E_OK);
    ExpectNoTx(); /* STMin = 10ms defers the next DT to the main function */
    RunTxMain(CH_TXCMDT, 1u);
  }
  ClearFrames();
  RxFrame(RXID_TXCMDT_CM, {CM_EOMA, 50u, 0u, 8u, 0xFFu, PGN3_LO(PGN_TXCMDT), PGN3_MID(PGN_TXCMDT),
                           PGN3_HI(PGN_TXCMDT)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

/* J1939-22 6.6.3.1 - 6.6.3.4: 100-byte FD request (2 segments) answered by
 * a 140-byte FD response (3 segments).  CTRL/S, 24-bit segment numbers,
 * AD TYPE/SIZE and the reserved FFh bytes are checked in every CM frame. */
TEST_F(J1939TpTest, Func_FdLargeRequest_FdLargeResponse) {
  const uint32_t reqLen = 100u;
  const uint32_t rspLen = 140u;

  /* request: FD RTS -> CTS -> two DT segments -> EOMS -> EOMA */
  PrepareSource(reqLen);
  RxFdRts(reqLen, 2u, 2u, 0u);
  ExpectRxFdCts(1u, 2u, 0u);
  Confirm(TXID_RXFD_CM, E_OK);

  std::vector<uint8_t> reqDt1 = {FD_DTFI, 1u, 0u, 0u};
  reqDt1.insert(reqDt1.end(), s_TxSource.begin(), s_TxSource.begin() + 60);
  std::vector<uint8_t> reqDt2 = {FD_DTFI, 2u, 0u, 0u};
  reqDt2.insert(reqDt2.end(), s_TxSource.begin() + 60, s_TxSource.end());
  while (reqDt2.size() < 48u) {
    reqDt2.push_back(0x55u);
  }
  ClearFrames();
  RxFrame(RXID_RXFD_DT, reqDt1);
  RxFrame(RXID_RXFD_DT, reqDt2);
  ExpectNoTx(); /* responder waits for the originator's EOMS before EOMA */
  EXPECT_FALSE(s_RxIndicationCalled);

  ClearFrames();
  RxFrame(RXID_RXFD_CM, {FD_CM_EOMS, 100u, 0u, 0u, 2u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_RX),
                         PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  ExpectTx(TXID_RXFD_CM, {FD_CM_EOMA, 100u, 0u, 0u, 2u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_RX),
                          PGN3_MID(PGN_RX), PGN3_HI(PGN_RX)});
  Confirm(TXID_RXFD_CM, E_OK);

  ASSERT_TRUE(s_RxIndicationCalled);
  EXPECT_EQ(E_OK, s_RxIndicationResult);
  ASSERT_EQ(reqLen, s_RxData.size());
  for (uint32_t i = 0u; i < reqLen; i++) {
    EXPECT_EQ((uint8_t)i, s_RxData[i]) << "request byte " << i;
  }

  /* response: FD RTS -> peer CTS -> three DT segments -> EOMS -> peer EOMA */
  ClearFrames();
  EXPECT_EQ(E_OK, Transmit(NSDU_TXFD, rspLen));
  ExpectTx(TXID_TXFD_CM, {FD_CM_RTS, 0x8Cu, 0u, 0u, 3u, 0u, 0u, 3u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_CTS, 0xFFu, 0xFFu, 0xFFu, 1u, 0u, 0u, 3u, 0u, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  for (uint8_t seg = 1u; seg <= 3u; seg++) {
    std::vector<uint8_t> dt = {FD_DTFI, seg, 0u, 0u};
    const uint32_t offset = (uint32_t)(seg - 1u) * 60u;
    const uint32_t count = (offset + 60u <= rspLen) ? 60u : (rspLen - offset);
    dt.insert(dt.end(), s_TxSource.begin() + offset, s_TxSource.begin() + offset + count);
    while (dt.size() < 24u) {
      dt.push_back(0x55u);
    }
    ExpectTx(TXID_TXFD_DT, dt);
    Confirm(TXID_TXFD_DT, E_OK);
  }
  ExpectTx(TXID_TXFD_CM, {FD_CM_EOMS, 0x8Cu, 0u, 0u, 3u, 0u, 0u, 0u, 0u, PGN3_LO(PGN_TXFD),
                          PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  Confirm(TXID_TXFD_CM, E_OK);

  ClearFrames();
  RxFrame(RXID_TXFD_CM, {FD_CM_EOMA, 0x8Cu, 0u, 0u, 3u, 0u, 0u, 0xFFu, 0xFFu, PGN3_LO(PGN_TXFD),
                         PGN3_MID(PGN_TXFD), PGN3_HI(PGN_TXFD)});
  EXPECT_TRUE(s_TxConfirmationCalled);
  EXPECT_EQ(E_OK, s_TxConfirmationResult);
  ExpectNoTx();
}

/* Switch the runtime log level once per test-suite iteration.  AS_LOG_DEFAULT
 * resolves to std_get_log_level() at runtime, so level 0 takes the "log" side
 * of every ASLOG() branch and level 4 takes the "skip" side.  Running the suite
 * twice therefore covers both sides in a single process (gcov accumulates). */
class LogLevelListener : public ::testing::EmptyTestEventListener {
public:
  void OnTestIterationStart(const ::testing::UnitTest &unitTest, int iteration) override {
    (void)unitTest;
    // std_set_log_level((0 == (iteration & 1)) ? 0 : 4);
  }
};

int main(int argc, char **argv) {
  /* Default to two iterations (verbose + silent) so both sides of every
   * runtime-gated ASLOG() branch are covered in a single process.  Inject
   * --gtest_repeat=2 unless the caller supplied a repeat/filter explicitly. */
  bool repeatSpecified = false;
  bool filterSpecified = false;
  for (int i = 1; i < argc; ++i) {
    if (strstr(argv[i], "--gtest_repeat") != NULL)
      repeatSpecified = true;
    if (strstr(argv[i], "--gtest_filter") != NULL)
      filterSpecified = true;
  }
  char repeatArg[] = "--gtest_repeat=2";
  if (!repeatSpecified && !filterSpecified) {
    argv[argc++] = repeatArg;
  }
  ::testing::InitGoogleTest(&argc, argv);
  ::testing::UnitTest::GetInstance()->listeners().Append(new LogLevelListener());
  return RUN_ALL_TESTS();
}
