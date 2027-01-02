/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 *
 * ref: Specification of TCP/IP Stack AUTOSAR CP Release 4.4.0
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <string.h>
#include <stdlib.h>

#if defined(linux) && !defined(USE_LWIP)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <errno.h>
#include <sys/time.h>
#include <time.h>
#elif defined(_WIN32) && !defined(USE_LWIP)
#include <Ws2tcpip.h>
#include <windows.h>
#include <winsock2.h>
#include <ws2def.h>
#include <errno.h>
#include <iphlpapi.h>
#else
#include "lwip/opt.h"
#include "lwip/sockets.h"
#endif

#include "TcpIp.h"
#include "TcpIp_Priv.h"
#include "Std_Debug.h"

#include "Det.h"

/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TCPIP -10
#define AS_LOG_TCPIPI 1
#define AS_LOG_TCPIPE 2

#ifndef TCPIP_MAX_DATA_SIZE
#define TCPIP_MAX_DATA_SIZE 1420
#endif

/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern const TcpIp_ConfigType TcpIp_Config;
/* ================================ [ DATAS     ] ============================================== */
static boolean lInitialized = FALSE;
static boolean lLinkedUp = FALSE;
/* ================================ [ LOCALS    ] ============================================== */
#if defined(_WIN32) && !defined(USE_LWIP)
#define TcpIpMalloc(x) HeapAlloc(GetProcessHeap(), 0, (x))
#define TcpIpFree(x) HeapFree(GetProcessHeap(), 0, (x))
Std_ReturnType TcpIp_GetAdapterAddress(uint32_t number, TcpIp_SockAddrType *addr) {
  Std_ReturnType ret = E_OK;
  DWORD dwRetVal = 0;
  int i = 0;
  ULONG flags = GAA_FLAG_INCLUDE_PREFIX;
  ULONG family = AF_INET;
  PIP_ADAPTER_ADDRESSES pAddresses = NULL;
  ULONG outBufLen = 0;
  ULONG Iterations = 0;

  PIP_ADAPTER_ADDRESSES pCurrAddresses = NULL;
  PIP_ADAPTER_UNICAST_ADDRESS pUnicast = NULL;

  // Allocate a 15 KB buffer to start with.
  outBufLen = 15000;

  do {
    pAddresses = (IP_ADAPTER_ADDRESSES *)TcpIpMalloc(outBufLen);
    if (pAddresses == NULL) {
      printf("Memory allocation failed for IP_ADAPTER_ADDRESSES struct\n");
      ret = E_NOT_OK;
    }

    dwRetVal = GetAdaptersAddresses(family, flags, NULL, pAddresses, &outBufLen);

    if (dwRetVal == ERROR_BUFFER_OVERFLOW) {
      TcpIpFree(pAddresses);
      pAddresses = NULL;
      ret = E_NOT_OK;
    } else {
      break;
    }

    if (number == Iterations) {
      break;
    }

    Iterations++;

  } while ((dwRetVal == ERROR_BUFFER_OVERFLOW) && (Iterations < 3));

  Iterations = 0;
  ret = E_NOT_OK;
  if (dwRetVal == NO_ERROR) {
    // If successful, output some information from the data we received
    pCurrAddresses = pAddresses;
    while (pCurrAddresses) {
      if (IfOperStatusUp == pCurrAddresses->OperStatus) {
        if (pCurrAddresses->PhysicalAddressLength != 0) {
          printf("Adapter[%d]: ", (int)Iterations);
          for (i = 0; i < (int)pCurrAddresses->PhysicalAddressLength; i++) {
            if (i == (pCurrAddresses->PhysicalAddressLength - 1))
              printf("%.2X\n", (int)pCurrAddresses->PhysicalAddress[i]);
            else
              printf("%.2X-", (int)pCurrAddresses->PhysicalAddress[i]);
          }
        } else {
          printf("Adapter[%d]: localhost\n", (int)Iterations);
        }
        pUnicast = pCurrAddresses->FirstUnicastAddress;
        if (pUnicast != NULL) {
          for (i = 0; pUnicast != NULL; i++) {
            uint8_t *ipaddr = (uint8_t *)&pUnicast->Address.lpSockaddr->sa_data[2];
            printf("\tUnicast[%d]: %u.%u.%u.%u\n", i, ipaddr[0], ipaddr[1], ipaddr[2], ipaddr[3]);
            if ((i == 0) && (Iterations == number)) {
              memcpy(addr->Addr, ipaddr, 4);
              ret = E_OK;
            }
            pUnicast = pUnicast->Next;
          }
        }
        Iterations++;
      }
      pCurrAddresses = pCurrAddresses->Next;
    }
  }

  if (pAddresses) {
    TcpIpFree(pAddresses);
  }
  return ret;
}
#endif

#ifndef USE_LWIP
uint32_t TcpIp_GetLocalIpAddr(TcpIp_LocalAddrIdType localAddrId) {
  static uint32_t u32AddrLocal = INADDR_ANY;
  static boolean bAddrLocalSetup = FALSE;
  char *ip;
  if (FALSE == bAddrLocalSetup) {
    ip = getenv("AS_LOCAL_IP");
    if (NULL == ip) {
#ifdef _WIN32
      TcpIp_SockAddrType addr;
      static char lIPStr[64];
      static bool lGeted = FALSE;
      static bool lAvaiable = FALSE;
      if (FALSE == lGeted) {
        if (E_OK == TcpIp_GetAdapterAddress(localAddrId, &addr)) {
          snprintf(lIPStr, sizeof(lIPStr), "%d.%d.%d.%d", addr.Addr[0], addr.Addr[1], addr.Addr[2],
                   addr.Addr[3]);
          ASLOG(WARN, ("env AS_LOCAL_IP not set, using adapter 0, IP is %s\n", lIPStr));
          lAvaiable = TRUE;
        }
        lGeted = TRUE;
      }
      if (lAvaiable) {
        ip = lIPStr;
      } else {
#endif
        ip = "0.0.0.0";
        ASLOG(WARN, ("env AS_LOCAL_IP not set, default %s, using any adapter\n", ip));
#ifdef _WIN32
      }
#endif
    } else {
      ASLOG(INFO, ("AS_LOCAL_IP is %s\n", ip));
    }
    u32AddrLocal = inet_addr(ip);
    bAddrLocalSetup = TRUE;
  }
  return u32AddrLocal;
}
#endif

/* ================================ [ FUNCTIONS ] ============================================== */
void TcpIp_Init(const TcpIp_ConfigType *configPtr) {
  if (FALSE == lInitialized) {
    TcpIp_Config.InitFnc();
    lInitialized = TRUE;
  }
}

void TcpIp_MainFunction(void) {
  boolean bLinkedUp;
  TcpIp_Config.MainFnc();
  bLinkedUp = TCPIP_API(IsLinkedUp)();
  if (bLinkedUp != lLinkedUp) {
    lLinkedUp = bLinkedUp;
    ASLOG(TCPIPI, ("link %s\n", lLinkedUp ? "up" : "down"));
  }
}

TcpIp_SocketIdType TcpIp_Create(TcpIp_ProtocolType protocol) {
  TcpIp_SocketIdType sockId;
  int type;
  int on = 1;

  DET_VALIDATE(TRUE == lInitialized, 0xF1, TCPIP_E_UNINIT, return -1);

  if (TCPIP_IPPROTO_TCP == protocol) {
    type = SOCK_STREAM;
  } else {
    type = SOCK_DGRAM;
  }

  sockId = socket(AF_INET, type, 0);
  if (sockId >= 0) {
    setsockopt(sockId, SOL_SOCKET, SO_REUSEADDR, (char *)&on, sizeof(int));
    if (TCPIP_IPPROTO_UDP == protocol) {
      TcpIp_SetNonBlock(sockId, TRUE);
    }
  }

  ASLOG(TCPIP, ("[%d] %s created\n", sockId, type == SOCK_STREAM ? "TCP" : "UDP"));

  return sockId;
}

Std_ReturnType TcpIp_SetNonBlock(TcpIp_SocketIdType socketId, boolean nonBlocked) {
  Std_ReturnType ret = E_OK;
  int r;
#if defined(_WIN32) && !defined(USE_LWIP)
  u_long iMode = (u_long)nonBlocked;
  r = ioctlsocket(socketId, FIONBIO, &iMode);
#else
  int on = (int)nonBlocked;
  r = ioctl(socketId, FIONBIO, &on);
#endif

  if (0 != r) {
    ASLOG(TCPIPE, ("[%d] set non block falied: %d\n", socketId, r));
    ret = E_NOT_OK;
  }

  return ret;
}

Std_ReturnType TcpIp_SetTimeout(TcpIp_SocketIdType socketId, uint32_t timeoutMs) {
  Std_ReturnType ret = E_OK;
  int r;
#if defined(linux) || defined(USE_LWIP)
  struct timeval tv;
  tv.tv_sec = 0;
  tv.tv_usec = timeoutMs * 1000;
  r = setsockopt(socketId, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof tv);
#elif defined(_WIN32)
  DWORD timeout = timeoutMs;
  r = setsockopt(socketId, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof timeout);
#endif

  if (0 != r) {
    ASLOG(TCPIPE, ("[%d] set timeout falied: %d\n", socketId, r));
    ret = E_NOT_OK;
  }

  return ret;
}

Std_ReturnType TcpIp_Close(TcpIp_SocketIdType socketId, boolean abort) {
  int r;
  Std_ReturnType ret = E_OK;
  (void)abort;
#if defined(_WIN32) && !defined(USE_LWIP)
  r = closesocket(socketId);
#else
  r = close(socketId);
#endif
  if (0 != r) {
    ret = E_NOT_OK;
  }

  ASLOG(TCPIP, ("[%d] close\n", socketId));

  return ret;
}

Std_ReturnType TcpIp_Bind(TcpIp_SocketIdType socketId, TcpIp_LocalAddrIdType localAddrId,
                          uint16_t *portPtr) {
  Std_ReturnType ret = E_OK;

  int r;
#ifdef USE_LWIP
  int on = 1;
#endif
  struct sockaddr_in sLocalAddr;
#ifdef USE_LWIP
  setsockopt(socketId, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(int)); /* Set socket to no delay */
#endif
  memset((char *)&sLocalAddr, 0, sizeof(sLocalAddr));
  sLocalAddr.sin_family = AF_INET;
#ifdef USE_LWIP
  sLocalAddr.sin_len = sizeof(sLocalAddr);
#endif
#if (defined(_WIN32) || defined(linux)) && !defined(USE_LWIP)
  if (localAddrId == TCPIP_LOCALADDRID_ANY) {
    sLocalAddr.sin_addr.s_addr = htonl(INADDR_ANY);
  } else if (localAddrId == TCPIP_LOCALADDRID_LOCALHOST) {
    sLocalAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
  } else {
    sLocalAddr.sin_addr.s_addr = TcpIp_GetLocalIpAddr(localAddrId);
  }
#else
  sLocalAddr.sin_addr.s_addr = htonl(INADDR_ANY);
#endif
  sLocalAddr.sin_port = htons(*portPtr);

  r = bind(socketId, (struct sockaddr *)&sLocalAddr, sizeof(sLocalAddr));
  if (0 != r) {
    ret = E_NOT_OK;
    ASLOG(TCPIPE,
          ("[%d] bind to adapter %d port %d failed: %d\n", socketId, localAddrId, *portPtr, r));
  } else {
    TcpIp_SetNonBlock(socketId, TRUE);
  }

  if (E_OK == ret) {
    socklen_t len = sizeof(sLocalAddr);
    r = getsockname(socketId, (struct sockaddr *)&sLocalAddr, &len);
    if (r < 0) {
      ASLOG(TCPIPE, ("[%d] failed to getsockname: %d\n", socketId, r));
      ret = E_NOT_OK;
    } else {
      ASLOG(TCPIP, ("[%d] bind to adapter %d port %d: %d.%d.%d.%d:%d\n", socketId, localAddrId,
                    *portPtr, ((uint8_t *)&sLocalAddr.sin_addr)[0],
                    ((uint8_t *)&sLocalAddr.sin_addr)[1], ((uint8_t *)&sLocalAddr.sin_addr)[2],
                    ((uint8_t *)&sLocalAddr.sin_addr)[3], ntohs(sLocalAddr.sin_port)));
      *portPtr = ntohs(sLocalAddr.sin_port);
    }
  }

  return ret;
}

Std_ReturnType TcpIp_AddToMulticast(TcpIp_SocketIdType socketId, TcpIp_SockAddrType *ipv4Addr) {
  int r;
  Std_ReturnType ret = E_NOT_OK;
#ifdef USE_LWIP
  ip_addr_t ipaddr;
#endif
  struct ip_mreq mreq;

#ifdef USE_LWIP
  memcpy(&ipaddr.addr, ipv4Addr->Addr, 4);
  if (ip_addr_ismulticast(&ipaddr)) {
#endif

#ifndef USE_LWIP
    memcpy(&mreq.imr_multiaddr.s_addr, ipv4Addr->Addr, 4);
    mreq.imr_interface.s_addr = TcpIp_GetLocalIpAddr(0);
#else
  mreq.imr_multiaddr.s_addr = ipaddr.addr;
  mreq.imr_interface.s_addr = netif_default->ip_addr.addr;
#endif
    r = setsockopt(socketId, IPPROTO_IP, IP_ADD_MEMBERSHIP, (char *)&mreq, sizeof(mreq));
    ASLOG(TCPIP, ("[%d] multicast on %d.%d.%d.%d:%d\n", socketId, ipv4Addr->Addr[0],
                  ipv4Addr->Addr[1], ipv4Addr->Addr[2], ipv4Addr->Addr[3], ipv4Addr->Port));
    if (0 == r) {
      ret = E_OK;
    } else {
      ASLOG(TCPIPE, ("[%d] multicast on %d.%d.%d.%d:%d error: %d\n", socketId, ipv4Addr->Addr[0],
                     ipv4Addr->Addr[1], ipv4Addr->Addr[2], ipv4Addr->Addr[3], ipv4Addr->Port, r));
    }
#ifdef USE_LWIP
  }
#endif
  return ret;
}

Std_ReturnType TcpIp_SetMulticastIF(TcpIp_SocketIdType socketId,
                                    TcpIp_LocalAddrIdType localAddrId) {
  int r;
  Std_ReturnType ret = E_OK;
  struct in_addr localInterface;
#ifndef USE_LWIP
  localInterface.s_addr = TcpIp_GetLocalIpAddr(localAddrId);
#else
  localInterface.s_addr = netif_default->ip_addr.addr;
#endif
  r = setsockopt(socketId, IPPROTO_IP, IP_MULTICAST_IF, (char *)&localInterface,
                 sizeof(localInterface));
  if (0 != r) {
    ASLOG(TCPIPE, ("setsockopt(IP_MULTICAST_IF) failed\n"));
    ret = E_NOT_OK;
  }

  return ret;
}

Std_ReturnType TcpIp_TcpKeepAlive(TcpIp_SocketIdType socketId, uint32_t idel, uint32_t interval,
                                  uint32_t count) {
  Std_ReturnType ret = E_OK;
#if defined(_WIN32) && !defined(USE_LWIP)
#ifdef SIO_KEEPALIVE_VALS
  struct tcp_keepalive keepin;
  struct tcp_keepalive keepout;
  DWORD bytesnum;
#endif
#else
  int keepalive = 1;
#ifndef USE_LWIP
  int keepInterval = interval;
  int keepIdle = idel;
  int keepCount = count;
#endif
#endif
  int r = 0;

#if defined(_WIN32) && !defined(USE_LWIP)
#ifdef SIO_KEEPALIVE_VALS
  keepin.keepaliveinterval = interval * 1000;
  keepin.keepalivetime = idel * 1000;
  keepin.onoff = 1;
  r = WSAIoctl(socketId, SIO_KEEPALIVE_VALS, &keepin, sizeof(keepin), &keepout, sizeof(keepout),
               &bytesnum, NULL, NULL);
#endif
#else
#ifndef USE_LWIP
  r = setsockopt(socketId, SOL_TCP, TCP_KEEPIDLE, (void *)&keepIdle, sizeof(keepIdle));
  r |= setsockopt(socketId, SOL_TCP, TCP_KEEPINTVL, (void *)&keepInterval, sizeof(keepInterval));
  r |= setsockopt(socketId, SOL_TCP, TCP_KEEPCNT, (void *)&keepCount, sizeof(keepCount));
#endif
  r |= setsockopt(socketId, SOL_SOCKET, SO_KEEPALIVE, (void *)&keepalive, sizeof(keepalive));
#endif

  if (0 != r) {
    ret = E_NOT_OK;
    ASLOG(TCPIP, ("[%d] keep alive fail\n", socketId));
  }

  return ret;
}

Std_ReturnType TcpIp_TcpListen(TcpIp_SocketIdType socketId, uint16_t maxChannels) {
  Std_ReturnType ret = E_NOT_OK;
  int r;

  r = listen(socketId, maxChannels);
  if (0 == r) {
    ret = E_OK;
  } else {
    ASLOG(TCPIPE, ("[%d] listen failed: %d\n", socketId, r));
  }
  ASLOG(TCPIP, ("[%d] listen(%d) \n", socketId, maxChannels));

  return ret;
}

Std_ReturnType TcpIp_TcpAccept(TcpIp_SocketIdType socketId, TcpIp_SocketIdType *acceptSock,
                               TcpIp_SockAddrType *remoteAddrPtr) {
  Std_ReturnType ret = E_OK;
  int clientFd;
  struct sockaddr_in client_addr;
  int addrlen = sizeof(client_addr);

  clientFd = accept(socketId, (struct sockaddr *)&client_addr, (socklen_t *)&addrlen);

  if (clientFd >= 0) {
    /* New connection established */
    TcpIp_SetNonBlock(clientFd, TRUE);

    TcpIp_TcpKeepAlive(clientFd, 10, 1, 3);
    remoteAddrPtr->Port = htons(client_addr.sin_port);
    memcpy(remoteAddrPtr->Addr, &client_addr.sin_addr.s_addr, 4);
    ASLOG(TCPIP, ("[%d] accept %d.%d.%d.%d:%d as %d\n", socketId, remoteAddrPtr->Addr[0],
                  remoteAddrPtr->Addr[1], remoteAddrPtr->Addr[2], remoteAddrPtr->Addr[3],
                  remoteAddrPtr->Port, clientFd));
    *acceptSock = (TcpIp_SocketIdType)clientFd;
  } else {
    ret = E_NOT_OK;
  }

  return ret;
}

Std_ReturnType TcpIp_IsTcpStatusOK(TcpIp_SocketIdType socketId) {
  Std_ReturnType ret = E_OK;
  int sockErr = 0, r;
  socklen_t sockErrLen = sizeof(sockErr);

  r = getsockopt(socketId, SOL_SOCKET, SO_ERROR, (char *)&sockErr, &sockErrLen);
  if (r != 0) {
    ret = E_NOT_OK;
  } else {
    if ((sockErr != 0) && (sockErr != EWOULDBLOCK)) {
      ret = E_NOT_OK;
      ASLOG(TCPIP, ("[%d] status bad\n", socketId));
    }
  }

  return ret;
}

Std_ReturnType TcpIp_Recv(TcpIp_SocketIdType socketId, uint8_t *bufPtr,
                          uint32_t *length /* InOut */) {
  Std_ReturnType ret = E_OK;
  int nbytes;

  nbytes = recv(socketId, (char *)bufPtr, *length, 0);

  *length = 0;
  if (nbytes > 0) {
    *length = nbytes;
    ASLOG(TCPIP, ("[%d] recv %d bytes\n", socketId, nbytes));
  } else if (nbytes < -1) {
    ret = E_NOT_OK;
    ASLOG(TCPIPE, ("[%d] recv got error %d\n", socketId, nbytes));

  } else if (-1 == nbytes) {
#ifndef USE_LWIP
#ifdef _WIN32
    if ((10035 != WSAGetLastError()) && (10060 != WSAGetLastError()))
#else
    if (EAGAIN != errno)
#endif
    {
#ifdef _WIN32
      ASLOG(TCPIPE, ("[%d] recv got error %d\n", socketId, WSAGetLastError()));
#else
      ASLOG(TCPIPE, ("[%d] recv got error %d\n", socketId, errno));
#endif
      ret = E_NOT_OK;
    } else {
      /* Resource temporarily unavailable. */
    }
#endif
  } else {
    /* got nothing */
  }

  return ret;
}

Std_ReturnType TcpIp_RecvFrom(TcpIp_SocketIdType socketId, TcpIp_SockAddrType *remoteAddrPtr,
                              uint8_t *bufPtr, uint32_t *length /* InOut */) {
  Std_ReturnType ret = E_OK;
  struct sockaddr_in fromAddr;
  socklen_t fromAddrLen = sizeof(fromAddr);
  int nbytes;

  nbytes =
    recvfrom(socketId, (char *)bufPtr, *length, 0, (struct sockaddr *)&fromAddr, &fromAddrLen);

  *length = 0;
  if (nbytes > 0) {
    remoteAddrPtr->Port = htons(fromAddr.sin_port);
    memcpy(remoteAddrPtr->Addr, &fromAddr.sin_addr.s_addr, 4);
    ASLOG(TCPIP, ("[%d] recv %d bytes from %d.%d.%d.%d:%d\n", socketId, nbytes,
                  remoteAddrPtr->Addr[0], remoteAddrPtr->Addr[1], remoteAddrPtr->Addr[2],
                  remoteAddrPtr->Addr[3], remoteAddrPtr->Port));
    *length = nbytes;
  } else if (nbytes < -1) {
    ret = E_NOT_OK;
    ASLOG(TCPIPE, ("[%d] recvfrom got error %d\n", socketId, nbytes));
  } else if (-1 == nbytes) {
#ifndef USE_LWIP
#ifdef _WIN32
    if ((10035 != WSAGetLastError()) && (10060 != WSAGetLastError()))
#else
    if (EAGAIN != errno)
#endif
    {
#ifdef _WIN32
      ASLOG(TCPIPE, ("[%d] recvfrom got error %d\n", socketId, WSAGetLastError()));
#else
      ASLOG(TCPIPE, ("[%d] recvfrom got error %d\n", socketId, errno));
#endif
      ret = E_NOT_OK;
    } else {
      /* Resource temporarily unavailable. */
    }
#endif
  } else {
    /* got nothing */
  }

  return ret;
}

Std_ReturnType TcpIp_SendTo(TcpIp_SocketIdType socketId, const TcpIp_SockAddrType *remoteAddrPtr,
                            const uint8_t *bufPtr, uint32_t length) {
  Std_ReturnType ret = E_OK;
  struct sockaddr_in toAddr;
  socklen_t toAddrLen = sizeof(toAddr);
  int nbytes;

  toAddr.sin_family = AF_INET;
#ifdef USE_LWIP
  toAddr.sin_len = sizeof(toAddr);
#endif

  memcpy(&toAddr.sin_addr.s_addr, remoteAddrPtr->Addr, 4);
  toAddr.sin_port = htons(remoteAddrPtr->Port);
  nbytes = sendto(socketId, (char *)bufPtr, length, 0, (struct sockaddr *)&toAddr, toAddrLen);

  ASLOG(TCPIP, ("[%d] send to %d.%d.%d.%d:%d %d/%d bytes\n", socketId, remoteAddrPtr->Addr[0],
                remoteAddrPtr->Addr[1], remoteAddrPtr->Addr[2], remoteAddrPtr->Addr[3],
                remoteAddrPtr->Port, nbytes, length));

  if (nbytes != length) {
    ASLOG(TCPIPE, ("[%d] sendto(%d.%d.%d.%d:%d, %d), error is %d\n", socketId,
                   remoteAddrPtr->Addr[0], remoteAddrPtr->Addr[1], remoteAddrPtr->Addr[2],
                   remoteAddrPtr->Addr[3], remoteAddrPtr->Port, length, nbytes));
    if (nbytes >= 0) {
      ret = TCPIP_E_NOSPACE;
    } else {
      ret = E_NOT_OK;
    }
  }

  return ret;
}

Std_ReturnType TcpIp_Send(TcpIp_SocketIdType socketId, const uint8_t *bufPtr, uint32_t length) {
  Std_ReturnType ret = E_OK;
  int nbytes;

  nbytes = send(socketId, (char *)bufPtr, length, 0);
  ASLOG(TCPIP, ("[%d] send(%d/%d)\n", socketId, nbytes, length));

  if (nbytes != length) {
    ASLOG(TCPIPE, ("[%d] send(%d), error is %d\n", socketId, length, nbytes));
    if (nbytes >= 0) {
      ret = TCPIP_E_NOSPACE;
    } else {
      ret = E_NOT_OK;
    }
  }

  return ret;
}

Std_ReturnType TcpIp_TcpConnect(TcpIp_SocketIdType socketId,
                                const TcpIp_SockAddrType *remoteAddrPtr) {
  Std_ReturnType ret = E_NOT_OK;
  int r;
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(struct sockaddr_in));
  addr.sin_family = AF_INET;
  memcpy(&addr.sin_addr.s_addr, remoteAddrPtr->Addr, 4);
  addr.sin_port = htons(remoteAddrPtr->Port);

  r = connect(socketId, (struct sockaddr *)&addr, sizeof(struct sockaddr));
  if (0 == r) {
    TcpIp_SetNonBlock(socketId, TRUE);
    ret = E_OK;
  } else {
    ASLOG(TCPIPE, ("[%d] connect %d.%d.%d.%d:%d failed: %d\n", socketId, remoteAddrPtr->Addr[0],
                   remoteAddrPtr->Addr[1], remoteAddrPtr->Addr[2], remoteAddrPtr->Addr[3],
                   remoteAddrPtr->Port, r));
  }

  ASLOG(TCPIP,
        ("[%d] connect %d.%d.%d.%d:%d\n", socketId, remoteAddrPtr->Addr[0], remoteAddrPtr->Addr[1],
         remoteAddrPtr->Addr[2], remoteAddrPtr->Addr[3], remoteAddrPtr->Port));

  return ret;
}

Std_ReturnType TcpIp_SetupAddrFrom(TcpIp_SockAddrType *remoteAddrPtr, uint32_t ipv4Addr,
                                   uint16_t port) {
  uint32_t u32Addr = htonl(ipv4Addr);
  memcpy(remoteAddrPtr->Addr, &u32Addr, 4);
  remoteAddrPtr->Port = port;
  return E_OK;
}

uint32_t TcpIp_InetAddr(const char *ip) {
  uint32_t u32Addr;
#ifndef USE_LWIP
  u32Addr = inet_addr(ip);
#else
  u32Addr = ipaddr_addr(ip);
#endif
  u32Addr = ntohl(u32Addr);
  return u32Addr;
}

Std_ReturnType TcpIp_GetIpAddr(TcpIp_LocalAddrIdType localAddrId, TcpIp_SockAddrType *ipAddrPtr,
                               uint8_t *netmaskPtr, TcpIp_SockAddrType *defaultRouterPtr) {
#ifdef USE_LWIP
  memcpy(ipAddrPtr->Addr, &netif_default->ip_addr.addr, 4);
  return E_OK;
#else
  uint32_t u32Addr = TcpIp_GetLocalIpAddr(localAddrId);
  memcpy(ipAddrPtr->Addr, &u32Addr, 4);
  return E_OK;
#endif
}

Std_ReturnType TcpIp_GetLocalAddr(TcpIp_SocketIdType socketId, TcpIp_SockAddrType *addr) {
  Std_ReturnType ret = E_NOT_OK;
  int r;
  struct sockaddr_in name;
  socklen_t namelen = sizeof(name);

  r = getsockname(socketId, (struct sockaddr *)&name, &namelen);
  if (0 == r) {
    addr->Port = htons(name.sin_port);
    memcpy(addr->Addr, &name.sin_addr, 4);
    ret = E_OK;

    ASLOG(TCPIP, ("[%d] sockname %d.%d.%d.%d:%d\n", socketId, addr->Addr[0], addr->Addr[1],
                  addr->Addr[2], addr->Addr[3], addr->Port));
  } else {
    ASLOG(TCPIPE, ("[%d] get sockname failed: %d\n", socketId, r));
  }

  return ret;
}

uint16_t TcpIp_Tell(TcpIp_SocketIdType socketId) {
#if defined(_WIN32) && !defined(USE_LWIP)
  u_long Length = 0;
  ioctlsocket(socketId, FIONREAD, &Length);
#else
  int Length = 0;
  ioctl(socketId, FIONREAD, &Length);
#endif

  if (Length > TCPIP_MAX_DATA_SIZE) {
    Length = TCPIP_MAX_DATA_SIZE;
  }

  if (Length > 0) {
    ASLOG(TCPIP, ("[%d] tell %u\n", socketId, (uint16_t)Length));
  }

  return (uint16_t)Length;
}

boolean TcpIp_IsLinkedUp(void) {
  boolean bLinkedUp = TRUE;

#if defined(USE_LWIP)
  if (NULL == netif_default) {
    bLinkedUp = FALSE;
  } else {
    if (0 == (netif_default->flags & NETIF_FLAG_LINK_UP)) {
      bLinkedUp = FALSE;
    }
  }
#endif

  return bLinkedUp;
}

void TcpIp_GetVersionInfo(Std_VersionInfoType *versionInfo) {
  DET_VALIDATE(NULL != versionInfo, 0x02, TCPIP_E_PARAM_POINTER, return);

  versionInfo->VendorId = STD_VENDOR_ID_AS;
  versionInfo->ModuleId = MODULE_ID_TCPIP;
  versionInfo->SwMajorVersion = 4;
  versionInfo->SwMinorVersion = 0;
  versionInfo->SwPatchVersion = 0;
}

/* Compatibility entry points for the shared EthIf: EthIf always calls
 * TcpIpV2_RxIndication/TcpIpV2_TxConfirmation. The legacy lwIP/socket TcpIp
 * does not consume raw Ethernet frames from EthIf, so these callbacks are
 * intentional no-ops. Declared weak so that the real TcpIpV2 definitions win
 * whenever both stacks are linked into the same image. */
#if defined(__GNUC__) || defined(__clang__)
#define TCPIP_LEGACY_WEAK __attribute__((weak))
#else
#define TCPIP_LEGACY_WEAK
#endif

TCPIP_LEGACY_WEAK void TcpIpV2_RxIndication(uint8_t CtrlIdx, Eth_FrameType FrameType,
                                            boolean IsBroadcast, const uint8_t *PhysAddrPtr,
                                            const uint8_t *DataPtr, uint16_t LenByte) {
  (void)CtrlIdx;
  (void)FrameType;
  (void)IsBroadcast;
  (void)PhysAddrPtr;
  (void)DataPtr;
  (void)LenByte;
}

TCPIP_LEGACY_WEAK void TcpIpV2_TxConfirmation(uint8_t CtrlIdx, Eth_BufIdxType BufIdx,
                                              Std_ReturnType Result) {
  (void)CtrlIdx;
  (void)BufIdx;
  (void)Result;
}
