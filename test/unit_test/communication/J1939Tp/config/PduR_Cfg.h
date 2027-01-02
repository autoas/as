/* Minimal PduR_Cfg.h stub for the gtest_J1939Tp build: the generated
 * J1939Tp_Cfg.c includes "PduR_Cfg.h" for the PduR PDU ids handed to the
 * PduR_J1939Tp* callbacks. The test stubs those callbacks, so only the id
 * macros are needed. The values are arbitrary but unique. */
#ifndef PDUR_CFG_H
#define PDUR_CFG_H

#define PDUR_TXCMDT_TX 0u
#define PDUR_TXCMDT_ALT_TX 7u
#define PDUR_TXBAM_TX 1u
#define PDUR_TXFD_TX 2u
#define PDUR_TXBAMFD_TX 3u
#define PDUR_RXCMDT_RX 4u
#define PDUR_RXBAM_RX 5u
#define PDUR_RXFD_RX 6u
#define PDUR_RXCMDT_ALT_RX 8u
#define PDUR_RXBAM_ALT_RX 9u

#endif /* PDUR_CFG_H */
