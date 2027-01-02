/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 *
 * Unit test for the low-RAM AUTOSAR CP R23-11 TcpIpV2 stack (Document ID 617).
 * EthIf_* lower interface is stubbed; every transmitted byte is captured and
 * checked against RFC 791/792/768/826/793 wire format. Every TEST_F carries a
 * "Spec:" comment naming the requirement it covers.
 *
 * The stack owns sockets via SoAdGetSocket()/Bind() and exposes the AUTOSAR
 * TcpIp API (TcpIpV2_* under USE_TCPIPV2); upper-layer callbacks wired in the
 * test-local TcpIp_ConfigType observe indications and confirmations.
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <cstring>

extern "C" {
#include "ComStack_Types.h"
#include "Det.h"
#include "Eth.h"
#include "EthIf.h"
#include "Modules.h"
#include "Std_Types.h"
#include "TcpIp.h"
#include "TcpIpV2_Priv.h"
}
/* ================================ [ MACROS    ] ============================================== */
#define ETH_CTRL 0u
#define ECU_IP 0xAC1200C8u  /* 172.18.0.200 */
#define HOST_IP 0xAC120001u /* 172.18.0.1 */
#define MULTICAST_IP 0xE0000001u
#define MAX_TX_FRAMES 64u
#define UDP_PORT 12345u
#define TCP_PORT 12346u
#define CLIENT_LOCAL_PORT (TCP_PORT + 2u)
#define HOST_PORT 40000u
#define HOST_ISN 0x8000u
#define ETH_HDR_LEN 14u
/* ================================ [ TYPES     ] ============================================== */
typedef struct {
  uint16_t ModuleId;
  uint8_t ApiId;
  uint8_t ErrorId;
} DetEventType;

typedef struct {
  uint8_t Data[256];
  uint32_t Addr;
  TcpIp_SocketIdType SocketId;
  uint16_t TotalLen;
  uint16_t Len;
  uint16_t Port;
  uint8_t Count;
} RxCaptureType;
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static const uint8_t ecuMac[6] = {0xDEu, 0xADu, 0xBEu, 0xEFu, 0xFEu, 0xEDu};
static const uint8_t hostMac[6] = {0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u};
static const uint8_t bcastMac[6] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu};

static uint8_t txFrames[MAX_TX_FRAMES][1514];
static uint16_t txLens[MAX_TX_FRAMES];
static Eth_FrameType txTypes[MAX_TX_FRAMES];
static uint8_t txCount;
static uint8_t txScratch[1514];
static BufReq_ReturnType forceBufRet;
static Std_ReturnType forceTransmitRet;
static Std_ReturnType forceEthIfModeRet;
static Std_ReturnType forceFilterRet;
static uint8_t lastTxDestMac[6];
static boolean lastEthIfTxConfirmation;
static uint8_t lastFilterMac[6];
static Eth_FilterActionType lastFilterAction;
static uint8_t filterCallCount;
static Eth_ModeType ethIfMode;
static DetEventType detEvents[16];
static uint8_t detCount;
static DetEventType runtimeEvents[8];
static uint8_t runtimeCount;

static RxCaptureType rxCap;
static TcpIp_SocketIdType acceptedListenId;
static TcpIp_SocketIdType acceptedSockId;
static TcpIp_SockAddrType acceptedRemote;
static uint8_t acceptCount;
static Std_ReturnType acceptRetForce;
static TcpIp_SocketIdType connectedSockId;
static uint8_t connectCount;
static TcpIp_SocketIdType txConfSockId;
static uint16_t txConfLen;
static uint8_t txConfCount;
static uint8_t pullBuf[128];
static uint16_t pullLen;
static uint8_t pullTxCount;
static TcpIp_EventType lastEvent;
static uint8_t eventCount;
static uint8_t physChgCount;
static boolean physChgAdded;
/* ================================ [ LOCALS    ] ============================================== */
static void ResetStubs(void) {
  memset(txFrames, 0, sizeof(txFrames));
  memset(txLens, 0, sizeof(txLens));
  memset(txTypes, 0, sizeof(txTypes));
  txCount = 0u;
  memset(txScratch, 0, sizeof(txScratch));
  forceBufRet = BUFREQ_OK;
  forceTransmitRet = E_OK;
  forceEthIfModeRet = E_OK;
  forceFilterRet = E_OK;
  memset(lastTxDestMac, 0, sizeof(lastTxDestMac));
  lastEthIfTxConfirmation = TRUE;
  memset(lastFilterMac, 0, sizeof(lastFilterMac));
  lastFilterAction = ETH_REMOVE_FROM_FILTER;
  filterCallCount = 0u;
  ethIfMode = ETH_MODE_ACTIVE;
  memset(detEvents, 0, sizeof(detEvents));
  detCount = 0u;
  memset(runtimeEvents, 0, sizeof(runtimeEvents));
  runtimeCount = 0u;
  memset(&rxCap, 0, sizeof(rxCap));
  acceptedListenId = TCPIP_SOCKETID_INVALID;
  acceptedSockId = TCPIP_SOCKETID_INVALID;
  memset(&acceptedRemote, 0, sizeof(acceptedRemote));
  acceptCount = 0u;
  acceptRetForce = E_OK;
  connectedSockId = TCPIP_SOCKETID_INVALID;
  connectCount = 0u;
  txConfSockId = TCPIP_SOCKETID_INVALID;
  txConfLen = 0u;
  txConfCount = 0u;
  memset(pullBuf, 0, sizeof(pullBuf));
  pullLen = 0u;
  pullTxCount = 0u;
  lastEvent = TCPIP_TCP_RESET;
  eventCount = 0u;
  physChgCount = 0u;
  physChgAdded = FALSE;
}

static void Write16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v >> 8);
  p[1] = (uint8_t)(v & 0xFFu);
}

static void Write32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)(v & 0xFFu);
}

static uint16_t Read16(const uint8_t *p) {
  return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t Read32(const uint8_t *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint16_t Chk(const uint8_t *p, uint16_t len) {
  return TcpIpV2_Checksum(0u, p, len);
}

static uint16_t TcpChk(uint32_t srcIp, uint32_t dstIp, const uint8_t *seg, uint16_t len) {
  uint8_t pseudo[12];

  Write32(&pseudo[0], srcIp);
  Write32(&pseudo[4], dstIp);
  pseudo[8] = 0u;
  pseudo[9] = TCPIP_IPPROTO_TCP;
  Write16(&pseudo[10], len);
  return TcpIpV2_Checksum(TcpIpV2_Sum(0u, pseudo, sizeof(pseudo)), seg, len);
}

static uint16_t BuildArp(uint8_t *frame, uint16_t op, const uint8_t *senderMac, uint32_t senderIp,
                         const uint8_t *targetMac, uint32_t targetIp) {
  Write16(&frame[0], TCPIP_ARP_HTYPE_ETHERNET);
  Write16(&frame[2], TCPIP_ARP_PTYPE_IPV4);
  frame[4] = 6u;
  frame[5] = 4u;
  Write16(&frame[6], op);
  memcpy(&frame[8], senderMac, 6u);
  Write32(&frame[14], senderIp);
  memcpy(&frame[18], targetMac, 6u);
  Write32(&frame[24], targetIp);
  return TCPIP_ARP_HEADER_LENGTH;
}

static uint16_t BuildIpv4(uint8_t *ip, uint32_t srcIp, uint32_t dstIp, uint8_t proto,
                          const uint8_t *payload, uint16_t len) {
  uint16_t total = (uint16_t)(TCPIP_IPV4_HEADER_LENGTH + len);

  memset(ip, 0, TCPIP_IPV4_HEADER_LENGTH);
  ip[0] = 0x45u;
  Write16(&ip[2], total);
  ip[8] = 64u;
  ip[9] = proto;
  Write32(&ip[12], srcIp);
  Write32(&ip[16], dstIp);
  Write16(&ip[10], Chk(ip, TCPIP_IPV4_HEADER_LENGTH));
  if (len > 0u) {
    memcpy(&ip[TCPIP_IPV4_HEADER_LENGTH], payload, len);
  }
  return total;
}

static uint16_t BuildUdp(uint8_t *udp, uint16_t srcPort, uint16_t dstPort, uint32_t srcIp,
                         uint32_t dstIp, const uint8_t *data, uint16_t len) {
  uint8_t pseudo[12];
  uint16_t sum;
  uint16_t udpLen = (uint16_t)(TCPIP_UDP_HEADER_LENGTH + len);

  Write16(&udp[0], srcPort);
  Write16(&udp[2], dstPort);
  Write16(&udp[4], udpLen);
  Write16(&udp[6], 0u);
  if (len > 0u) {
    memcpy(&udp[TCPIP_UDP_HEADER_LENGTH], data, len);
  }
  Write32(&pseudo[0], srcIp);
  Write32(&pseudo[4], dstIp);
  pseudo[8] = 0u;
  pseudo[9] = TCPIP_IPPROTO_UDP;
  Write16(&pseudo[10], udpLen);
  sum = TcpIpV2_Checksum(TcpIpV2_Sum(0u, pseudo, sizeof(pseudo)), udp, udpLen);
  if (0u == sum) {
    sum = 0xFFFFu;
  }
  Write16(&udp[6], sum);
  return udpLen;
}

static uint16_t BuildTcp(uint8_t *tcp, uint16_t srcPort, uint16_t dstPort, uint32_t seq,
                         uint32_t ack, uint8_t flags, uint16_t wnd, uint32_t srcIp, uint32_t dstIp,
                         const uint8_t *data, uint16_t len) {
  uint8_t pseudo[12];
  uint16_t sum;
  uint16_t segLen = (uint16_t)(TCPIP_TCP_HEADER_LENGTH + len);

  memset(tcp, 0, TCPIP_TCP_HEADER_LENGTH);
  Write16(&tcp[0], srcPort);
  Write16(&tcp[2], dstPort);
  Write32(&tcp[4], seq);
  Write32(&tcp[8], ack);
  tcp[12] = 0x50u;
  tcp[13] = flags;
  Write16(&tcp[14], wnd);
  if (len > 0u) {
    memcpy(&tcp[TCPIP_TCP_HEADER_LENGTH], data, len);
  }
  Write32(&pseudo[0], srcIp);
  Write32(&pseudo[4], dstIp);
  pseudo[8] = 0u;
  pseudo[9] = TCPIP_IPPROTO_TCP;
  Write16(&pseudo[10], segLen);
  sum = TcpIpV2_Checksum(TcpIpV2_Sum(0u, pseudo, sizeof(pseudo)), tcp, segLen);
  Write16(&tcp[16], sum);
  return segLen;
}

/* EthIf hands TcpIpV2 a full Ethernet frame; TcpIpV2_Ipv4RxIndication reads
 * the Ethernet source MAC at ip[-8], so inject a complete 14-byte header. */
static void InjectIpv4(uint32_t srcIp, uint32_t dstIp, uint8_t proto, const uint8_t *payload,
                       uint16_t len) {
  uint8_t frame[1600];
  uint16_t total;

  memcpy(&frame[0], ecuMac, 6u);
  memcpy(&frame[6], hostMac, 6u);
  Write16(&frame[12], ETH_FRAME_TYPE_IPV4);
  total = BuildIpv4(&frame[ETH_HDR_LEN], srcIp, dstIp, proto, payload, len);
  /* DataPtr points at the IPv4 header; data[-8] is the Ethernet source MAC. */
  TcpIpV2_RxIndication(ETH_CTRL, ETH_FRAME_TYPE_IPV4, FALSE, hostMac, &frame[ETH_HDR_LEN], total);
}

static void InjectIpv4Raw(const uint8_t *ip, uint16_t totalLen) {
  uint8_t frame[1600];

  memcpy(&frame[0], ecuMac, 6u);
  memcpy(&frame[6], hostMac, 6u);
  Write16(&frame[12], ETH_FRAME_TYPE_IPV4);
  memcpy(&frame[ETH_HDR_LEN], ip, totalLen);
  TcpIpV2_RxIndication(ETH_CTRL, ETH_FRAME_TYPE_IPV4, FALSE, hostMac, &frame[ETH_HDR_LEN],
                       totalLen);
}

static void InjectUdp(uint16_t srcPort, uint16_t dstPort, const uint8_t *data, uint16_t len) {
  uint8_t udp[1600];
  uint16_t udpLen = BuildUdp(udp, srcPort, dstPort, HOST_IP, ECU_IP, data, len);

  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_UDP, udp, udpLen);
}

static void InjectTcp(uint16_t srcPort, uint16_t dstPort, uint32_t seq, uint32_t ack, uint8_t flags,
                      uint16_t wnd, const uint8_t *data, uint16_t len) {
  uint8_t tcp[1600];
  uint16_t segLen =
      BuildTcp(tcp, srcPort, dstPort, seq, ack, flags, wnd, HOST_IP, ECU_IP, data, len);

  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, tcp, segLen);
}

static void InjectArp(uint16_t op, const uint8_t *senderMac, uint32_t senderIp,
                      const uint8_t *targetMac, uint32_t targetIp) {
  uint8_t arp[TCPIP_ARP_HEADER_LENGTH];
  uint16_t len = BuildArp(arp, op, senderMac, senderIp, targetMac, targetIp);

  TcpIpV2_RxIndication(ETH_CTRL, ETH_FRAME_TYPE_ARP, TRUE, bcastMac, arp, len);
}

static TcpIp_SocketIdType AllocUdpSocket(uint16_t port) {
  TcpIp_SocketIdType id = TCPIP_SOCKETID_INVALID;
  uint16_t p = port;

  EXPECT_EQ(E_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_UDP, &id));
  EXPECT_EQ(E_OK, TcpIpV2_Bind(id, TCPIP_LOCALADDRID_ANY, &p));
  EXPECT_EQ(port, p);
  return id;
}

static TcpIp_SocketIdType AllocListenSocket(uint16_t port) {
  TcpIp_SocketIdType id = TCPIP_SOCKETID_INVALID;
  uint16_t p = port;

  EXPECT_EQ(E_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_TCP, &id));
  EXPECT_EQ(E_OK, TcpIpV2_Bind(id, TCPIP_LOCALADDRID_ANY, &p));
  EXPECT_EQ(E_OK, TcpIpV2_TcpListen(id, 2u));
  return id;
}

static TcpIp_SocketIdType AllocClientSocket(uint16_t localPort) {
  TcpIp_SocketIdType id = TCPIP_SOCKETID_INVALID;
  uint16_t p = localPort;
  TcpIp_SockAddrType remote;

  EXPECT_EQ(E_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_TCP, &id));
  EXPECT_EQ(E_OK, TcpIpV2_Bind(id, TCPIP_LOCALADDRID_ANY, &p));
  remote.Domain = TCPIP_AF_INET;
  remote.Port = HOST_PORT;
  Write32(remote.Addr, HOST_IP);
  EXPECT_EQ(E_OK, TcpIpV2_TcpConnect(id, &remote));
  return id;
}

extern "C" {
Std_ReturnType __wrap_Det_ReportError(uint16_t ModuleId, uint8_t InstanceId, uint8_t ApiId,
                                      uint8_t ErrorId) {
  (void)InstanceId;
  if (detCount < 16u) {
    detEvents[detCount].ModuleId = ModuleId;
    detEvents[detCount].ApiId = ApiId;
    detEvents[detCount].ErrorId = ErrorId;
    detCount++;
  }
  return E_OK;
}

Std_ReturnType __wrap_Det_ReportRuntimeError(uint16_t ModuleId, uint8_t InstanceId, uint8_t ApiId,
                                             uint8_t ErrorId) {
  (void)InstanceId;
  if (runtimeCount < 8u) {
    runtimeEvents[runtimeCount].ModuleId = ModuleId;
    runtimeEvents[runtimeCount].ApiId = ApiId;
    runtimeEvents[runtimeCount].ErrorId = ErrorId;
    runtimeCount++;
  }
  return E_OK;
}

BufReq_ReturnType EthIf_ProvideTxBuffer(uint8 ctrlIdx, Eth_FrameType frameType, uint8 priority,
                                        Eth_BufIdxType *bufIdxPtr, uint8 **bufPtr,
                                        uint16 *lenBytePtr) {
  (void)ctrlIdx;
  (void)frameType;
  (void)priority;
  if (BUFREQ_OK == forceBufRet) {
    *bufIdxPtr = 1u;
    *bufPtr = &txScratch[0];
    if (*lenBytePtr > sizeof(txScratch)) {
      *lenBytePtr = sizeof(txScratch);
    }
  }
  return forceBufRet;
}

Std_ReturnType EthIf_Transmit(uint8 ctrlIdx, Eth_BufIdxType bufIdx, Eth_FrameType frameType,
                              boolean txConfirmation, uint16 lenByte, const uint8 *physAddrPtr) {
  (void)ctrlIdx;
  (void)bufIdx;
  lastEthIfTxConfirmation = txConfirmation;
  memcpy(lastTxDestMac, physAddrPtr, sizeof(lastTxDestMac));
  if ((E_OK == forceTransmitRet) && (txCount < MAX_TX_FRAMES)) {
    memcpy(txFrames[txCount], txScratch, lenByte);
    txLens[txCount] = lenByte;
    txTypes[txCount] = frameType;
    txCount++;
  }
  return forceTransmitRet;
}

void EthIf_MainFunctionRx(void) {
}

void EthIf_MainFunctionTx(void) {
}

void EthIf_MainFunctionState(void) {
}

Std_ReturnType EthIf_GetControllerMode(uint8 ctrlIdx, Eth_ModeType *modePtr) {
  (void)ctrlIdx;
  *modePtr = ethIfMode;
  return forceEthIfModeRet;
}

Std_ReturnType EthIf_SetControllerMode(uint8 ctrlIdx, Eth_ModeType ctrlMode) {
  (void)ctrlIdx;
  ethIfMode = ctrlMode;
  return E_OK;
}

void EthIf_GetPhysAddr(uint8 ctrlIdx, uint8 *physAddrPtr) {
  (void)ctrlIdx;
  memcpy(physAddrPtr, ecuMac, 6u);
}

Std_ReturnType EthIf_UpdatePhysAddrFilter(uint8 ctrlIdx, const uint8 *physAddrPtr,
                                          Eth_FilterActionType action) {
  (void)ctrlIdx;
  memcpy(lastFilterMac, physAddrPtr, sizeof(lastFilterMac));
  lastFilterAction = action;
  filterCallCount++;
  return forceFilterRet;
}

static void TestRxIndication(TcpIp_SocketIdType socketId, const TcpIp_SockAddrType *remoteAddrPtr,
                             const uint8 *dataPtr, uint16 len) {
  rxCap.SocketId = socketId;
  rxCap.Port = remoteAddrPtr->Port;
  rxCap.Addr = TcpIpRead32(remoteAddrPtr->Addr);
  rxCap.Len = len;
  if (len > (sizeof(rxCap.Data) - rxCap.TotalLen)) {
    len = (uint16_t)(sizeof(rxCap.Data) - rxCap.TotalLen);
  }
  memcpy(&rxCap.Data[rxCap.TotalLen], dataPtr, len);
  rxCap.TotalLen = (uint16_t)(rxCap.TotalLen + len);
  rxCap.Count++;
}

static BufReq_ReturnType TestCopyTxData(TcpIp_SocketIdType socketId, uint8 *bufferPtr,
                                        PduLengthType *availableLengthPtr) {
  (void)socketId;
  if (*availableLengthPtr > pullLen) {
    *availableLengthPtr = pullLen;
  }
  memcpy(bufferPtr, pullBuf, *availableLengthPtr);
  pullTxCount++;
  return BUFREQ_OK;
}

static void TestTxConfirmation(TcpIp_SocketIdType socketId, uint16 len) {
  txConfSockId = socketId;
  txConfLen = len;
  txConfCount++;
}

static Std_ReturnType TestTcpAccepted(TcpIp_SocketIdType listenSocketId,
                                      TcpIp_SocketIdType acceptedSocketId,
                                      const TcpIp_SockAddrType *remoteAddrPtr) {
  acceptedListenId = listenSocketId;
  acceptedSockId = acceptedSocketId;
  acceptedRemote.Port = remoteAddrPtr->Port;
  TcpIpWrite32(acceptedRemote.Addr, TcpIpRead32(remoteAddrPtr->Addr));
  acceptCount++;
  return acceptRetForce;
}

static void TestTcpConnected(TcpIp_SocketIdType socketId) {
  connectedSockId = socketId;
  connectCount++;
}

static void TestTcpIpEvent(TcpIp_SocketIdType socketId, TcpIp_EventType event) {
  (void)socketId;
  lastEvent = event;
  eventCount++;
}

static void TestPhysAddrTableChg(uint8 ctrlIdx, const TcpIp_SockAddrType *ipAddrPtr,
                                 const uint8 *physAddrPtr, boolean added) {
  (void)ctrlIdx;
  (void)ipAddrPtr;
  (void)physAddrPtr;
  physChgAdded = added;
  physChgCount++;
}

static TcpIp_IpV4ContextType testIpV4Ctx;
static TcpIp_SocketContextType testSockets[6u];
static TcpIpV2_UdpCtxType testUdpPool[6u];
static TcpIpV2_TcpListenCtxType testListenPool[6u];
static TcpIpV2_TcpConnCtxType testConnPool[6u];
static TcpIp_OooSlotType testOooPool[4u];

static const TcpIp_IpV4CtrlConfigType testIfConfigs[] = {
    {
        &testIpV4Ctx,                   /* Context */
        ECU_IP,                         /* IpAddr */
        0xFFFFFF00u,                    /* Netmask */
        HOST_IP,                        /* DefaultRouter */
        100u,                           /* Mtu */
        ETH_CTRL,                       /* CtrlIdx */
        0u,                             /* LocalAddrId */
        TCPIP_IPADDR_ASSIGNMENT_STATIC, /* IpAddrAssignmentType */
        {0xDEu, 0xADu, 0xBEu, 0xEFu, 0xFEu, 0xEDu}, /* PhysAddr */
    },
};

static const TcpIp_SocketConfigType testSocketConfigs[] = {
    {&testSockets[0u], TCPIP_SOCKETOWNER_SOAD}, {&testSockets[1u], TCPIP_SOCKETOWNER_SOAD},
    {&testSockets[2u], TCPIP_SOCKETOWNER_SOAD}, {&testSockets[3u], TCPIP_SOCKETOWNER_SOAD},
    {&testSockets[4u], TCPIP_SOCKETOWNER_SOAD}, {&testSockets[5u], TCPIP_SOCKETOWNER_SOAD},
};

static const TcpIp_UpperCallbacksType testCallbacks = {
    TestRxIndication,
    TestCopyTxData,
    TestTxConfirmation,
    TestTcpAccepted,
    TestTcpConnected,
    TestTcpIpEvent,
    TestPhysAddrTableChg,
    NULL,
};

static const TcpIp_ConfigType testConfig = {
    testIfConfigs,     /* Interfaces */
    testSocketConfigs, /* Sockets */
    testOooPool,       /* OooPool */
    &testCallbacks,    /* Callbacks */
    testUdpPool,       /* UdpPool */
    testListenPool,    /* TcpListenPool */
    testConnPool,      /* TcpConnPool */
    6u,                /* NumOfSockets */
    4u,                /* NumOfOooSlots */
    1u,                /* NumOfInterfaces */
    1u,                /* NumOfOwners */
    6u,                /* NumOfUdpCtx */
    6u,                /* NumOfTcpListenCtx */
    6u,                /* NumOfTcpConnCtx */
};
}
/* ================================ [ FUNCTIONS ] ============================================== */
class TcpIpV2Test : public ::testing::Test {
protected:
  void SetUp() override {
    ResetStubs();
    TcpIpV2_Init(&testConfig);
    /* Prime the ARP cache with the peer so unicast Tx does not need a round trip. */
    InjectArp(TCPIP_ARP_OP_REPLY, hostMac, HOST_IP, ecuMac, ECU_IP);
    txCount = 0u;
    physChgCount = 0u;
  }
};

// Spec: SWS_TCPIP_00002, SWS_TCPIP_00004, SWS_TCPIP_00042, SWS_TCPIP_00072,
// SWS_TCPIP_00093, SWS_TCPIP_00131
TEST_F(TcpIpV2Test, InitDetVersionInfoAndGratuitousArp) {
  Std_VersionInfoType info;
  TcpIp_SockAddrType addr;
  uint8_t buf[4] = {0};

  ResetStubs();
  TcpIpV2_Init(&testConfig);
  /* @SWS_TCPIP_00072: Init itself must not transmit; gratuitous ARP is deferred. */
  EXPECT_EQ(0u, txCount);
  EXPECT_EQ(TRUE, TcpIpV2_IsLinkedUp());
  EXPECT_EQ(TCPIP_E_MSGSIZE, TcpIpV2_UdpTransmit(0u, buf, &addr, 4u));
  EXPECT_EQ(TCPIP_E_NOTCONN, TcpIpV2_TcpTransmit(0u, buf, 4u, FALSE));

  TcpIpV2_Init(NULL);
  ASSERT_EQ(1u, detCount);
  EXPECT_EQ(MODULE_ID_TCPIP, detEvents[0].ModuleId);
  EXPECT_EQ(0x01u, detEvents[0].ApiId);
  EXPECT_EQ(TCPIP_E_PARAM_POINTER, detEvents[0].ErrorId);
  TcpIpV2_GetVersionInfo(NULL);
  ASSERT_EQ(2u, detCount);
  EXPECT_EQ(TCPIP_E_PARAM_POINTER, detEvents[1].ErrorId);

  TcpIpV2_GetVersionInfo(&info);
  EXPECT_EQ(STD_VENDOR_ID_AS, info.VendorId);
  EXPECT_EQ(MODULE_ID_TCPIP, info.ModuleId);
  EXPECT_EQ(1u, info.SwMajorVersion);

  /* @SWS_TCPIP_00072: Init must not transmit any frame. */
  ResetStubs();
  TcpIpV2_Init(&testConfig);
  EXPECT_EQ(0u, txCount);
  EXPECT_EQ(&testConfig, TcpIpV2_GetConfig());
  for (uint8_t i = 0u; i < testConfig.NumOfSockets; i++) {
    EXPECT_EQ(TCPIP_SOCK_FREE, testSockets[i].State);
    EXPECT_EQ(0u, testSockets[i].Protocol);
  }
  /* @SWS_TCPIP_00093: gratuitous ARP is deferred to the first MainFunction(). */
  TcpIpV2_MainFunction();
  ASSERT_EQ(1u, txCount);
  EXPECT_EQ(FALSE, lastEthIfTxConfirmation); /* @SWS_TCPIP_00131 */
  EXPECT_EQ(ETH_FRAME_TYPE_ARP, txTypes[0]);
  EXPECT_EQ(TCPIP_ARP_HEADER_LENGTH, txLens[0]);
  EXPECT_EQ(0, memcmp(lastTxDestMac, bcastMac, 6u));
  EXPECT_EQ(TCPIP_ARP_HTYPE_ETHERNET, Read16(&txFrames[0][0]));
  EXPECT_EQ(TCPIP_ARP_PTYPE_IPV4, Read16(&txFrames[0][2]));
  EXPECT_EQ(6u, txFrames[0][4]);
  EXPECT_EQ(4u, txFrames[0][5]);
  EXPECT_EQ(TCPIP_ARP_OP_REPLY, Read16(&txFrames[0][6]));
  EXPECT_EQ(0, memcmp(&txFrames[0][8], ecuMac, 6u));
  EXPECT_EQ(ECU_IP, Read32(&txFrames[0][14]));
  EXPECT_EQ(0, memcmp(&txFrames[0][18], bcastMac, 6u));
  EXPECT_EQ(ECU_IP, Read32(&txFrames[0][24]));
  /* Only one gratuitous ARP per power-on. */
  TcpIpV2_MainFunction();
  EXPECT_EQ(1u, txCount);
}

// Spec: SWS_TCPIP_00028, SWS_TCPIP_00030, SWS_TCPIP_00036, SWS_TCPIP_00071,
// SWS_TCPIP_00074, SWS_TCPIP_91004, SWS_TCPIP_91010
TEST_F(TcpIpV2Test, AddressQueriesComModeAndDropMeasurement) {
  TcpIp_SockAddrType addr;
  uint8_t netmask[4];
  TcpIp_SockAddrType defRouter;
  uint8_t mac[6];
  uint8_t ctrlIdx = 0xFFu;
  uint32_t numEntries = 4u;
  TcpIp_ArpCacheEntryType entries[4];
  uint32_t drop = 0u;
  TcpIp_SocketIdType id;
  uint8_t payload[4] = {1u, 2u, 3u, 4u};
  TcpIp_SockAddrType remote;

  EXPECT_EQ(E_OK, TcpIpV2_GetIpAddr(0u, &addr, netmask, &defRouter));
  EXPECT_EQ(TCPIP_AF_INET, addr.Domain);
  EXPECT_EQ(ECU_IP, TcpIpRead32(addr.Addr));
  EXPECT_EQ(0xFFFFFF00u, TcpIpRead32(netmask));
  EXPECT_EQ(HOST_IP, TcpIpRead32(defRouter.Addr));
  EXPECT_EQ(E_OK, TcpIpV2_GetCtrlIdx(0u, &ctrlIdx));
  EXPECT_EQ(ETH_CTRL, ctrlIdx);
  EXPECT_EQ(E_OK, TcpIpV2_GetPhysAddr(0u, mac));
  EXPECT_EQ(0, memcmp(mac, ecuMac, 6u));
  EXPECT_EQ(E_OK, TcpIpV2_GetArpCacheEntries(ETH_CTRL, &numEntries, entries));
  ASSERT_EQ(1u, numEntries);
  EXPECT_EQ(HOST_IP, entries[0].InetAddr[0]);
  EXPECT_TRUE(TcpIpV2_IsLinkedUp());

  remote.Domain = TCPIP_AF_INET;
  remote.Port = HOST_PORT;
  TcpIpWrite32(remote.Addr, HOST_IP);

  /* @SWS_TCPIP_00072 / @SWS_TCPIP_00074: OFFLINE and ONHOLD block transmit.
   * OFFLINE also closes sockets on the controller, so allocate after ONLINE. */
  EXPECT_EQ(E_OK, TcpIpV2_RequestComMode(ETH_CTRL, TCPIP_STATE_OFFLINE));
  EXPECT_EQ(E_NOT_OK, TcpIpV2_Ipv4Send(ETH_CTRL, TCPIP_IPPROTO_UDP, HOST_IP, payload,
                                       sizeof(payload)));
  EXPECT_EQ(0u, txCount);
  EXPECT_EQ(E_OK, TcpIpV2_RequestComMode(ETH_CTRL, TCPIP_STATE_ONHOLD));
  EXPECT_EQ(E_NOT_OK, TcpIpV2_Ipv4Send(ETH_CTRL, TCPIP_IPPROTO_UDP, HOST_IP, payload,
                                       sizeof(payload)));
  EXPECT_EQ(0u, txCount);
  EXPECT_EQ(E_OK, TcpIpV2_RequestComMode(ETH_CTRL, TCPIP_STATE_ONLINE));
  id = AllocUdpSocket(UDP_PORT);
  EXPECT_EQ(E_OK, TcpIpV2_UdpTransmit(id, payload, &remote, sizeof(payload)));
  EXPECT_EQ(1u, txCount);

  /* @SWS_TCPIP_91010: invalid IPv4 header increments the drop counter. */
  uint8_t bad[20];
  memset(bad, 0, sizeof(bad));
  bad[0] = 0x65u; /* wrong version */
  bad[8] = 64u;
  InjectIpv4Raw(bad, sizeof(bad));
  EXPECT_EQ(E_OK, TcpIpV2_GetAndResetMeasurementData(TCPIP_MEAS_DROP_IPV4, TRUE, &drop));
  EXPECT_EQ(1u, drop);
  EXPECT_EQ(E_OK, TcpIpV2_GetAndResetMeasurementData(TCPIP_MEAS_DROP_IPV4, TRUE, &drop));
  EXPECT_EQ(0u, drop);
}

// Spec: SWS_TCPIP_00029, SWS_TCPIP_00093, SWS_TCPIP_00351, SWS_TCPIP_91004, RFC 826
TEST_F(TcpIpV2Test, ArpRequestReplyCacheAndAging) {
  uint8_t dstMac[6];
  uint32_t numEntries = 4u;
  TcpIp_ArpCacheEntryType entries[4];
  const TcpIp_IpV4CtrlConfigType *itf = TcpIpV2_GetInterface(ETH_CTRL);

  /* Start with an empty ARP cache and unannounced interface. */
  TcpIpV2_Init(&testConfig);
  txCount = 0u;
  physChgCount = 0u;
  TcpIpV2_MainFunction(); /* gratuitous ARP */
  ASSERT_EQ(1u, txCount);

  /* Incoming ARP request for our IP -> unicast ARP reply to host. */
  InjectArp(TCPIP_ARP_OP_REQUEST, hostMac, HOST_IP, ecuMac, ECU_IP);
  ASSERT_EQ(2u, txCount);
  EXPECT_EQ(ETH_FRAME_TYPE_ARP, txTypes[1]);
  EXPECT_EQ(0, memcmp(lastTxDestMac, hostMac, 6u));
  EXPECT_EQ(TCPIP_ARP_OP_REPLY, Read16(&txFrames[1][6]));
  EXPECT_EQ(0, memcmp(&txFrames[1][8], ecuMac, 6u));
  EXPECT_EQ(ECU_IP, Read32(&txFrames[1][14]));
  EXPECT_EQ(0, memcmp(&txFrames[1][18], hostMac, 6u));
  EXPECT_EQ(HOST_IP, Read32(&txFrames[1][24]));

  /* ARP cache learned from incoming request. */
  EXPECT_EQ(E_OK, TcpIpV2_ArpResolve(itf, HOST_IP, dstMac));
  EXPECT_EQ(0, memcmp(dstMac, hostMac, 6u));
  EXPECT_EQ(E_OK, TcpIpV2_GetArpCacheEntries(ETH_CTRL, &numEntries, entries));
  ASSERT_EQ(1u, numEntries);
  EXPECT_EQ(HOST_IP, entries[0].InetAddr[0]);
  EXPECT_EQ(TCPIP_ARP_ENTRY_VALID, entries[0].State);
  EXPECT_EQ(1u, physChgCount);
  EXPECT_TRUE(physChgAdded);

  /* Broadcast and self-addressed unicast need no ARP exchange. */
  EXPECT_EQ(E_OK, TcpIpV2_ArpResolve(itf, TCPIP_IPV4_BROADCAST, dstMac));
  EXPECT_EQ(0, memcmp(dstMac, bcastMac, 6u));
  EXPECT_EQ(E_OK, TcpIpV2_ArpResolve(itf, ECU_IP, dstMac));
  EXPECT_EQ(0, memcmp(dstMac, ecuMac, 6u));
  EXPECT_EQ(2u, txCount);

  /* Unknown address emits ARP request once until pending timer expires. */
  EXPECT_EQ(E_NOT_OK, TcpIpV2_ArpResolve(itf, 0xAC120002u, dstMac));
  ASSERT_EQ(3u, txCount);
  EXPECT_EQ(TCPIP_ARP_OP_REQUEST, Read16(&txFrames[2][6]));
  EXPECT_EQ(E_NOT_OK, TcpIpV2_ArpResolve(itf, 0xAC120002u, dstMac));
  EXPECT_EQ(3u, txCount);

  /* Cache aging evicts the learned entry and reports removal. */
  for (uint32_t i = 0u; i < TCPIP_ARP_AGE_TIMEOUT_MS; i++) {
    TcpIpV2_MainFunction();
  }
  EXPECT_EQ(E_OK, TcpIpV2_GetArpCacheEntries(ETH_CTRL, &numEntries, entries));
  EXPECT_EQ(0u, numEntries);
  EXPECT_EQ(2u, physChgCount);
  EXPECT_FALSE(physChgAdded);
}

// Spec: SWS_TCPIP_00029, RFC 791, RFC 792
TEST_F(TcpIpV2Test, Ipv4HeaderValidationAndIcmpEchoReply) {
  uint8_t echo[16];
  uint8_t bad[20];
  uint32_t drop = 0u;

  memset(echo, 0, sizeof(echo));
  echo[0] = TCPIP_ICMP_ECHO_REQUEST;
  Write16(&echo[2], Chk(echo, sizeof(echo)));

  InjectIpv4(HOST_IP, ECU_IP, TCPIP_PROTO_ICMP, echo, sizeof(echo));
  ASSERT_EQ(1u, txCount);
  EXPECT_EQ(ETH_FRAME_TYPE_IPV4, txTypes[0]);
  EXPECT_EQ(TCPIP_IPV4_HEADER_LENGTH + sizeof(echo), txLens[0]);
  EXPECT_EQ(0x45u, txFrames[0][0]);
  EXPECT_EQ(TCPIP_PROTO_ICMP, txFrames[0][9]);
  EXPECT_EQ(ECU_IP, Read32(&txFrames[0][12]));
  EXPECT_EQ(HOST_IP, Read32(&txFrames[0][16]));
  EXPECT_EQ(TCPIP_ICMP_ECHO_REPLY, txFrames[0][TCPIP_IPV4_HEADER_LENGTH]);
  EXPECT_EQ(0u, TcpIpV2_Checksum(
                    0u, &txFrames[0][TCPIP_IPV4_HEADER_LENGTH], sizeof(echo)));
  EXPECT_EQ(0, memcmp(&echo[4],
                      &txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 4], sizeof(echo) - 4u));

  /* Bad IPv4 checksum, expired TTL, fragmented packet and bad ICMP checksum drop. */
  BuildIpv4(bad, HOST_IP, ECU_IP, TCPIP_PROTO_ICMP, echo, sizeof(echo));
  bad[10] ^= 0xFFu;
  InjectIpv4Raw(bad, TCPIP_IPV4_HEADER_LENGTH + sizeof(echo));
  bad[10] ^= 0xFFu;
  bad[8] = 0u; /* TTL expired */
  InjectIpv4Raw(bad, TCPIP_IPV4_HEADER_LENGTH + sizeof(echo));
  bad[8] = 64u;
  bad[6] = 0x20u; /* MF flag (fragment) */
  InjectIpv4Raw(bad, TCPIP_IPV4_HEADER_LENGTH + sizeof(echo));
  bad[6] = 0u;
  echo[0] = TCPIP_ICMP_ECHO_REQUEST;
  Write16(&echo[2], 0u); /* invalid checksum */
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_PROTO_ICMP, echo, sizeof(echo));
  EXPECT_EQ(1u, txCount);
  EXPECT_EQ(E_OK, TcpIpV2_GetAndResetMeasurementData(TCPIP_MEAS_DROP_IPV4, TRUE, &drop));
  EXPECT_EQ(4u, drop);
}

// Spec: SWS_TCPIP_00017, SWS_TCPIP_00018, SWS_TCPIP_00025, SWS_TCPIP_00029,
// SWS_TCPIP_00171, RFC 768
TEST_F(TcpIpV2Test, UdpTransmitReceiveAndChecksum) {
  TcpIp_SocketIdType id = AllocUdpSocket(UDP_PORT);
  const uint8_t data[4] = {0xAAu, 0xBBu, 0xCCu, 0xDDu};
  TcpIp_SockAddrType remote;
  uint8_t badUdp[12];
  uint32_t drop = 0u;

  remote.Domain = TCPIP_AF_INET;
  remote.Port = HOST_PORT;
  TcpIpWrite32(remote.Addr, HOST_IP);
  EXPECT_EQ(E_OK, TcpIpV2_UdpTransmit(id, data, &remote, sizeof(data)));
  ASSERT_EQ(1u, txCount);
  EXPECT_EQ(ETH_FRAME_TYPE_IPV4, txTypes[0]);
  EXPECT_EQ(0, memcmp(lastTxDestMac, hostMac, 6u));
  EXPECT_EQ(TCPIP_IPPROTO_UDP, txFrames[0][9]);
  EXPECT_EQ(UDP_PORT, Read16(&txFrames[0][TCPIP_IPV4_HEADER_LENGTH]));
  EXPECT_EQ(HOST_PORT, Read16(&txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 2u]));
  EXPECT_EQ(TCPIP_UDP_HEADER_LENGTH + sizeof(data),
            Read16(&txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 4u]));
  EXPECT_EQ(0, memcmp(data,
                      &txFrames[0][TCPIP_IPV4_HEADER_LENGTH + TCPIP_UDP_HEADER_LENGTH],
                      sizeof(data)));
  EXPECT_EQ(0u, TcpIpV2_Checksum(
                    TcpIpV2_PseudoHeaderChecksum(ECU_IP, HOST_IP, TCPIP_IPPROTO_UDP,
                                                TCPIP_UDP_HEADER_LENGTH + sizeof(data)),
                    &txFrames[0][TCPIP_IPV4_HEADER_LENGTH],
                    TCPIP_UDP_HEADER_LENGTH + sizeof(data)));

  /* Incoming datagram delivered through the upper RxIndication callback. */
  InjectUdp(HOST_PORT, UDP_PORT, data, sizeof(data));
  ASSERT_EQ(1u, rxCap.Count);
  EXPECT_EQ(id, rxCap.SocketId);
  EXPECT_EQ(HOST_PORT, rxCap.Port);
  EXPECT_EQ(HOST_IP, rxCap.Addr);
  EXPECT_EQ(sizeof(data), rxCap.Len);
  EXPECT_EQ(0, memcmp(data, rxCap.Data, sizeof(data)));

  /* Invalid UDP checksum is dropped. */
  BuildUdp(badUdp, HOST_PORT, UDP_PORT, HOST_IP, ECU_IP, data, sizeof(data));
  badUdp[6] ^= 0xFFu;
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_UDP, badUdp, sizeof(badUdp));
  EXPECT_EQ(1u, rxCap.Count);
  EXPECT_EQ(E_OK, TcpIpV2_GetAndResetMeasurementData(TCPIP_MEAS_DROP_UDP, TRUE, &drop));
  EXPECT_EQ(1u, drop);

  /* Payload exceeding interface MTU is rejected. */
  uint8_t big[128];
  memset(big, 0, sizeof(big));
  EXPECT_EQ(TCPIP_E_MSGSIZE, TcpIpV2_UdpTransmit(id, big, &remote, sizeof(big)));
  EXPECT_EQ(1u, txCount);
  EXPECT_EQ(E_OK, TcpIpV2_Close(id, FALSE));
}

// Spec: SWS_TCPIP_00025, SWS_TCPIP_00029, RFC 768
TEST_F(TcpIpV2Test, UdpPullTransmitAndMulticast) {
  TcpIp_SocketIdType id = AllocUdpSocket(UDP_PORT);
  const uint8_t pulled[5] = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u};
  TcpIp_SockAddrType remote;

  memcpy(pullBuf, pulled, sizeof(pulled));
  pullLen = sizeof(pulled);
  remote.Domain = TCPIP_AF_INET;
  remote.Port = HOST_PORT;
  TcpIpWrite32(remote.Addr, HOST_IP);
  /* DataPtr == NULL and TotalLength == 0 pulls payload via CopyTxData(). */
  EXPECT_EQ(E_OK, TcpIpV2_UdpTransmit(id, NULL, &remote, 0u));
  ASSERT_EQ(1u, txCount);
  EXPECT_EQ(1u, pullTxCount);
  EXPECT_EQ(TCPIP_UDP_HEADER_LENGTH + sizeof(pulled),
            Read16(&txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 4u]));
  EXPECT_EQ(0, memcmp(pulled,
                      &txFrames[0][TCPIP_IPV4_HEADER_LENGTH + TCPIP_UDP_HEADER_LENGTH],
                      sizeof(pulled)));

  /* Multicast destination resolves to a multicast MAC without ARP. */
  TcpIpWrite32(remote.Addr, MULTICAST_IP);
  EXPECT_EQ(E_OK, TcpIpV2_UdpTransmit(id, pulled, &remote, sizeof(pulled)));
  ASSERT_EQ(2u, txCount);
  EXPECT_EQ(0x01u, lastTxDestMac[0]);
  EXPECT_EQ(0x00u, lastTxDestMac[1]);
  EXPECT_EQ(0x5Eu, lastTxDestMac[2]);
  EXPECT_EQ(MULTICAST_IP, Read32(&txFrames[1][16]));
}

// Spec: SWS_TCPIP_00022, SWS_TCPIP_00023, SWS_TCPIP_00029, RFC 793
TEST_F(TcpIpV2Test, TcpListenAcceptAndClientConnect) {
  TcpIp_SocketIdType listenId = AllocListenSocket(TCP_PORT);
  TcpIp_SocketIdType clientId = AllocClientSocket(CLIENT_LOCAL_PORT);
  uint32_t serverIsn;
  uint32_t clientIsn;

  /* Client SYN emitted on TcpConnect(). */
  ASSERT_EQ(1u, txCount);
  EXPECT_EQ(TCPIP_IPPROTO_TCP, txFrames[0][9]);
  EXPECT_EQ(HOST_PORT, Read16(&txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 2u]));
  EXPECT_EQ(TCPIP_TCP_SYN, txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 13]);
  EXPECT_EQ(0u, TcpChk(ECU_IP, HOST_IP, &txFrames[0][TCPIP_IPV4_HEADER_LENGTH], 20u));
  clientIsn = Read32(&txFrames[0][TCPIP_IPV4_HEADER_LENGTH + 4]);

  /* Incoming SYN on listen socket -> TcpAccepted + SYN|ACK. */
  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN, 0u, TCPIP_TCP_SYN, 512u, NULL, 0u);
  ASSERT_EQ(1u, acceptCount);
  EXPECT_EQ(listenId, acceptedListenId);
  EXPECT_EQ(HOST_PORT, acceptedRemote.Port);
  EXPECT_EQ(HOST_IP, TcpIpRead32(acceptedRemote.Addr));
  ASSERT_EQ(2u, txCount);
  EXPECT_EQ(TCPIP_TCP_SYN | TCPIP_TCP_ACK,
            txFrames[1][TCPIP_IPV4_HEADER_LENGTH + 13]);
  EXPECT_EQ(HOST_ISN + 1u, Read32(&txFrames[1][TCPIP_IPV4_HEADER_LENGTH + 8]));
  serverIsn = Read32(&txFrames[1][TCPIP_IPV4_HEADER_LENGTH + 4]);

  /* Final ACK completes the accepted connection -> TcpConnected for the accepted socket. */
  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN + 1u, serverIsn + 1u, TCPIP_TCP_ACK, 512u, NULL, 0u);
  EXPECT_EQ(TCPIP_TCP_STATE_ESTABLISHED,
            ((TcpIpV2_TcpConnCtxType *)testSockets[acceptedSockId].Private)->TcpState);
  ASSERT_EQ(1u, connectCount);
  EXPECT_EQ(acceptedSockId, connectedSockId);

  /* Server SYN|ACK completes the client connection -> TcpConnected + ACK. */
  uint8_t synAck[20];
  BuildTcp(synAck, HOST_PORT, CLIENT_LOCAL_PORT, HOST_ISN, clientIsn + 1u,
           TCPIP_TCP_SYN | TCPIP_TCP_ACK, 512u, HOST_IP, ECU_IP, NULL, 0u);
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, synAck, sizeof(synAck));
  ASSERT_EQ(2u, connectCount);
  EXPECT_EQ(clientId, connectedSockId);
  ASSERT_EQ(3u, txCount);
  EXPECT_EQ(TCPIP_TCP_ACK, txFrames[2][TCPIP_IPV4_HEADER_LENGTH + 13]);
  EXPECT_EQ(HOST_ISN + 1u, Read32(&txFrames[2][TCPIP_IPV4_HEADER_LENGTH + 8]));

  /* SYN with ACK is not treated as a new connection. */
  uint8_t syn[20];
  BuildTcp(syn, HOST_PORT, TCP_PORT + 1u, HOST_ISN, 0u, TCPIP_TCP_SYN | TCPIP_TCP_ACK,
           512u, HOST_IP, ECU_IP, NULL, 0u);
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, syn, sizeof(syn));
  EXPECT_EQ(1u, acceptCount);
}

// Spec: SWS_TCPIP_00024, SWS_TCPIP_00034, SWS_TCPIP_00225, RFC 793
TEST_F(TcpIpV2Test, TcpDataTransferAndConfirmation) {
  (void)AllocListenSocket(TCP_PORT);
  const uint8_t outData[4] = {0xDEu, 0xADu, 0xBEu, 0xEFu};
  const uint8_t inData[3] = {0x11u, 0x22u, 0x33u};
  uint8_t ack[20];
  uint8_t seg[23];
  TcpIpV2_TcpConnCtxType *conn;
  uint32_t serverIsn;
  uint32_t sentSeq;

  /* Establish accepted connection: SYN -> SYN|ACK -> ACK. */
  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN, 0u, TCPIP_TCP_SYN, 512u, NULL, 0u);
  ASSERT_EQ(1u, acceptCount);
  ASSERT_GE(txCount, 1u);
  serverIsn = Read32(&txFrames[txCount - 1u][TCPIP_IPV4_HEADER_LENGTH + 4]);
  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN + 1u, serverIsn + 1u, TCPIP_TCP_ACK, 512u, NULL, 0u);

  TcpIp_SocketIdType sockId = acceptedSockId;
  conn = (TcpIpV2_TcpConnCtxType *)testSockets[sockId].Private;
  ASSERT_EQ(TCPIP_TCP_STATE_ESTABLISHED, conn->TcpState);
  EXPECT_EQ(TCPIP_E_OK, TcpIpV2_IsConnectionReady(sockId, NULL));

  /* Upper-layer data segment; ACK from peer triggers TxConfirmation. */
  EXPECT_EQ(E_OK, TcpIpV2_TcpTransmit(sockId, outData, sizeof(outData), FALSE));
  ASSERT_EQ(2u, txCount);
  EXPECT_EQ(TCPIP_TCP_PSH | TCPIP_TCP_ACK,
            txFrames[1][TCPIP_IPV4_HEADER_LENGTH + 13]);
  EXPECT_EQ(0, memcmp(outData,
                      &txFrames[1][TCPIP_IPV4_HEADER_LENGTH + TCPIP_TCP_HEADER_LENGTH],
                      sizeof(outData)));
  EXPECT_EQ(0u, TcpChk(ECU_IP, HOST_IP, &txFrames[1][TCPIP_IPV4_HEADER_LENGTH],
                       TCPIP_TCP_HEADER_LENGTH + sizeof(outData)));
  sentSeq = Read32(&txFrames[1][TCPIP_IPV4_HEADER_LENGTH + 4]);
  BuildTcp(ack, HOST_PORT, TCP_PORT, HOST_ISN + 1u, sentSeq + sizeof(outData),
           TCPIP_TCP_ACK, 512u, HOST_IP, ECU_IP, NULL, 0u);
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, ack, sizeof(ack));
  EXPECT_EQ(1u, txConfCount);
  EXPECT_EQ(sockId, txConfSockId);
  EXPECT_EQ(sizeof(outData), txConfLen);

  /* Inbound data -> RxIndication, then TcpReceived frees the Rx window. */
  BuildTcp(seg, HOST_PORT, TCP_PORT, HOST_ISN + 1u, sentSeq + sizeof(outData),
           TCPIP_TCP_PSH | TCPIP_TCP_ACK, 512u, HOST_IP, ECU_IP, inData, sizeof(inData));
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, seg, sizeof(seg));
  ASSERT_EQ(1u, rxCap.Count);
  EXPECT_EQ(sockId, rxCap.SocketId);
  EXPECT_EQ(sizeof(inData), rxCap.Len);
  EXPECT_EQ(0, memcmp(inData, rxCap.Data, sizeof(inData)));
  EXPECT_EQ(sizeof(inData), conn->RxLen);
  EXPECT_EQ(E_OK, TcpIpV2_TcpReceived(sockId, sizeof(inData)));
  EXPECT_EQ(0u, conn->RxLen);
}

// Spec: RFC 793 (out-of-order reassembly), SWS_TCPIP_00034
TEST_F(TcpIpV2Test, TcpOutOfOrderReassembly) {
  (void)AllocListenSocket(TCP_PORT);
  const uint8_t d1[2] = {0xA1u, 0xA2u};
  const uint8_t d2[2] = {0xB1u, 0xB2u};
  uint8_t seg1[22];
  uint8_t seg2[22];
  TcpIpV2_TcpConnCtxType *conn;
  uint32_t serverIsn;
  uint32_t ack;

  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN, 0u, TCPIP_TCP_SYN, 512u, NULL, 0u);
  ASSERT_GE(txCount, 1u);
  serverIsn = Read32(&txFrames[txCount - 1u][TCPIP_IPV4_HEADER_LENGTH + 4]);
  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN + 1u, serverIsn + 1u, TCPIP_TCP_ACK, 512u, NULL, 0u);
  conn = (TcpIpV2_TcpConnCtxType *)testSockets[acceptedSockId].Private;
  ack = conn->SndNxt;

  /* Deliver the second segment first: queued in the OOO pool. */
  BuildTcp(seg2, HOST_PORT, TCP_PORT, HOST_ISN + 3u, ack, TCPIP_TCP_PSH | TCPIP_TCP_ACK,
           512u, HOST_IP, ECU_IP, d2, sizeof(d2));
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, seg2, sizeof(seg2));
  EXPECT_EQ(0u, rxCap.Count);

  /* Deliver the missing first segment: both are delivered in sequence. */
  BuildTcp(seg1, HOST_PORT, TCP_PORT, HOST_ISN + 1u, ack, TCPIP_TCP_PSH | TCPIP_TCP_ACK,
           512u, HOST_IP, ECU_IP, d1, sizeof(d1));
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, seg1, sizeof(seg1));
  ASSERT_EQ(2u, rxCap.Count);
  EXPECT_EQ(0, memcmp(d1, rxCap.Data, sizeof(d1)));
  EXPECT_EQ(0, memcmp(d2, &rxCap.Data[sizeof(d1)], sizeof(d2)));
}

// Spec: SWS_TCPIP_00034, RFC 793 (retransmission on Tx failure and RTO)
TEST_F(TcpIpV2Test, TcpShortRetryAndRtoRetransmit) {
  /* Complete the deferred gratuitous ARP announcement first so frame counts
   * below only observe TCP segments. */
  TcpIpV2_MainFunction();
  txCount = 0u;
  (void)AllocListenSocket(TCP_PORT);
  const uint8_t data[3] = {0x01u, 0x02u, 0x03u};
  TcpIpV2_TcpConnCtxType *conn;
  uint32_t serverIsn;

  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN, 0u, TCPIP_TCP_SYN, 512u, NULL, 0u);
  ASSERT_GE(txCount, 1u);
  serverIsn = Read32(&txFrames[txCount - 1u][TCPIP_IPV4_HEADER_LENGTH + 4]);
  InjectTcp(HOST_PORT, TCP_PORT, HOST_ISN + 1u, serverIsn + 1u, TCPIP_TCP_ACK, 512u, NULL, 0u);
  conn = (TcpIpV2_TcpConnCtxType *)testSockets[acceptedSockId].Private;

  /* Transient EthIf buffer failure triggers bounded short retries. */
  forceBufRet = BUFREQ_E_NOT_OK;
  /* Data is staged into TxBuffer; transient EthIf failures are short-retried. */
  EXPECT_EQ(E_OK, TcpIpV2_TcpTransmit(acceptedSockId, data, sizeof(data), FALSE));
  EXPECT_EQ(TCPIP_TCP_TX_RETRY_MAX, conn->RetryCount);
  uint8_t framesBefore = txCount;
  TcpIpV2_MainFunction();
  EXPECT_EQ(framesBefore, txCount);
  forceBufRet = BUFREQ_OK;
  TcpIpV2_MainFunction();
  EXPECT_EQ(framesBefore + 1u, txCount);
  EXPECT_EQ(0u, conn->RetryCount);
  EXPECT_EQ(0, memcmp(data,
                      &txFrames[txCount - 1u][TCPIP_IPV4_HEADER_LENGTH +
                                               TCPIP_TCP_HEADER_LENGTH],
                      sizeof(data)));

  /* No peer ACK -> RTO retransmits the unacknowledged data. */
  uint8_t framesAfterAckWait = txCount;
  for (uint32_t i = 0u; i < TCPIP_TCP_RTO_MS + 2u; i++) {
    TcpIpV2_MainFunction();
  }
  EXPECT_GT(txCount, framesAfterAckWait);
}

// Spec: SWS_TCPIP_00003, SWS_TCPIP_00018, SWS_TCPIP_00042, SWS_TCPIP_00255
TEST_F(TcpIpV2Test, DetValidationAndSocketPoolExhaustion) {
  TcpIp_SocketIdType id = TCPIP_SOCKETID_INVALID;
  TcpIp_SocketIdType ids[6];
  uint16_t port = UDP_PORT;
  uint8_t buf[4] = {0};
  TcpIp_SockAddrType addr;

  TcpIpV2_GetVersionInfo(NULL);
  EXPECT_EQ(TCPIP_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_SoAdGetSocket(0x1234u, TCPIP_IPPROTO_UDP, &id));
  EXPECT_EQ(TCPIP_E_AFNOSUPPORT, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, 0x99u, &id));
  EXPECT_EQ(TCPIP_E_PROTOTYPE, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_UDP, NULL));
  EXPECT_EQ(TCPIP_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_Bind(99u, TCPIP_LOCALADDRID_ANY, &port));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_Bind(0u, TCPIP_LOCALADDRID_ANY, NULL));
  EXPECT_EQ(TCPIP_E_PARAM_POINTER, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_UdpTransmit(99u, buf, &addr, sizeof(buf)));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_TcpConnect(99u, &addr));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_TcpListen(99u, 1u));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_TcpReceived(99u, 1u));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(E_NOT_OK, TcpIpV2_TcpTransmit(99u, buf, sizeof(buf), FALSE));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_EQ(TCPIP_E_NOT_OK, TcpIpV2_IsConnectionReady(99u, NULL));
  EXPECT_EQ(TCPIP_E_INV_ARG, detEvents[detCount - 1u].ErrorId);
  EXPECT_GT(detCount, 0u);
  for (uint8_t i = 0u; i < detCount; i++) {
    EXPECT_EQ(MODULE_ID_TCPIP, detEvents[i].ModuleId);
  }

  /* Static socket pool: 6 sockets, then exhaustion, then release. */
  for (uint8_t i = 0u; i < 6u; i++) {
    EXPECT_EQ(E_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_UDP, &ids[i]));
  }
  EXPECT_EQ(E_NOT_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_UDP, &id));
  EXPECT_EQ(E_OK, TcpIpV2_Close(ids[2], FALSE));
  EXPECT_EQ(E_OK, TcpIpV2_SoAdGetSocket(TCPIP_AF_INET, TCPIP_IPPROTO_UDP, &id));
  EXPECT_EQ(ids[2], id);
  for (uint8_t i = 0u; i < 6u; i++) {
    EXPECT_EQ(E_OK, TcpIpV2_Close(ids[i], FALSE));
  }
}

// Spec: SWS_TCPIP_00017, SWS_TCPIP_00022, SWS_TCPIP_00255, RFC 793
TEST_F(TcpIpV2Test, TcpConnectTimeoutAndAcceptReject) {
  (void)AllocListenSocket(TCP_PORT);
  TcpIp_SocketIdType clientId = AllocClientSocket(0u);
  uint8_t syn[20];

  EXPECT_EQ(TCPIP_SOCK_CONNECTING, testSockets[clientId].State);
  for (uint32_t i = 0u; i < TCPIP_TCP_CONNECT_TIMEOUT_MS + 2u; i++) {
    TcpIpV2_MainFunction();
  }
  EXPECT_EQ(TCPIP_SOCK_FREE, testSockets[clientId].State);
  ASSERT_GE(runtimeCount, 1u);
  EXPECT_EQ(TCPIP_E_TIMEDOUT, runtimeEvents[0].ErrorId);
  EXPECT_EQ(TCPIP_TCP_CLOSED, lastEvent);

  /* Upper layer can reject an incoming connection (no SYN-ACK emitted). */
  acceptRetForce = E_NOT_OK;
  uint8_t framesBefore = txCount;
  BuildTcp(syn, HOST_PORT, TCP_PORT, HOST_ISN, 0u, TCPIP_TCP_SYN, 512u,
           HOST_IP, ECU_IP, NULL, 0u);
  InjectIpv4(HOST_IP, ECU_IP, TCPIP_IPPROTO_TCP, syn, sizeof(syn));
  EXPECT_EQ(1u, acceptCount);
  EXPECT_EQ(framesBefore, txCount);
  uint32_t drop = 0u;
  EXPECT_EQ(E_OK, TcpIpV2_GetAndResetMeasurementData(TCPIP_MEAS_DROP_TCP, TRUE, &drop));
  EXPECT_GE(drop, 1u);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
