/* Minimal CanIf_Cfg.h stub for the gtest_J1939Tp build: the generated
 * J1939Tp_Cfg.c includes "CanIf_Cfg.h" for the CanIf TX PDU ids of the
 * CM/DT/DIRECT N-PDUs. The test stubs CanIf_Transmit, so only the PDU id
 * macros are needed.
 *
 * The id values below match the PDU enumeration produced by the J1939Tp
 * config generator (tools/generator/J1939Tp.py) for the channel set in
 * J1939Tp.json:
 *   TxChannels: TXCMDT(CMDT), TXBAM(BAM), TXFD(CMDT) -> CM/DT/DIRECT each
 *   RxChannels: RXCMDT(CMDT), RXBAM(BAM), RXFD(CMDT) -> one CM TX pdu each
 */
#ifndef CANIF_CFG_H
#define CANIF_CFG_H

/* TXCMDT (CMDT TX channel 0) */
#define CANIF_TXCMDT_CM_TX 0u
#define CANIF_TXCMDT_DT_TX 1u
#define CANIF_TXCMDT_DIRECT_TX 2u
/* TXBAM (BAM TX channel 1) */
#define CANIF_TXBAM_CM_TX 3u
#define CANIF_TXBAM_DT_TX 4u
#define CANIF_TXBAM_DIRECT_TX 5u
/* TXFD (CMDT TX channel 2, CAN FD LL_DL=64) */
#define CANIF_TXFD_CM_TX 6u
#define CANIF_TXFD_DT_TX 7u
#define CANIF_TXFD_DIRECT_TX 8u
/* TXBAMFD (BAM TX channel 3, CAN FD LL_DL=64) */
#define CANIF_TXBAMFD_CM_TX 9u
#define CANIF_TXBAMFD_DT_TX 10u
#define CANIF_TXBAMFD_DIRECT_TX 11u
/* Per-PG DIRECT N-PDUs appended after the channel-level tables */
#define CANIF_TXCMDT_ALT_DIRECT_TX 14u
#define CANIF_RXCMDT_ALT_DIRECT_RX 11u
#define CANIF_RXBAM_ALT_DIRECT_RX 12u

/* CM N-PDUs used by the RX channels to answer the originator (CTS/EOMA/ABORT) */
#define CANIF_RXCMDT_CM_TX 12u
#define CANIF_RXFD_CM_TX 13u

#endif /* CANIF_CFG_H */
