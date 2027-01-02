/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Host loopback EthAc adapter for running gtest_SomeIp over TcpIpV2.
 * Ethernet frames are tunneled as UDP datagrams on 127.0.0.1 between the
 * gtest client process and the SomeIpTestServer process (role selected by
 * V2_ETH_ROLE=0/1), so TcpIpV2 sees real Ethernet frames without Npcap.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Eth_Config.h"
#include "EthIf.h"
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <fcntl.h>
#define v2_sock_t SOCKET
#define V2_INVALID_SOCKET INVALID_SOCKET
#define v2_close closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define v2_sock_t int
#define V2_INVALID_SOCKET (-1)
#define v2_close close
#endif
/* ================================ [ MACROS    ] ============================================== */
#define V2_ETH_TAG_SIZE 4u
#define V2_ETH_PORT_A 34567u
#define V2_ETH_PORT_B 34568u
#define V2_ETH_MAX_RX_PER_CALL 32u
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static Eth_CtrlContextType v2EthCtrlCtx;
static EthAc_ChannelContextType v2EthAcCtx;
static const uint8 v2EthMac[ETH_MAC_ADDR_LENGTH] = {0xDEu, 0xADu, 0xBEu,
                                                    0xEFu, 0xFEu, 0xEDu};
static const uint8 v2EthBroadcastMac[ETH_MAC_ADDR_LENGTH] = {0xFFu, 0xFFu, 0xFFu,
                                                             0xFFu, 0xFFu, 0xFFu};
static const EthAc_ChannelConfigType v2EthAcConfig = {0u, &v2EthAcCtx, "loopback", TRUE};
static const Eth_CtrlConfigType v2EthCtrlConfigs[] = {
  {0u, &v2EthCtrlCtx, (void *)&v2EthAcConfig, v2EthMac, 1u}
};
const Eth_ConfigType Eth_Config = {1u, v2EthCtrlConfigs};

static v2_sock_t v2EthSock = V2_INVALID_SOCKET;
static uint16_t v2EthLocalPort = V2_ETH_PORT_A;
static uint32_t v2EthTag = 1u;
static boolean v2EthPeerSeen = FALSE;
/* ================================ [ LOCALS    ] ============================================== */
static void V2Eth_SendToPort(v2_sock_t sock, uint16_t port, const uint8_t *buf, int len) {
  struct sockaddr_in addr;

  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  (void)sendto(sock, (const char *)buf, len, 0, (struct sockaddr *)&addr, sizeof(addr));
}

static void V2Eth_Open(void) {
  struct sockaddr_in addr;
  const char *role = getenv("V2_ETH_ROLE");
  int ret;

#ifdef _WIN32
  WSADATA wsa;
  ret = WSAStartup(MAKEWORD(2, 2), &wsa);
  if (0 != ret) {
    return;
  }
#endif
  if ((NULL != role) && ('1' == role[0])) {
    v2EthLocalPort = V2_ETH_PORT_B;
    v2EthTag = 2u;
  }
  v2EthSock = socket(AF_INET, SOCK_DGRAM, 0);
  if (V2_INVALID_SOCKET == v2EthSock) {
    return;
  }
  /* Do not set SO_REUSEADDR: on Windows it makes UDP datagrams leak across
   * distinct loopback ports and triggers WSAECONNRESET from ICMP Port
   * Unreachable. Each role binds its own dedicated port. */
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(v2EthLocalPort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  ret = bind(v2EthSock, (struct sockaddr *)&addr, sizeof(addr));
  if (0 != ret) {
    v2_close(v2EthSock);
    v2EthSock = V2_INVALID_SOCKET;
    return;
  }
  /* SOME/IP TP bursts can enqueue many Ethernet frames between two 10ms
   * MainFunction cycles; enlarge the UDP receive queue so none are dropped. */
  {
    int rcvBuf = 262144;
    (void)setsockopt(v2EthSock, SOL_SOCKET, SO_RCVBUF, (const char *)&rcvBuf, sizeof(rcvBuf));
  }
  /* Eth_AcReceive() is called from EthIf_MainFunctionRx(); recvfrom() must
   * never block the MainFunction loop when no frame is pending. */
#ifdef _WIN32
  {
    u_long nonBlock = 1u;
    (void)ioctlsocket(v2EthSock, FIONBIO, &nonBlock);
  }
#else
  {
    int flags = fcntl(v2EthSock, F_GETFL, 0);
    (void)fcntl(v2EthSock, F_SETFL, flags | O_NONBLOCK);
  }
#endif
}

static void V2Eth_Close(void) {
  if (V2_INVALID_SOCKET != v2EthSock) {
    v2_close(v2EthSock);
    v2EthSock = V2_INVALID_SOCKET;
  }
#ifdef _WIN32
  WSACleanup();
#endif
}

static void V2Eth_ResetBuffers(EthAc_ChannelContextType *context) {
  context->TxBusyMask = 0u;
  context->TxPendingMask = 0u;
}

static EthAc_ChannelContextType *V2Eth_GetContext(const Eth_CtrlConfigType *configPtr) {
  return ((const EthAc_ChannelConfigType *)configPtr->AcContext)->Context;
}
/* ================================ [ FUNCTIONS ] ============================================== */
void Eth_AcInit(const Eth_CtrlConfigType *configPtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);

  V2Eth_Close();
  V2Eth_Open();
  memcpy(context->PhysAddr, configPtr->PhysAddr, ETH_MAC_ADDR_LENGTH);
  V2Eth_ResetBuffers(context);
  context->LinkUp = (V2_INVALID_SOCKET != v2EthSock) ? TRUE : FALSE;
}

void Eth_AcSetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType mode) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);

  if (ETH_MODE_ACTIVE == mode) {
    if (V2_INVALID_SOCKET == v2EthSock) {
      V2Eth_Open();
    }
    context->LinkUp = (V2_INVALID_SOCKET != v2EthSock) ? TRUE : FALSE;
  } else {
    V2Eth_Close();
    V2Eth_ResetBuffers(context);
    context->LinkUp = FALSE;
  }
}

void Eth_AcGetControllerMode(const Eth_CtrlConfigType *configPtr, Eth_ModeType *modePtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);

  *modePtr = (TRUE == context->LinkUp) ? ETH_MODE_ACTIVE : ETH_MODE_DOWN;
}

void Eth_AcGetPhysAddr(const Eth_CtrlConfigType *configPtr, uint8_t *physAddrPtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);

  memcpy(physAddrPtr, context->PhysAddr, ETH_MAC_ADDR_LENGTH);
}

void Eth_AcSetPhysAddr(const Eth_CtrlConfigType *configPtr, const uint8_t *physAddrPtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);

  memcpy(context->PhysAddr, physAddrPtr, ETH_MAC_ADDR_LENGTH);
}

Std_ReturnType Eth_AcUpdatePhysAddrFilter(const Eth_CtrlConfigType *configPtr,
                                          const uint8_t *physAddrPtr, Eth_FilterActionType action) {
  (void)configPtr;
  (void)physAddrPtr;
  (void)action;
  return E_OK;
}

BufReq_ReturnType Eth_AcProvideTxBuffer(const Eth_CtrlConfigType *configPtr, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);
  uint8 bufIdx;
  uint16 maxLen = ETHAC_MAX_FRAME_LENGTH - ETHAC_HEADER_LENGTH;

  (void)priority;
  for (bufIdx = 0u; bufIdx < ETHAC_MAX_TX_BUFFERS; bufIdx++) {
    if (0u == (context->TxBusyMask & (1u << bufIdx))) {
      break;
    }
  }
  if (bufIdx >= ETHAC_MAX_TX_BUFFERS) {
    return BUFREQ_E_BUSY;
  } else if (*lenBytePtr > maxLen) {
    return BUFREQ_E_OVFL;
  } else {
    context->TxBusyMask |= (uint8)(1u << bufIdx);
    *bufIdxPtr = bufIdx;
    *bufPtr = &context->TxFrame[bufIdx][ETHAC_HEADER_LENGTH];
    return BUFREQ_OK;
  }
}

Std_ReturnType Eth_AcTransmit(const Eth_CtrlConfigType *configPtr, Eth_BufIdxType bufIdx,
                              Eth_FrameType frameType, boolean txConfirmation, uint16 lenByte,
                              const uint8 *physAddrPtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);
  uint8 frame[V2_ETH_TAG_SIZE + ETHAC_MAX_FRAME_LENGTH];
  uint16 frameLen = ETHAC_HEADER_LENGTH + lenByte;
  Std_ReturnType ret = E_NOT_OK;

  if (bufIdx >= ETHAC_MAX_TX_BUFFERS) {
    return E_NOT_OK;
  }
  /* Fill the 14-byte Ethernet header reserved by Eth_AcProvideTxBuffer(). */
  if (NULL != physAddrPtr) {
    memcpy(&context->TxFrame[bufIdx][0], physAddrPtr, ETH_MAC_ADDR_LENGTH);
  } else {
    memset(&context->TxFrame[bufIdx][0], 0xFFu, ETH_MAC_ADDR_LENGTH);
  }
  memcpy(&context->TxFrame[bufIdx][6], context->PhysAddr, ETH_MAC_ADDR_LENGTH);
  context->TxFrame[bufIdx][12] = (uint8)((frameType >> 8) & 0xFFu);
  context->TxFrame[bufIdx][13] = (uint8)(frameType & 0xFFu);
  frame[0] = (uint8)(v2EthTag & 0xFFu);
  frame[1] = (uint8)((v2EthTag >> 8) & 0xFFu);
  frame[2] = (uint8)((v2EthTag >> 16) & 0xFFu);
  frame[3] = (uint8)((v2EthTag >> 24) & 0xFFu);
  memcpy(&frame[V2_ETH_TAG_SIZE], context->TxFrame[bufIdx], frameLen);
  if (V2_INVALID_SOCKET != v2EthSock) {
    /* Never transmit to the other process's port before that port is known to
     * be bound: on Windows, sendto() to an unbound UDP port causes ICMP Port
     * Unreachable, which is reported as WSAECONNRESET on subsequent recvfrom()
     * and permanently disrupts the loopback link. The client (role 0) binds
     * first in gtest, so its frames open the server's port; the server only
     * starts forwarding after it has received a frame from the client. */
    if ((V2_ETH_PORT_A == v2EthLocalPort) || (TRUE == v2EthPeerSeen)) {
      uint16_t peerPort = (V2_ETH_PORT_A == v2EthLocalPort) ? V2_ETH_PORT_B : V2_ETH_PORT_A;
      V2Eth_SendToPort(v2EthSock, peerPort, frame, (int)(V2_ETH_TAG_SIZE + frameLen));
    }
    ret = E_OK;
  }
  context->TxResult[bufIdx] = ret;
  if (TRUE == txConfirmation) {
    context->TxPendingMask |= (uint8)(1u << bufIdx);
  } else {
    context->TxBusyMask &= (uint8)(~(1u << bufIdx));
  }
  return ret;
}

void Eth_AcReceive(const Eth_CtrlConfigType *configPtr) {
  const EthAc_ChannelConfigType *ethConfig = (const EthAc_ChannelConfigType *)configPtr->AcContext;
  uint8 frame[V2_ETH_TAG_SIZE + ETHAC_MAX_FRAME_LENGTH];
  uint8 count = 0u;

  if (V2_INVALID_SOCKET == v2EthSock) {
    return;
  }
  while (count < V2_ETH_MAX_RX_PER_CALL) {
    int recvd = recvfrom(v2EthSock, (char *)frame, sizeof(frame), 0, NULL, NULL);
    uint16 frameLen;
    Eth_FrameType frameType;
    boolean isBroadcast;

#ifdef _WIN32
    if (SOCKET_ERROR == recvd)
#else
    if (recvd < 0)
#endif
    {
      break;
    }
    if ((recvd <= (int)(V2_ETH_TAG_SIZE + ETHAC_HEADER_LENGTH)) ||
        (recvd > (int)(V2_ETH_TAG_SIZE + ETHAC_MAX_FRAME_LENGTH))) {
      continue;
    }
    if (((uint32_t)frame[0] | ((uint32_t)frame[1] << 8) | ((uint32_t)frame[2] << 16) |
         ((uint32_t)frame[3] << 24)) == v2EthTag) {
      continue; /* ignore frames sent by this process */
    }
    v2EthPeerSeen = TRUE;
    frameLen = (uint16)(recvd - V2_ETH_TAG_SIZE);
    frameType = (Eth_FrameType)(((uint16)frame[V2_ETH_TAG_SIZE + 12] << 8) |
                               frame[V2_ETH_TAG_SIZE + 13]);
    isBroadcast = (0 == memcmp(&frame[V2_ETH_TAG_SIZE], v2EthBroadcastMac,
                               ETH_MAC_ADDR_LENGTH)) ? TRUE : FALSE;
    EthIf_RxIndication(ethConfig->CtrlIdx, frameType, isBroadcast,
                       &frame[V2_ETH_TAG_SIZE + 6], &frame[V2_ETH_TAG_SIZE + ETHAC_HEADER_LENGTH],
                       frameLen - ETHAC_HEADER_LENGTH);
    count++;
  }
}

Std_ReturnType Eth_AcTxConfirmation(const Eth_CtrlConfigType *configPtr,
                                    Eth_BufIdxType *bufIdxPtr, Std_ReturnType *resultPtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);
  uint8 bufIdx;

  (void)configPtr;
  for (bufIdx = 0u; bufIdx < ETHAC_MAX_TX_BUFFERS; bufIdx++) {
    if (0u != (context->TxPendingMask & (1u << bufIdx))) {
      context->TxPendingMask &= (uint8)(~(1u << bufIdx));
      context->TxBusyMask &= (uint8)(~(1u << bufIdx));
      *bufIdxPtr = bufIdx;
      *resultPtr = context->TxResult[bufIdx];
      return E_OK;
    }
  }

  return E_NOT_OK;
}

Std_ReturnType Eth_AcGetLinkState(const Eth_CtrlConfigType *configPtr, boolean *linkUpPtr) {
  EthAc_ChannelContextType *context = V2Eth_GetContext(configPtr);

  *linkUpPtr = context->LinkUp;

  return E_OK;
}
