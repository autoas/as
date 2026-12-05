/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2024 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "J1939Tp_Priv.h"
#include "J1939Tp.h"
#include "J1939Tp_Cfg.h"
#include "CanIf_Cfg.h"
/* ================================ [ MACROS    ] ============================================== */
#define J1939TP_NUM_PDU_PER_CHANNEL 4
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern void CanIf_J1939TpReconfig(uint8_t channel, J1939Tp_ParamType *params);
extern void PduR_J1939TpReConfig(uint8_t channel);
/* ================================ [ DATAS     ] ============================================== */
static J1939Tp_RxChannelContextType J1939Tp_RxChannelContexts[J1939TP_MAX_CHANNELS];
static uint8_t u8RxData[J1939TP_MAX_CHANNELS][64];
J1939Tp_RxPgType J1939Tp_RxPgs[J1939TP_MAX_CHANNELS][1];
static J1939Tp_RxChannelType J1939Tp_RxChannels[J1939TP_MAX_CHANNELS];
static J1939Tp_TxChannelContextType J1939Tp_TxChannelContexts[J1939TP_MAX_CHANNELS];
static uint8_t u8TxData[J1939TP_MAX_CHANNELS][64];
J1939Tp_TxPgType J1939Tp_TxPgs[J1939TP_MAX_CHANNELS][1];
static J1939Tp_TxNSduType J1939Tp_TxNSdus[J1939TP_MAX_CHANNELS];
static J1939Tp_TxChannelType J1939Tp_TxChannels[J1939TP_MAX_CHANNELS];

static J1939Tp_RxPduInfoType
  J1939Tp_RxPduInfos_C[J1939TP_MAX_CHANNELS * J1939TP_NUM_PDU_PER_CHANNEL];
static J1939Tp_TxPduInfoType
  J1939Tp_TxPduInfos_C[J1939TP_MAX_CHANNELS * J1939TP_NUM_PDU_PER_CHANNEL];

static J1939Tp_PduInfoType J1939Tp_RxPduInfos[J1939TP_MAX_CHANNELS * J1939TP_NUM_PDU_PER_CHANNEL];
static J1939Tp_PduInfoType J1939Tp_TxPduInfos[J1939TP_MAX_CHANNELS * J1939TP_NUM_PDU_PER_CHANNEL];
const J1939Tp_ConfigType J1939Tp_Config = {
  J1939Tp_RxChannels,
  J1939Tp_TxChannels,
  J1939Tp_TxNSdus,
  J1939Tp_RxPduInfos,
  J1939Tp_TxPduInfos,
  ARRAY_SIZE(J1939Tp_RxChannels),
  ARRAY_SIZE(J1939Tp_TxChannels),
  ARRAY_SIZE(J1939Tp_TxNSdus),
  ARRAY_SIZE(J1939Tp_RxPduInfos),
  ARRAY_SIZE(J1939Tp_TxPduInfos),
};
/* ================================ [ LOCALS    ] ============================================== */
INITIALIZER(_isotp_j1939tp_init) {
  int i;
  for (i = 0; i < J1939TP_MAX_CHANNELS; i++) {
    J1939Tp_TxChannels[i].Context = &J1939Tp_TxChannelContexts[i];
    J1939Tp_TxChannels[i].Data = u8TxData[i];
    J1939Tp_TxChannels[i].TxPgs = J1939Tp_TxPgs[i];
    J1939Tp_TxChannels[i].NumOfTxPgs = 1;
    J1939Tp_TxNSdus[i].Channel = i;
    J1939Tp_TxNSdus[i].PgIndex = 0;
    J1939Tp_TxPgs[i][0].PduR_TxPduId = 2 * CANTP_MAX_CHANNELS + i;
    J1939Tp_TxPgs[i][0].CanIf_TxDirectNPdu = CANTP_MAX_CHANNELS + 3 * i + 2;
    J1939Tp_TxChannels[i].CanIf_TxCmNPdu = CANTP_MAX_CHANNELS + 3 * i + 0;
    J1939Tp_TxChannels[i].CanIf_TxDtNPdu = CANTP_MAX_CHANNELS + 3 * i + 1;
    J1939Tp_TxChannels[i].STMin = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(50);
    J1939Tp_TxChannels[i].Tr = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(200);
    J1939Tp_TxChannels[i].T1 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(750);
    J1939Tp_TxChannels[i].T2 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(1250);
    J1939Tp_TxChannels[i].T3 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(1250);
    J1939Tp_TxChannels[i].T4 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(1050);
    J1939Tp_TxChannels[i].T5 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(3000);
    J1939Tp_TxChannels[i].TxProtocol = J1939TP_PROTOCOL_CMDT;
    J1939Tp_TxChannels[i].TxMaxPacketsPerBlock = 8;
    J1939Tp_TxChannels[i].LinkLayerDataLength = 8;
    J1939Tp_TxChannels[i].S = 0;
    J1939Tp_TxChannels[i].ADType = 0;
    J1939Tp_TxChannels[i].Padding = 0x55;
  }

  for (i = 0; i < J1939TP_MAX_CHANNELS; i++) {
    J1939Tp_RxChannels[i].Context = &J1939Tp_RxChannelContexts[i];
    J1939Tp_RxChannels[i].Data = u8RxData[i];
    J1939Tp_RxChannels[i].RxPgs = J1939Tp_RxPgs[i];
    J1939Tp_RxChannels[i].NumOfRxPgs = 1;
    J1939Tp_RxPgs[i][0].PduR_RxPduId = CANTP_MAX_CHANNELS * 2 + J1939TP_MAX_CHANNELS + i;
    J1939Tp_RxChannels[i].CanIf_TxCmNPdu = CANTP_MAX_CHANNELS + 3 * i + 3;
    J1939Tp_RxChannels[i].Tr = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(200);
    J1939Tp_RxChannels[i].T1 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(750);
    J1939Tp_RxChannels[i].T2 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(1250);
    J1939Tp_RxChannels[i].T3 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(1250);
    J1939Tp_RxChannels[i].T4 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(1050);
    J1939Tp_RxChannels[i].RxProtocol = J1939TP_PROTOCOL_CMDT;
    J1939Tp_RxChannels[i].RxPacketsPerBlock = 8;
    J1939Tp_RxChannels[i].LinkLayerDataLength = 8;
    J1939Tp_RxChannels[i].S = 0;
    J1939Tp_RxChannels[i].ADType = 0;
    J1939Tp_RxChannels[i].Padding = 0x55;
  }

  for (i = 0; i < J1939TP_MAX_CHANNELS; i++) {
    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i].ChannelType = J1939TP_TX_CHANNEL;
    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i].TxPduInfo =
      &J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i];
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i].PacketType = J1939TP_PACKET_CM;
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i].TxChannel = i;

    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].ChannelType = J1939TP_TX_CHANNEL;
    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].TxPduInfo =
      &J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 1];
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].PacketType = J1939TP_PACKET_DT;
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].TxChannel = i;

    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].ChannelType = J1939TP_TX_CHANNEL;
    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].TxPduInfo =
      &J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2];
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].PacketType = J1939TP_PACKET_DIRECT;
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].TxChannel = i;
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].NSduIndex = i;

    /* For a Tx Channel, it needs a CM_CTS RX */
    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].ChannelType = J1939TP_TX_CHANNEL;
    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].TxPduInfo =
      &J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 3];
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].PacketType = J1939TP_PACKET_CM;
    J1939Tp_TxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].TxChannel = i;
  }

  for (i = 0; i < J1939TP_MAX_CHANNELS; i++) {
    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i].ChannelType = J1939TP_RX_CHANNEL;
    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i].RxPduInfo =
      &J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i];
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i].PacketType = J1939TP_PACKET_CM;
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i].RxChannel = i;

    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].ChannelType = J1939TP_RX_CHANNEL;
    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].RxPduInfo =
      &J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 1];
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].PacketType = J1939TP_PACKET_DT;
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 1].RxChannel = i;

    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].ChannelType = J1939TP_RX_CHANNEL;
    J1939Tp_RxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].RxPduInfo =
      &J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2];
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].PacketType = J1939TP_PACKET_DIRECT;
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].RxChannel = i;
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 2].PgIndex = 0;

    /* For a Rx Channel, it needs a CM_CTS TX */
    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].ChannelType = J1939TP_RX_CHANNEL;
    J1939Tp_TxPduInfos[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].RxPduInfo =
      &J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 3];
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].PacketType = J1939TP_PACKET_CM;
    J1939Tp_RxPduInfos_C[J1939TP_NUM_PDU_PER_CHANNEL * i + 3].RxChannel = i;
  }
}
/* ================================ [ FUNCTIONS ] ============================================== */
void J1939Tp_ReConfig(uint8_t channel, J1939Tp_ParamType *params) {
  if (channel < J1939TP_MAX_CHANNELS) {
    J1939Tp_TxChannels[channel].STMin = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->STMin);
    J1939Tp_TxChannels[channel].Tr = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->Tr);
    J1939Tp_TxChannels[channel].T1 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T1);
    J1939Tp_TxChannels[channel].T2 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T2);
    J1939Tp_TxChannels[channel].T3 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T3);
    J1939Tp_TxChannels[channel].T4 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T4);
    J1939Tp_TxChannels[channel].TxProtocol = params->protocol;
    J1939Tp_TxChannels[channel].TxMaxPacketsPerBlock = params->TxMaxPacketsPerBlock;
    J1939Tp_TxChannels[channel].LinkLayerDataLength = params->LinkLayerDataLength;

    J1939Tp_RxChannels[channel].Tr = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->Tr);
    J1939Tp_RxChannels[channel].T1 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T1);
    J1939Tp_RxChannels[channel].T2 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T2);
    J1939Tp_RxChannels[channel].T3 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T3);
    J1939Tp_RxChannels[channel].T4 = J1939TP_CONVERT_MS_TO_MAIN_CYCLES(params->T4);
    J1939Tp_RxChannels[channel].RxProtocol = params->protocol;
    J1939Tp_RxChannels[channel].RxPacketsPerBlock = params->TxMaxPacketsPerBlock;
    J1939Tp_RxChannels[channel].LinkLayerDataLength = params->LinkLayerDataLength;

    PduR_J1939TpReConfig(channel);
    CanIf_J1939TpReconfig(channel, params);
  }
}

void J1939Tp_SetTxPgPGN(uint8_t channel, uint32_t pgN) {
  if (channel < J1939TP_MAX_CHANNELS) {
    J1939Tp_TxPgs[channel][0u].PgPGN = pgN;
  }
}

void J1939Tp_SetRxPgPGN(uint8_t channel, uint32_t pgN) {
  if (channel < J1939TP_MAX_CHANNELS) {
    J1939Tp_RxPgs[channel][0u].PgPGN = pgN;
  }
}

uint32_t J1939Tp_GetTxPgPGN(uint8_t channel) {
  uint32_t pgN = 0u;

  if (channel < J1939TP_MAX_CHANNELS) {
    pgN = J1939Tp_TxPgs[channel][0u].PgPGN;
  }

  return pgN;
}

uint32_t J1939Tp_GetRxPgPGN(uint8_t channel) {
  uint32_t pgN = 0u;

  if (channel < J1939TP_MAX_CHANNELS) {
    pgN = J1939Tp_RxPgs[channel][0u].PgPGN;
  }

  return pgN;
}
