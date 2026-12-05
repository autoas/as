/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * J1939Tp - platform independent J1939Tp BAM/CMDT application example.
 *
 * The generated configuration in this directory wires four Com transmit
 * messages (DM1/DM1B for BAM/CMDT, 112 bytes each) to two J1939Tp TX channels,
 * and four Com receive messages (DM2/DM2B for BAM/CMDT) to two J1939Tp RX
 * channels. Each channel maps two PGNs to its own RxPg table, so the CM payload
 * selects the PduR RxPduId and therefore the Com message notified on reception.
 * The application alternates through all four configured TX PGs via their Com
 * Message PDU IDs once per second, covering both BAM and CMDT channels, and
 * logs the reassembled RX payload. A new transmission is only started after
 * Com reports the previous TP session done, so a slow CMDT peer cannot overlap
 * two sessions on the same TX channel.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Com.h"
#include "Com_Cfg.h"
#include "J1939Tp.h"
#include "J1939Tp_Cfg.h"
#include "Std_Debug.h"
#include "Std_Timer.h"
#include "Std_Types.h"
/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_J1939TP 1
#define J1939TP_APP_PAYLOAD_LENGTH 112u
#define J1939TP_APP_TX_PERIOD_US 1000000u
#define J1939TP_APP_NUM_TX_MSGS 4u
#define J1939TP_APP_DM1_BAM_PGN 65226u
#define J1939TP_APP_DM1B_BAM_PGN 65228u
#define J1939TP_APP_DM1_CMDT_PGN 65227u
#define J1939TP_APP_DM1B_CMDT_PGN 65229u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static Std_TimerType lTxTimer;
static uint8_t u8TxPayload[J1939TP_APP_PAYLOAD_LENGTH];
static uint8_t u8TxMsgIndex;
static boolean isTxPending = FALSE;
/* ================================ [ LOCALS    ] ============================================== */
static void J1939Tp_AppRxLog(Com_SignalIdType signalId, const char *message) {
  uint8_t data[J1939TP_APP_PAYLOAD_LENGTH];
  uint16_t length = J1939TP_APP_PAYLOAD_LENGTH;
  uint16_t i;
  Std_ReturnType retSignal = E_NOT_OK;

  retSignal = Com_ReceiveDynSignal(signalId, data, &length);
  if (length > J1939TP_APP_PAYLOAD_LENGTH) {
    length = J1939TP_APP_PAYLOAD_LENGTH;
  }
  ASLOG(J1939TP, ("[J1939Tp] %s RX len %u: ", message, (unsigned)length));
  if (E_OK == retSignal) {
    for (i = 0u; i < length; i++) {
      PRINTF("%02X ", data[i]);
    }
    PRINTF("\n");
  } else {
    ASLOG(ERROR, ("[J1939Tp] %s dyn signal read failed %d\n", message, retSignal));
  }
}

static void J1939Tp_AppTransmit(void) {
  uint16_t i;
  uint32_t pgPGN;
  const char *mode;
  const char *message;
  PduIdType comPduId;
  Com_SignalIdType signalId;
  Std_ReturnType retSignal = E_NOT_OK;
  Std_ReturnType retTrigger = E_NOT_OK;

  if (FALSE == isTxPending) {
    switch (u8TxMsgIndex) {
    case 0u:
      mode = "BAM";
      message = "DM1_BAM";
      comPduId = COM_CAN0_DM1_BAM_TX;
      signalId = COM_SID_DM1_BAM_DTC;
      pgPGN = J1939TP_APP_DM1_BAM_PGN;
      break;
    case 1u:
      mode = "BAM";
      message = "DM1B_BAM";
      comPduId = COM_CAN0_DM1B_BAM_TX;
      signalId = COM_SID_DM1B_BAM_DTC;
      pgPGN = J1939TP_APP_DM1B_BAM_PGN;
      break;
    case 2u:
      mode = "CMDT";
      message = "DM1_CMDT";
      comPduId = COM_CAN0_DM1_CMDT_TX;
      signalId = COM_SID_DM1_CMDT_DTC;
      pgPGN = J1939TP_APP_DM1_CMDT_PGN;
      break;
    case 3u:
    default:
      mode = "CMDT";
      message = "DM1B_CMDT";
      comPduId = COM_CAN0_DM1B_CMDT_TX;
      signalId = COM_SID_DM1B_CMDT_DTC;
      pgPGN = J1939TP_APP_DM1B_CMDT_PGN;
      break;
    }

    for (i = 0u; i < J1939TP_APP_PAYLOAD_LENGTH; i++) {
      u8TxPayload[i] = (uint8_t)(pgPGN + i);
    }

    retSignal = Com_SendDynSignal(signalId, u8TxPayload, J1939TP_APP_PAYLOAD_LENGTH);
    if (E_OK == retSignal) {
      retTrigger = Com_TriggerIPDUSend(comPduId);
    }

    if (E_OK == retTrigger) {
      isTxPending = TRUE;
      ASLOG(J1939TP, ("[J1939Tp] %s %s TX PgPGN 0x%06" PRIx32 " len %u\n", mode, message, pgPGN,
                      (unsigned)J1939TP_APP_PAYLOAD_LENGTH));
    } else {
      ASLOG(ERROR, ("[J1939Tp] %s %s TX failed signal=%d trigger=%d\n", mode, message, retSignal,
                    retTrigger));
    }

    u8TxMsgIndex++;
    if (J1939TP_APP_NUM_TX_MSGS <= u8TxMsgIndex) {
      u8TxMsgIndex = 0u;
    }
  }
}
/* ================================ [ FUNCTIONS ] ============================================== */
void User_Init(void) {
  uint16_t i;

  for (i = 0u; i < J1939TP_APP_PAYLOAD_LENGTH; i++) {
    u8TxPayload[i] = (uint8_t)(J1939TP_APP_DM1_BAM_PGN + i);
  }
  Std_TimerInit(&lTxTimer, J1939TP_APP_TX_PERIOD_US);
  ASLOG(INFO, ("[J1939Tp] BAM/CMDT example: DM1 TX every 1 s, DM2 RX logged on completion\n"));
}

void User_MainTask10ms(void) {
  boolean isTimeout;

  isTimeout = Std_IsTimerTimeout(&lTxTimer);
  if (TRUE == isTimeout) {
    J1939Tp_AppTransmit();
    Std_TimerSet(&lTxTimer, J1939TP_APP_TX_PERIOD_US);
  }
}

void J1939Tp_DM1_TxDone(void) {
  isTxPending = FALSE;
}

void J1939Tp_DM2_BAM_RxNotification(void) {
  J1939Tp_AppRxLog(COM_SID_DM2_BAM_DTC, "DM2_BAM");
}

void J1939Tp_DM2B_BAM_RxNotification(void) {
  J1939Tp_AppRxLog(COM_SID_DM2B_BAM_DTC, "DM2B_BAM");
}

void J1939Tp_DM2_CMDT_RxNotification(void) {
  J1939Tp_AppRxLog(COM_SID_DM2_CMDT_DTC, "DM2_CMDT");
}

void J1939Tp_DM2B_CMDT_RxNotification(void) {
  J1939Tp_AppRxLog(COM_SID_DM2B_CMDT_DTC, "DM2B_CMDT");
}
