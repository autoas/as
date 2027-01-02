---
layout: post
title: AUTOSAR TcpIpV2 Stack Overview (SoAdV2 → TcpIpV2 → EthIf)
category: AUTOSAR
comments: true
---

# TcpIpV2 - Lightweight AUTOSAR Automotive Ethernet TCP/IP Stack

> **In one sentence**: TcpIpV2 is an AUTOSAR CP R23-11 IPv4/UDP/TCP/ARP/ICMP stack for low-RAM MCUs, sitting below [SoAdV2](../../infras/communication/SoAdV2/SoAd.c) and above [EthIf](../../infras/communication/EthIf/EthIf.c): UDP is zero-copy end-to-end with multiple in-flight packets, while TCP trades a per-socket private retransmission buffer and fine-grained critical sections for determinism. It shares the same `Network.json` configuration source with the existing lwIP/TcpIp V1 stack and is selected with `--net=TCPIPV2`.

| Item | Value |
| --- | --- |
| Module code | `infras/communication/TcpIpV2` (`TcpIpV2.c`, `TcpIpV2_Ipv4.c`, `TcpIpV2_UdpV4.c`, `TcpIpV2_TcpV4.c`, `TcpIpV2_Arp.c`, `TcpIpV2_Icmp.c`, `TcpIpV2_Priv.h`; public API in [`TcpIp.h`](../../infras/include/TcpIp.h)) |
| Companion layers | `infras/communication/SoAdV2`, `infras/communication/EthIf`, `infras/mcal/Eth`; [`SchM_TcpIp.h`](../../infras/include/SchM_TcpIp.h) maps by default to `EnterCritical()`/`ExitCritical()` from `Std_Critical.h`, and `USE_SCHM_EXCLUSIVE_AREA` allows plugging in an OS mutex |
| Position | Below SoAd / SoAdV2, above EthIf / Eth; an alternative to the V1 `TcpIp`/`SoAd` (host socket or `--net=LWIP`) |
| Configuration | `Network.json` (single source for V1/V2) → `tools/generator/{NetV2,SoAdV2,TcpIpV2,EthIf}.py` → `GEN/TCPIPV2/{SoAdV2,TcpIpV2,EthIf}` |
| Standards | AUTOSAR CP R23-11 [Specification of TCP/IP Stack (SWS 617)](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TcpIp.pdf), [Specification of Ethernet Interface (SWS 417)](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_EthernetInterface.pdf), [Specification of Ethernet Driver (SWS 430)](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_EthernetDriver.pdf); TCP follows [RFC 793](https://datatracker.ietf.org/doc/html/rfc793) |
| Build switch | `--net=TCPIPV2` / `USE_TCPIPV2` / `USE_SOADV2`; without it, V1 (`TcpIp` + `SoAd`) is used |
| Demos | `scons --app=NetApp --os=OSAL --net=TCPIPV2 --gen`, `scons --app=DoIPBL --net=TCPIPV2`, `DOIP_ENABLE_TLS=YES scons --app=DoIPBL --net=TCPIPV2` |
| Tests | `scons --app=gtest_SomeIp --net=TCPIPV2 --gen`, `scons --app=gtest_EthIf`, `scons --app=gtest_Eth` |

## Table of Contents

0. [Stack overview and module composition](#0-stack-overview-and-module-composition)
1. [Architecture block diagram](#1-architecture-block-diagram)
2. [Usage scenarios](#2-usage-scenarios)
3. [Handoff and ongoing development guide (Agent Handoff)](#3-handoff-and-ongoing-development-guide-agent-handoff)
4. [Configuration entry point](#4-configuration-entry-point)

## 0. Stack overview and module composition

The Ethernet stack provides two implementations: **V1** consists of [`TcpIp.c`](../../infras/communication/TcpIp/TcpIp.c) (wrapping host sockets, or linking lwIP with `--net=LWIP`) and [`SoAd.c`](../../infras/communication/SoAd/SoAd.c); **V2** is the in-house `TcpIpV2` + `SoAdV2` + `EthIf`, independent of the host OS network stack, reading and writing Eth Tx/Rx buffers directly for low-RAM MCUs. Both share `Network.json`; the build generates both configuration sets unconditionally, and `--net=TCPIPV2` selects the V2 libraries and compile macros.

[`TcpIp.h`](../../infras/include/TcpIp.h) declares the public API uniformly via `TCPIP_API(name)`: it expands to `TcpIpV2_*` for V2 and `TcpIp_*` for V1; the BSD-like socket helper functions are V1-only and are not provided by V2. Upper layers such as DoIP, TLS, SOME/IP and SD can be reused across V1/V2 because [SoAd](../../infras/communication/SoAd/SoAd.c) and [SoAdV2](../../infras/communication/SoAdV2/SoAd.c) present the same SoAd / TP interface and `HeaderLen` message-framing contract upwards — not because the V1/V2 TcpIp APIs are identical.

| Source file | Responsibility |
| --- | --- |
| [`TcpIpV2.c`](../../infras/communication/TcpIpV2/TcpIpV2.c) | Initialization, main function, socket table and API dispatch; [`SchM_TcpIp.h`](../../infras/include/SchM_TcpIp.h) protects shared state with fine-grained critical sections, upper-layer callbacks run outside the lock |
| [`TcpIpV2_Ipv4.c`](../../infras/communication/TcpIpV2/TcpIpV2_Ipv4.c) | IPv4 transmit/receive, header checks, address and route selection |
| [`TcpIpV2_UdpV4.c`](../../infras/communication/TcpIpV2/TcpIpV2_UdpV4.c) | Zero-copy UDP transmit/receive, multiple concurrent in-flight packets |
| [`TcpIpV2_TcpV4.c`](../../infras/communication/TcpIpV2/TcpIpV2_TcpV4.c) | TCP byte stream, sequence/ack/window handling, retransmission and per-socket private retransmission buffer |
| [`TcpIpV2_Arp.c`](../../infras/communication/TcpIpV2/TcpIpV2_Arp.c) / [`TcpIpV2_Icmp.c`](../../infras/communication/TcpIpV2/TcpIpV2_Icmp.c) | ARP address resolution, ICMP Echo |
| [`SoAdV2/SoAd.c`](../../infras/communication/SoAdV2/SoAd.c) | PDU ↔ Socket routing and confirmation; owns `HeaderLen` and buffers only the header-length bytes to drive TCP message boundaries |
| [`EthIf/EthIf.c`](../../infras/communication/EthIf/EthIf.c) / [`mcal/Eth/Eth.c`](../../infras/mcal/Eth/Eth.c) | Unified management of Eth Tx/Rx buffer slots, controller mode and link state |

TCP message boundaries are uniformly determined by the lower layer (SoAd V1 / SoAdV2 / TLS) using `HeaderLen` and the standard TP contract; the buffering strategies of [DoIP](../../infras/communication/DoIP/DoIP.c), [TLS](../../infras/communication/TLS/TLS.c) and [SOME/IP](../../infras/communication/SomeIp/SomeIp.c) are shown in §2, with implementation details in the corresponding source files.

## 1. Architecture block diagram

![TcpIp stack layered architecture](../images/TcpIpStack_layered_arch.svg)

Layer responsibilities: `SoAdV2` adapts PDU ↔ Socket, `TcpIpV2` implements IPv4/UDP/TCP/ARP/ICMP, `EthIf` provides a unified Eth Tx/Rx buffer interface, and TLS is an optional layer between the upper protocols and SoAd. UDP is zero-copy end-to-end with multiple in-flight packets; TCP requires controlled copying due to the retransmission buffer and byte-stream framing. TCP message boundaries are determined by the lower layer via `HeaderLen`, and connection-level TP events occur once each; see §2 and the source links.

## 2. Usage scenarios

### 2.1 DoIP Bootloader (UDP discovery + TCP diagnostics / flashing)

UDP discovery goes through IF pass-through, while TCP diagnostics/flashing use standard single-in-flight SoAd TP; on RX, UDP is delivered in place and TCP is delivered as a stream after the lower layer buffers the header, with DoIP splitting UDS and non-UDS traffic. See [`DoIP.c`](../../infras/communication/DoIP/DoIP.c) and [`SoAdV2/SoAd.c`](../../infras/communication/SoAdV2/SoAd.c).

```mermaid
sequenceDiagram
  autonumber
  participant Tester as Tester
  participant DoIP as DoIP
  participant SoAd as SoAdV2
  participant Tip as TcpIpV2
  participant Eth as EthIf / Eth

  rect rgb(235, 245, 255)
  Note over DoIP,Eth: TX · UDP discovery IF pass-through / TCP diagnostics TP pull
  DoIP->>SoAd: SoAd_IfTransmit() (UDP discovery)
  SoAd->>Tip: TcpIpV2_UdpTransmit()
  Tip->>Eth: EthIf_ProvideTxBuffer() → EthIf_Transmit()
  DoIP->>SoAd: SoAd_TpTransmit(txPduId, SduDataPtr=NULL, len)
  SoAd->>Tip: TcpIpV2_TcpTransmit()
  Tip->>SoAd: SoAd_CopyTxData(SocketId, BufPtr, &BufLengthPtr)
  SoAd->>DoIP: DoIP_SoAdTpCopyTxData(txPduId, &info, NULL, &available)
  DoIP-->>SoAd: BUFREQ_OK + plaintext chunk (written into per-socket retransmission buffer)
  Note over DoIP,Tip: peer ACK → SoAd_TxConfirmation() → DoIP_SoAdTpTxConfirmation()
  end

  rect rgb(235, 250, 240)
  Note over Tester,DoIP: RX · EthIf_RxIndication() → TcpIpV2_RxIndication() → SoAd_RxIndication()
  Tester->>Eth: Ethernet frame
  Eth->>Tip: EthIf_RxIndication() (zero-copy)
  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>DoIP: UDP: DoIP_SoAdIfRxIndication() (in-place whole-packet delivery)
  SoAd->>DoIP: TCP header: DoIP_SoAdTpCopyRxData(id, {RxStage, SduLength=0}, &avail=HeaderLen)
  DoIP-->>SoAd: BUFREQ_OK, *avail = payloadLength
  loop until *avail == 0
    SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &avail)
  end
  DoIP->>DoIP: non-UDS buffered per connection in DOIP_CACHE_SIZE; UDS read in place via PduR_DoIPCopyRxData()
  SoAd->>Tip: TcpIpV2_TcpReceived(SocketId, Length)
  end
```

### 2.2 SOME/IP / SD (UDP IF pass-through)

UDP IF has no single-in-flight gate and no local payload buffer; concurrency is limited by the number of Eth Tx buffer slots. See [`SomeIp.c`](../../infras/communication/SomeIp/SomeIp.c) and [`TcpIpV2_UdpV4.c`](../../infras/communication/TcpIpV2/TcpIpV2_UdpV4.c).

```mermaid
sequenceDiagram
  autonumber
  participant App as SOME/IP · SD
  participant SoAd as SoAdV2
  participant Tip as TcpIpV2
  participant Eth as EthIf / Eth

  rect rgb(235, 245, 255)
  Note over App,Eth: TX · SoAd_IfTransmit → TcpIpV2_UdpTransmit
  App->>SoAd: SoAd_IfTransmit(txPduId, &pduInfo)
  SoAd->>Tip: TcpIpV2_UdpTransmit(SocketId, NULL, &remoteAddr, len)
  Tip->>SoAd: SoAd_CopyTxData(SocketId, BufPtr, &BufLengthPtr)
  SoAd-->>Tip: *BufLengthPtr (written directly from pduInfo into the Eth Tx buffer)
  Tip->>Eth: EthIf_ProvideTxBuffer() → EthIf_Transmit() (concurrency limited by slots)
  end

  rect rgb(235, 250, 240)
  Note over App,Eth: RX · EthIf_RxIndication() → TcpIpV2_RxIndication() → SoAd_RxIndication()
  Eth->>Tip: EthIf_RxIndication() (zero-copy)
  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>App: SomeIp_RxIndication() / Sd_RxIndication() (in-place whole-packet delivery)
  end
```

### 2.3 DoIP over TLS

RX boundaries are owned by the lower layer — [TLS](../../infras/communication/TLS/TLS.c) when TLS is enabled, otherwise [SoAdV2](../../infras/communication/SoAdV2/SoAd.c): it parses the header to obtain the message length, then streams the plaintext payload. On TX, the TLS state machine actively pulls plaintext, encrypts and fragments it, and advances chunk by chunk with single-in-flight confirmation.

```mermaid
sequenceDiagram
  autonumber
  participant Tester as Tester
  participant Tip as TcpIpV2
  participant TLS as TLS (lower layer)
  participant DoIP as DoIP (upper layer)

  Tester->>Tip: TCP segment (TLS ciphertext record)
  Tip->>TLS: SoAd_RxIndication() → TLS_SoAdIfRxIndication(rxPduId, &pduInfo)
  TLS->>TLS: TLS_RxPush() (cipher ring) → TLS_ServerRecv() (mbedtls_ssl_read decrypt) → TLS_ServerDeliverRx()
  Note over TLS,DoIP: connection-level once (TLS_ServerSoConModeChg → READY)
  TLS->>DoIP: DoIP_SoAdTpStartOfReception(UpperRxPduId, NULL, 0u, &available)
  TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {RxHeader, SduLength=0}, &available=HeaderLen)
  DoIP-->>TLS: BUFREQ_OK, *available = payloadLength
  loop until *available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &available)
    DoIP-->>TLS: BUFREQ_OK + updated *available
  end
  Note over TLS,DoIP: DoIP_SoAdTpRxIndication(id, E_NOT_OK) once on connection close
```

```mermaid
sequenceDiagram
  autonumber
  participant DoIP as DoIP
  participant TLS as TLS
  participant SoAd as SoAdV2
  participant Tip as TcpIpV2

  DoIP->>TLS: TLS_IfTransmit(TLS_TX_PID_DOIP_TCPx, &pduInfo) (SduDataPtr=NULL)
  TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, {NULL,0}, NULL, &available)
  DoIP-->>TLS: BUFREQ_OK + available
  loop until available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, &info{cache}, NULL, &available)
    DoIP-->>TLS: plaintext chunk
    TLS->>TLS: mbedtls_ssl_write() → 1 record; TLS_NetSend() fragments
    TLS->>SoAd: SoAd_IfTransmit(server->TxPduId, &PduInfo)
    SoAd->>Tip: TcpIpV2_TcpTransmit() (single in-flight TCP TX)
    Tip-->>SoAd: SoAd_TxConfirmation() (peer ACK)
    SoAd-->>TLS: TLS_SoAdIfTxConfirmation(txPduId, E_OK) → back to PULL
  end
  TLS->>DoIP: DoIP_SoAdTpTxConfirmation(UpperTxPduId, E_OK)
```

### 2.4 DoIP over SoAdV2 (no TLS): lower-layer `HeaderLen` contract

This is the baseline contract for DoIP TCP reception ([AUTOSAR SWS_DiagnosticOverIP](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_DiagnosticOverIP.pdf), [SWS_SocketAdaptor](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_SocketAdaptor.pdf)): the lower layer buffers only `HeaderLen` header bytes, hands them to DoIP to parse the current message length, then streams the payload in place from the current TCP segment until the remaining length reaches zero; `StartOfReception` / `RxIndication` occur once per connection, and DoIP itself expresses diagnostic message boundaries towards PduR. See [`SoAdV2/SoAd.c`](../../infras/communication/SoAdV2/SoAd.c) and [`DoIP.c`](../../infras/communication/DoIP/DoIP.c).

#### 2.4.1 State and invariants (SoAdV2 per connection)

- Only header-length bytes are buffered; the payload is always delivered in place from the current TCP segment, with no whole-frame caching.
- Connection establishment and teardown each trigger one upper-layer TP event; per-message boundaries are driven by the length parsed from the header.
- The header may span multiple TCP segments; when a segment ends exactly at the header boundary, parsing happens immediately without waiting for the next segment.
- After consuming a complete segment, the stack confirms it upwards to release the RX window; failures close the connection.

#### 2.4.2 RX UML sequence (connection setup → per-message reception → connection close)

**Connection-level events (once per TCP connection, `SWS_DoIP_00207` / `SWS_DoIP_00200`):**

```mermaid
sequenceDiagram
  autonumber
  participant Tip as TcpIpV2
  participant SoAd as SoAdV2
  participant DoIP as DoIP

  Tip->>SoAd: TcpConnected() / TcpAccepted()
  SoAd->>DoIP: DoIP_SoAdTpStartOfReception(id, NULL, TpSduLength=0, &avail)
  DoIP-->>SoAd: BUFREQ_OK, *avail = DOIP_HEADER_LENGTH(8)
  Note over SoAd,DoIP: per-message reception while the connection is open (see below)
  Tip->>SoAd: peer close / RST / SoAd_CloseSoCon()
  SoAd->>DoIP: DoIP_SoAdTpRxIndication(id, result)
```

**Per-message reception (per TCP segment, `SWS_DoIP_00208` / `00259` / `SWS_SoAd_00568`):**

```mermaid
sequenceDiagram
  autonumber
  participant Tester as Tester
  participant Tip as TcpIpV2
  participant SoAd as SoAdV2
  participant DoIP as DoIP
  participant PduR as PduR

  Tester->>Tip: TCP segment
  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>SoAd: SoAd_DispatchRx() → SoAd_RxTcpFramed()
  loop while segment not fully consumed
    alt header not complete (may span segments)
      SoAd->>SoAd: buffer HeaderLen bytes into RxStage
    else header complete → new message start
      SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {RxStage, SduLength=0}, &avail=HeaderLen)
      DoIP-->>SoAd: BUFREQ_OK, *avail = payloadLength
    else streaming payload
      SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &avail)
      opt diagnostic message 0x8001
        DoIP->>PduR: PduR_DoIPStartOfReception / PduR_DoIPCopyRxData / PduR_DoIPRxIndication
      end
      DoIP-->>SoAd: BUFREQ_OK + updated *avail (0 = message end)
    end
  end
  SoAd->>Tip: TcpIpV2_TcpReceived(SocketId, Length)
```

#### 2.4.3 SoAdV2 reception logic

The full implementation is [`SoAd_RxTcpFramed()`](../../infras/communication/SoAdV2/SoAd.c). Each TCP segment is processed in the order "buffer message header → upper layer parses the header and returns the message length → stream the payload in place from the current segment" until the segment is consumed: only header-length bytes are buffered, never the whole frame; failures close the connection, success confirms the whole segment to release the RX window.

```mermaid
sequenceDiagram
  autonumber
  participant Tip as TcpIpV2
  participant SoAd as SoAdV2 (SoAd_RxTcpFramed)
  participant DoIP as DoIP (TpCopyRxData)

  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>SoAd: validate TpCopyRxData / RxTpActive / HeaderLen
  loop while segment not fully consumed
    alt header not complete (RxExpected == 0)
      SoAd->>SoAd: memcpy to RxStage (may span segments)
    else header complete → new message start (including offset == Length)
      SoAd->>DoIP: TpCopyRxData(id, {RxStage, SduLength=0}, &avail=HeaderLen)
      DoIP-->>SoAd: BUFREQ_OK, *avail = payloadLength
    else streaming payload
      SoAd->>DoIP: TpCopyRxData(id, {&BufPtr[offset], chunk}, &avail)
      DoIP-->>SoAd: BUFREQ_OK + updated *avail (0 = message end)
    end
  end
  alt any step fails
    SoAd->>SoAd: DET_REPORT_RUNTIME_ERROR() + SoAd_ResetTcpFrame()
    SoAd->>SoAd: SoAd_CloseSoCon(soConId, TRUE) → SoAd_EndTpRx() sends TpRxIndication once
  else normal
    SoAd->>Tip: TcpIpV2_TcpReceived(SocketId, Length)
  end
```

On the DoIP side, UDS and non-UDS traffic are split right at the header: non-UDS control messages are assembled in a small per-connection static buffer and answered locally, while UDS payloads go in place to PduR and error responses echo only a few diagnostic bytes as needed. See [`DoIP.c`](../../infras/communication/DoIP/DoIP.c).

On TX, SoAdV2 pulls DoIP data with single-in-flight TP, writes it into the per-socket retransmission buffer, and pulls the next chunk only after the peer acknowledges it.

```mermaid
sequenceDiagram
  autonumber
  participant DoIP as DoIP
  participant SoAd as SoAdV2
  participant Tip as TcpIpV2

  DoIP->>SoAd: SoAd_TpTransmit(txPduId, SduDataPtr=NULL, len)
  SoAd->>Tip: TcpIpV2_TcpTransmit(SocketId, NULL, availableLength, forceRetrieve=FALSE)
  Tip->>SoAd: SoAd_CopyTxData(SocketId, BufPtr, &BufLengthPtr)
  SoAd->>DoIP: DoIP_SoAdTpCopyTxData(txPduId, &info, NULL, &available)
  DoIP-->>SoAd: BUFREQ_OK + available
  SoAd-->>Tip: *BufLengthPtr = headerLen + payloadLen (written into retransmission buffer)
  loop single in-flight, until available == 0
    Tip-->>SoAd: SoAd_TxConfirmation(SocketId, Length) (peer ACK)
    SoAd->>DoIP: DoIP_SoAdTpCopyTxData(txPduId, {NULL,0}, NULL, &available)
    DoIP-->>SoAd: BUFREQ_OK + remaining available
    opt available > 0
      SoAd->>Tip: TcpIpV2_TcpTransmit() → SoAd_CopyTxData() pulls next chunk
    end
  end
  SoAd->>DoIP: DoIP_SoAdTpTxConfirmation(txPduId, E_OK) → PduR_DoIPTxConfirmation()
```

### 2.5 DoIP over SoAd V1 (no TLS)

V1 receives using protocol-configurable small NetMem chunks and frees them immediately, without whole-frame reassembly; `HeaderLen` is still owned by lower-layer SoAd V1, and message boundaries follow the same structure as §2.4. See [`SoAd/SoAd.c`](../../infras/communication/SoAd/SoAd.c) and [`TcpIp.c`](../../infras/communication/TcpIp/TcpIp.c).

```mermaid
sequenceDiagram
  autonumber
  participant Tester as Tester
  participant Tip as TcpIp V1
  participant SoAd as SoAd V1
  participant DoIP as DoIP / PduR

  Tester->>Tip: TCP segment (plaintext)
  SoAd->>SoAd: SoAd_SocketReadyMain() → SoAd_SocketRecvStart()
  SoAd->>Tip: TcpIp_Tell() / TcpIp_Recv() reads HeaderLen header bytes (stack header[])
  SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {header, SduLength=0}, &available=HeaderLen)
  DoIP-->>SoAd: BUFREQ_OK, *available = payloadLength
  loop SoAd_SocketRecvLeft(), until available == 0
    SoAd->>SoAd: Net_MemAlloc(TCP chunk, e.g. 512u)
    SoAd->>Tip: TcpIp_Recv(Sock, data, &rxLen)
    SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, rxLen}, &available)
    DoIP-->>SoAd: BUFREQ_OK + updated *available
    SoAd->>SoAd: Net_MemFree(data)
  end
```

```mermaid
sequenceDiagram
  autonumber
  participant DoIP as DoIP
  participant SoAd as SoAd V1
  participant Tip as TcpIp V1

  DoIP->>SoAd: SoAd_TpTransmit(txPduId, SduDataPtr=NULL, len)
  SoAd->>SoAd: SoAd_TpPullTx() → Net_MemAlloc(chunk)
  SoAd->>DoIP: DoIP_SoAdTpCopyTxData(txPduId, &info, NULL, &available)
  DoIP-->>SoAd: plaintext chunk
  SoAd->>Tip: TcpIp_Send(Sock, info.SduDataPtr, info.SduLength)
  SoAd->>SoAd: Net_MemFree(data)
  loop SoAd_SocketReadyMain() detects send completion
    SoAd->>SoAd: SoAd_TpPullTx() pulls next chunk
  end
  SoAd->>DoIP: SoAd_TpConfirm() → DoIP_SoAdTpTxConfirmation(txPduId, E_OK)
```

### 2.6 DoIP over SoAd V1 + TLS

With TLS enabled, SoAd V1 only reads ciphertext chunks and pushes them to TLS; decryption and `HeaderLen` message-boundary detection live in TLS, while TX is still driven by the TLS state machine pulling plaintext, encrypting and fragmenting over SoAd V1 single-in-flight transmission. See [`TLS.c`](../../infras/communication/TLS/TLS.c) and [`SoAd/SoAd.c`](../../infras/communication/SoAd/SoAd.c).

```mermaid
sequenceDiagram
  autonumber
  participant Tester as Tester
  participant Tip as TcpIp V1
  participant SoAd as SoAd V1
  participant TLS as TLS (lower layer)
  participant DoIP as DoIP / PduR

  Tester->>Tip: TCP segment (TLS ciphertext)
  SoAd->>SoAd: SoAd_SocketRecvStart() / SoAd_SocketRecvLeft()
  SoAd->>SoAd: Net_MemAlloc(TCP chunk) → TcpIp_Recv() → Net_MemFree()
  SoAd->>TLS: TLS_SoAdIfRxIndication(rxPduId, &pduInfo)
  TLS->>TLS: TLS_RxPush() → TLS_ServerRecv() (mbedtls_ssl_read decrypt) → TLS_ServerDeliverRx()
  TLS->>DoIP: DoIP_SoAdTpStartOfReception(id, NULL, 0u, &available) (once per connection)
  TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {RxHeader, SduLength=0}, &available=HeaderLen)
  DoIP-->>TLS: BUFREQ_OK, *available = payloadLength
  loop until *available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &available)
    DoIP-->>TLS: BUFREQ_OK + updated *available
  end
```

```mermaid
sequenceDiagram
  autonumber
  participant DoIP as DoIP
  participant TLS as TLS
  participant SoAd as SoAd V1
  participant Tip as TcpIp V1

  DoIP->>TLS: TLS_IfTransmit(TLS_TX_PID_DOIP_TCPx, &pduInfo)
  TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, {NULL,0}, NULL, &available)
  loop until available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, &info{cache}, NULL, &available)
    DoIP-->>TLS: plaintext chunk
    TLS->>TLS: mbedtls_ssl_write() → TLS_NetSend() fragments
    TLS->>SoAd: SoAd_IfTransmit(txPduId, &PduInfo)
    SoAd->>Tip: TcpIp_Send(Sock, data, &len) (SOAD_TX_ON_GOING single in-flight)
    Tip-->>SoAd: SoAd_SocketReadyMain() detects send completion
    SoAd-->>TLS: TLS_SoAdIfTxConfirmation(txPduId, E_OK) → back to PULL
  end
  TLS->>DoIP: DoIP_SoAdTpTxConfirmation(UpperTxPduId, E_OK)
```

## 3. Handoff and ongoing development guide (Agent Handoff)

This section is for the next AI / developer picking up the stack: obtain the original AUTOSAR specification PDFs and the coding style guides first, then advance and run regressions against the non-negotiable design invariants below, avoiding re-derivation of historical trade-offs or mistaking V1 implementation details for specification requirements.

### 3.1 Design invariants (confirm before changing)

1. **Low RAM first**: UDP is zero-copy end-to-end with multiple in-flight packets; TCP uses controlled copying due to the per-socket private retransmission buffer and byte-stream framing.
2. **UDP and TCP have different concurrency semantics**: UDP IF allows multiple in-flight packets with no single-in-flight gate and no TxConfirmation, with concurrency capped by the number of Eth Tx buffer slots; TCP IF / TP is single-in-flight and keeps the confirmation chain.
3. **Separate framing mechanisms**: the AUTOSAR 8-byte PDU header is parsed and stripped by SoAd itself; lower-layer `HeaderLen`-driven TP reception and 1:1 pass-through delivery are decoupled, with TCP RX dispatch order "PDU Header → lower-layer HeaderLen standard TP → unframed TP → pass-through", while UDP uses atomic IF / PDU Header (baseline contract in §2.4).
4. **Single configuration source**: `Network.json` drives unconditional generation of both V1/V2 configurations; TLS V1/V2 uniformly use an IF ciphertext ring + TP plaintext pull, DoIP / SoAdV2 / TLS do not use `NetMem`, SoAd V1 uses `NetMem` only for configurable small RX chunks freed immediately, and SOME/IP / SD TCP temporarily retains the whole-frame NetMem path.
5. **RAM baseline**: V2 on QEMU is roughly `text 139292 / data 84 / bss 30901` (~30 KB), about 47% less `bss` than V1 lwIP (~`bss 58332`); re-check this baseline after any change.

### 3.2 Coding style (mandatory)

All new/modified files **must** follow the [C/C++ Coding Style Guide](CCodingStyle.md) and the [Python Coding Style Guide](PyCodingStyle.md); this page only lists high-risk items and does not replace the originals:

- Root `.clang-format` is the sole authority for layout; run `clang-format -i` on touched files and `python tools/format.py -i <file>` to rewrite section banners.
  **All text files use LF only** (on Windows set `git config core.autocrlf input`).
- Copyright header, `ref:` citations, naming, English `/* ... */` comments, `@SWS_*` tags, `ASLOG` levels/format follow the C guide above;
  public APIs return `Std_ReturnType`, and shared state is encapsulated with local `EnterCritical()` / `ExitCritical()` macros.
- Modules carry a `SConscript`; generated code lives in `GEN/` produced by `tools/generator/<Module>.py` and is not hand-committed; keep generators and `<Module>_Cfg` in sync when adding configuration items.
- Run `python tools/cppcheck/cppcheck.py` (`MISRA_C_2012`) on touched modules; fix new warnings rather than suppressing them.

### 3.3 How to proceed (continue incrementally, do not start over)

1. **Ask the user for and read the original AUTOSAR R23-11 SWS PDFs first**: the repository does not contain these PDFs; protocol-behaviour changes must be checked clause by clause against the originals
   (SoAd / TcpIp / EthIf / DoIP / SOMEIP / SOMEIP-SD; e.g. `SWS_SoAd_00197/00198/00542/00554/00653/00667/00742`,
   `SWS_TcpIp_00131`), not from memory, second-hand summaries or this page's paraphrase.
2. **Unify the TP reception model**: V1/V2/TLS uniformly have the lower layer own `HeaderLen` and buffer the header bytes, managing per-message boundaries through the standard TP contract,
   with connection-level TP events once each (§2.4); integrate new protocols using the same model.
3. **Small, layered, single-topic changes**: change one boundary at a time (config generation / SoAd routing & confirmation / TcpIpV2 buffering / EthIf slots),
   core C/H/PY first, then sync and regress; one commit contains one class of change, without mixing docs, test scaffolding or temporary scripts.
4. **Reproduce before fixing**: use a minimal unit test or packet capture/logs to pinpoint the module boundary,
   rather than enlarging static buffers to work around TCP stream alignment or out-of-memory issues.
5. **Stack type conventions**: socket types use `TcpIp_SocketTypeType`, TX lengths use `PduLengthType` across the whole chain;
   all other implementation conventions follow the [C/C++ Coding Style Guide](CCodingStyle.md).
6. **Keep configuration and code in sync**: when changing generators, verify both V1/V2 outputs, on-disk extracted JSON, and the `--net=TCPIPV2` / `USE_TCPIPV2` / `USE_SOADV2` switches.

### 3.4 Key entry points

- Implementation: `infras/communication/{SoAd,SoAdV2,DoIP,TcpIpV2,SomeIp,EthIf}/`, `infras/mcal/Eth/`
- Generation: `tools/generator/{Net.py,NetV2.py,SoAd.py,SoAdV2.py,TcpIpV2.py,EthIf.py}` → `GEN/TCPIPV2/{SoAdV2,TcpIpV2,EthIf}`
- Configuration: `app/bootloader/config/Net/Network.json`
- Tests: `test/unit_test/communication/{SomeIP,EthIf,TcpIpV2}/`, `test/unit_test/mcal/Eth/`

### 3.5 Regression checklist

Build, run and redeploy steps (including image signing and flashing) are covered by the dedicated documents; commands are not repeated here:

- Environment and build: [Development environment setup](build-env-setup.md) — toolchain, build terminal, verification build, diagnostic simulation test.
- QEMU build and redeploy: [Bootloader verification over TCP/IP on QEMU versatilepb](BL-DoIP-QEMU.md) — §4 build, §5 run, §6 DoIP flashing, §8 TcpIpV2 build and flashing.
- Host simulator build and redeploy: [BL over DoIP demo on the host simulator](BL-DoIP.md) — §4 build, §5 run, §6 DoIP flashing.
- Windows simulation, signing and memory layout: [AUTOSAR Bootloader (BL) configuration](BL.md) — §5 signing format, §6 Windows simulation test.

After following those documents, check:

- Both V1/V2 `DoIPBL` and `NetApp` compile; unit tests `gtest_SomeIp` (30/30), `gtest_TcpIpV2` (12/12), `gtest_EthIf` (11/11), `gtest_Eth` (11/11).
- System level: QEMU flashing and Windows regression (including DoIP negative-response counting and SOME/IP-SD);
  distinguish environment/sandbox link interruptions from code failures.
- RAM baseline review (see 3.1); commit only when explicitly instructed by the user, with commits containing only core C/H/PY/SConscript files and docs/test code left in the working tree for the user to decide.

## 4. Configuration entry point

`app/bootloader/config/Net/Network.json` → `tools/generator/NetV2.py` → `GEN/TCPIPV2/{SoAdV2,TcpIpV2,EthIf}`;
`--net=TCPIPV2` selects the V2 libraries and the `USE_TCPIPV2` / `USE_SOADV2` compile switches.
