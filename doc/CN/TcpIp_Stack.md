---
layout: post
title: AUTOSAR TcpIpV2 协议栈概览（SoAdV2 → TcpIpV2 → EthIf）
category: AUTOSAR
comments: true
---

# TcpIpV2 - 轻量级 AUTOSAR 车载以太网 TCP/IP 栈

> **一句话概括：** TcpIpV2 是面向低 RAM MCU 的 AUTOSAR CP R23-11 IPv4/UDP/TCP/ARP/ICMP 协议栈，位于 [SoAdV2](../../infras/communication/SoAdV2/SoAd.c) 之下、[EthIf](../../infras/communication/EthIf/EthIf.c) 之上：UDP 全程零拷贝且可多包并发，TCP 以每 Socket 私有重传缓冲与细粒度临界区换取确定性；它与既有 lwIP/TcpIp V1 共用 `Network.json` 配置源，通过 `--net=TCPIPV2` 切换。

| 项目 | 值 |
| --- | --- |
| 模块代码 | `infras/communication/TcpIpV2`（`TcpIpV2.c`、`TcpIpV2_Ipv4.c`、`TcpIpV2_UdpV4.c`、`TcpIpV2_TcpV4.c`、`TcpIpV2_Arp.c`、`TcpIpV2_Icmp.c`、`TcpIpV2_Priv.h`；对外 API 见 [`TcpIp.h`](../../infras/include/TcpIp.h)） |
| 配套层 | `infras/communication/SoAdV2`、`infras/communication/EthIf`、`infras/mcal/Eth`；临界区 [`SchM_TcpIp.h`](../../infras/include/SchM_TcpIp.h) 默认映射 `Std_Critical.h` 的 `EnterCritical()`/`ExitCritical()`，可定义 `USE_SCHM_EXCLUSIVE_AREA` 接入 OS mutex |
| 所处层次 | SoAd / SoAdV2 之下、EthIf / Eth 之上；与 V1 `TcpIp`/`SoAd`（主机 socket 或 `--net=LWIP`）并列可选 |
| 配置文件 | `Network.json`（V1/V2 唯一输入源）→ `tools/generator/{NetV2,SoAdV2,TcpIpV2,EthIf}.py` → `GEN/TCPIPV2/{SoAdV2,TcpIpV2,EthIf}` |
| 规范依据 | [AUTOSAR CP R23-11 Specification of TCP/IP Stack (SWS 617)](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TcpIp.pdf)、[Specification of Ethernet Interface (SWS 417)](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_EthernetInterface.pdf)、[Specification of Ethernet Driver (SWS 430)](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_EthernetDriver.pdf)；TCP 参考 [RFC 793](https://datatracker.ietf.org/doc/html/rfc793) |
| 构建开关 | `--net=TCPIPV2` / `USE_TCPIPV2` / `USE_SOADV2`；不指定时为 V1（`TcpIp` + `SoAd`） |
| 演示 | `scons --app=NetApp --os=OSAL --net=TCPIPV2 --gen`、`scons --app=DoIPBL --net=TCPIPV2`、`DOIP_ENABLE_TLS=YES scons --app=DoIPBL --net=TCPIPV2` |
| 测试 | `scons --app=gtest_SomeIp --net=TCPIPV2 --gen`、`scons --app=gtest_EthIf`、`scons --app=gtest_Eth` |

## 目录

0. [栈概览与模块组成](#0-栈概览与模块组成)
1. [架构块图](#1-架构块图)
2. [用例示意](#2-用例示意)
3. [接手与持续开发指南（Agent Handoff）](#3-接手与持续开发指南agent-handoff)
4. [配置入口](#4-配置入口)

## 0. 栈概览与模块组成

AS 的以太网栈提供两套实现：**V1** 由 [`TcpIp.c`](../../infras/communication/TcpIp/TcpIp.c)（封装主机 socket，或 `--net=LWIP` 时链接 lwIP）与 [`SoAd.c`](../../infras/communication/SoAd/SoAd.c) 组成；**V2** 是自研的 `TcpIpV2` + `SoAdV2` + `EthIf`，不依赖宿主操作系统网络栈，直接读写 Eth Tx/Rx Buffer，适合低 RAM MCU。两套实现共用 `Network.json`，构建时无条件生成两套配置，`--net=TCPIPV2` 选择 V2 库与编译宏。

[`TcpIp.h`](../../infras/include/TcpIp.h) 用 `TCPIP_API(name)` 统一声明对外 API：V2 展开为 `TcpIpV2_*`，V1 展开为 `TcpIp_*`；V1 的 BSD-like socket 辅助函数仅供 V1 使用，V2 不提供。DoIP、TLS、SOME/IP、SD 等上层能在 V1/V2 间复用，是因为 [SoAd](../../infras/communication/SoAd/SoAd.c) 与 [SoAdV2](../../infras/communication/SoAdV2/SoAd.c) 向上层提供一致的 SoAd / TP 接口与 `HeaderLen` 消息分帧契约，而不是因为 TcpIp V1/V2 的 API 相同。

| 源文件 | 职责 |
| --- | --- |
| [`TcpIpV2.c`](../../infras/communication/TcpIpV2/TcpIpV2.c) | 初始化与主函数、socket 表与 API 分发；[`SchM_TcpIp.h`](../../infras/include/SchM_TcpIp.h) 细粒度保护共享状态，上层回调在锁外 |
| [`TcpIpV2_Ipv4.c`](../../infras/communication/TcpIpV2/TcpIpV2_Ipv4.c) | IPv4 报文收发、首部校验与地址/路由判定 |
| [`TcpIpV2_UdpV4.c`](../../infras/communication/TcpIpV2/TcpIpV2_UdpV4.c) | UDP 零拷贝收发，多包并发在途 |
| [`TcpIpV2_TcpV4.c`](../../infras/communication/TcpIpV2/TcpIpV2_TcpV4.c) | TCP 字节流、序号/确认/窗口、重传与每 Socket 私有重传缓冲 |
| [`TcpIpV2_Arp.c`](../../infras/communication/TcpIpV2/TcpIpV2_Arp.c) / [`TcpIpV2_Icmp.c`](../../infras/communication/TcpIpV2/TcpIpV2_Icmp.c) | ARP 地址映射、ICMP Echo |
| [`SoAdV2/SoAd.c`](../../infras/communication/SoAdV2/SoAd.c) | PDU ↔ Socket 路由与确认；持 `HeaderLen` 并只暂存头部长度字节驱动 TCP 消息起止 |
| [`EthIf/EthIf.c`](../../infras/communication/EthIf/EthIf.c) / [`mcal/Eth/Eth.c`](../../infras/mcal/Eth/Eth.c) | 统一管理 Eth Tx/Rx Buffer 槽位、控制器模式与链路状态 |

TCP 消息边界统一由下层（SoAd V1 / SoAdV2 / TLS）按 `HeaderLen` 与标准 TP 契约判定；[DoIP](../../infras/communication/DoIP/DoIP.c)、[TLS](../../infras/communication/TLS/TLS.c)、[SOME/IP](../../infras/communication/SomeIp/SomeIp.c) 各自的缓冲策略见 §2，实现细节直接参见对应源码。

## 1. 架构块图

![TcpIp stack layered architecture](../images/TcpIpStack_layered_arch.svg)

分层职责：`SoAdV2` 负责 PDU ↔ Socket 适配，`TcpIpV2` 负责 IPv4/UDP/TCP/ARP/ICMP，`EthIf` 统一提供 Eth Tx/Rx Buffer，TLS 为可选层位于上层与 SoAd 之间。UDP 全程零拷贝且可多包并发；TCP 因重传缓冲与字节流分帧存在必要拷贝。TCP 消息起止由下层按 `HeaderLen` 判定，连接级 TP 事件各只一次，详见 §2 与源码链接。

## 2. 用例示意

### 2.1 DoIP Bootloader（UDP 发现 + TCP 诊断 / 刷写）

UDP 发现走 IF 直通，TCP 诊断/刷写走标准 SoAd TP 单在途；接收时 UDP 原地交付，TCP 由下层暂存头部后流式交付，DoIP 按 UDS 与非 UDS 分流。实现见 [`DoIP.c`](../../infras/communication/DoIP/DoIP.c) 与 [`SoAdV2/SoAd.c`](../../infras/communication/SoAdV2/SoAd.c)。

```mermaid
sequenceDiagram
  autonumber
  participant Tester as 诊断仪
  participant DoIP as DoIP
  participant SoAd as SoAdV2
  participant Tip as TcpIpV2
  participant Eth as EthIf / Eth

  rect rgb(235, 245, 255)
  Note over DoIP,Eth: TX · UDP 发现 IF 直通 / TCP 诊断刷写 TP 拉取
  DoIP->>SoAd: SoAd_IfTransmit()（UDP 发现）
  SoAd->>Tip: TcpIpV2_UdpTransmit()
  Tip->>Eth: EthIf_ProvideTxBuffer() → EthIf_Transmit()
  DoIP->>SoAd: SoAd_TpTransmit(txPduId, SduDataPtr=NULL, len)
  SoAd->>Tip: TcpIpV2_TcpTransmit()
  Tip->>SoAd: SoAd_CopyTxData(SocketId, BufPtr, &BufLengthPtr)
  SoAd->>DoIP: DoIP_SoAdTpCopyTxData(txPduId, &info, NULL, &available)
  DoIP-->>SoAd: BUFREQ_OK + 明文块（写入每 Socket 重传缓冲）
  Note over DoIP,Tip: 对端 ACK → SoAd_TxConfirmation() → DoIP_SoAdTpTxConfirmation()
  end

  rect rgb(235, 250, 240)
  Note over Tester,DoIP: RX · EthIf_RxIndication() → TcpIpV2_RxIndication() → SoAd_RxIndication()
  Tester->>Eth: 以太网帧
  Eth->>Tip: EthIf_RxIndication()（零拷贝）
  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>DoIP: UDP: DoIP_SoAdIfRxIndication()（整包原地交付）
  SoAd->>DoIP: TCP 头: DoIP_SoAdTpCopyRxData(id, {RxStage, SduLength=0}, &avail=HeaderLen)
  DoIP-->>SoAd: BUFREQ_OK，*avail = payloadLength
  loop 直至 *avail == 0
    SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &avail)
  end
  DoIP->>DoIP: 非 UDS 攒入每连接 DOIP_CACHE_SIZE；UDS 经 PduR_DoIPCopyRxData() 原地读取
  SoAd->>Tip: TcpIpV2_TcpReceived(SocketId, Length)
  end
```

### 2.2 SOME/IP / SD（UDP IF 直通）

UDP IF 无单在途门禁、无本地 payload 缓冲；并发在途由 Eth Tx Buffer 槽位数限流。实现见 [`SomeIp.c`](../../infras/communication/SomeIp/SomeIp.c) 与 [`TcpIpV2_UdpV4.c`](../../infras/communication/TcpIpV2/TcpIpV2_UdpV4.c)。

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
  SoAd-->>Tip: *BufLengthPtr（从 pduInfo 直接写入 Eth Tx Buffer）
  Tip->>Eth: EthIf_ProvideTxBuffer() → EthIf_Transmit()（槽位限流并发）
  end

  rect rgb(235, 250, 240)
  Note over App,Eth: RX · EthIf_RxIndication() → TcpIpV2_RxIndication() → SoAd_RxIndication()
  Eth->>Tip: EthIf_RxIndication()（零拷贝）
  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>App: SomeIp_RxIndication() / Sd_RxIndication()（整包原地交付）
  end
```

### 2.3 DoIP over TLS

Rx 边界由下层（启用 TLS 时为 [TLS](../../infras/communication/TLS/TLS.c)，否则为 [SoAdV2](../../infras/communication/SoAdV2/SoAd.c)）按 `HeaderLen` 掌握：先解析头得到消息长度，再流式交付明文载荷。Tx 由 TLS 状态机主动拉取明文、加密分片，按单在途确认逐块推进。

```mermaid
sequenceDiagram
  autonumber
  participant Tester as 诊断仪
  participant Tip as TcpIpV2
  participant TLS as TLS（下层）
  participant DoIP as DoIP（上层）

  Tester->>Tip: TCP 段（TLS 密文记录）
  Tip->>TLS: SoAd_RxIndication() → TLS_SoAdIfRxIndication(rxPduId, &pduInfo)
  TLS->>TLS: TLS_RxPush()（密文环）→ TLS_ServerRecv()（mbedtls_ssl_read 解密）→ TLS_ServerDeliverRx()
  Note over TLS,DoIP: 连接级一次（TLS_ServerSoConModeChg → READY）
  TLS->>DoIP: DoIP_SoAdTpStartOfReception(UpperRxPduId, NULL, 0u, &available)
  TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {RxHeader, SduLength=0}, &available=HeaderLen)
  DoIP-->>TLS: BUFREQ_OK，*available = payloadLength
  loop 直至 *available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &available)
    DoIP-->>TLS: BUFREQ_OK + 更新 *available
  end
  Note over TLS,DoIP: 连接关闭时 DoIP_SoAdTpRxIndication(id, E_NOT_OK) 仅一次
```

```mermaid
sequenceDiagram
  autonumber
  participant DoIP as DoIP
  participant TLS as TLS
  participant SoAd as SoAdV2
  participant Tip as TcpIpV2

  DoIP->>TLS: TLS_IfTransmit(TLS_TX_PID_DOIP_TCPx, &pduInfo)（SduDataPtr=NULL）
  TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, {NULL,0}, NULL, &available)
  DoIP-->>TLS: BUFREQ_OK + available
  loop 直至 available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, &info{cache}, NULL, &available)
    DoIP-->>TLS: 明文块
    TLS->>TLS: mbedtls_ssl_write() → 1 record；TLS_NetSend() 分片
    TLS->>SoAd: SoAd_IfTransmit(server->TxPduId, &PduInfo)
    SoAd->>Tip: TcpIpV2_TcpTransmit()（单在途 TCP TX）
    Tip-->>SoAd: SoAd_TxConfirmation()（peer ACK）
    SoAd-->>TLS: TLS_SoAdIfTxConfirmation(txPduId, E_OK) → 回到 PULL
  end
  TLS->>DoIP: DoIP_SoAdTpTxConfirmation(UpperTxPduId, E_OK)
```

### 2.4 DoIP over SoAdV2（无 TLS）：下层 `HeaderLen` 契约

这是 DoIP TCP 接收的基准契约（[AUTOSAR SWS_DiagnosticOverIP](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_DiagnosticOverIP.pdf)、[SWS_SocketAdaptor](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_SocketAdaptor.pdf)）：下层只暂存 `HeaderLen` 字节头，攒齐后交给 DoIP 解析出本条消息长度，再按该长度从当前 TCP 段原地流式交付载荷，直至剩余长度为零；`StartOfReception` / `RxIndication` 为连接级各一次，DoIP 与 PduR 之间的诊断消息起止由 DoIP 自身表达。实现见 [`SoAdV2/SoAd.c`](../../infras/communication/SoAdV2/SoAd.c) 与 [`DoIP.c`](../../infras/communication/DoIP/DoIP.c)。

#### 2.4.1 状态与不变量（SoAdV2 每连接）

- 只暂存头部长度字节，载荷全部从当前 TCP 段原地交付，不缓存整帧。
- 连接建立与关闭各触发一次上层 TP 事件；每条消息的起止由头部解析出的长度驱动。
- 头部可跨多个 TCP 段攒齐；段尾恰好停在头边界时立即解析，不等待下一段。
- 消费完整段后向上层 TCP 确认以释放接收窗口，失败则关闭连接。

#### 2.4.2 RX UML 序列（连接建立 → 逐消息接收 → 连接关闭）

**连接级事件（每条 TCP 连接仅一次，`SWS_DoIP_00207` / `SWS_DoIP_00200`）：**

```mermaid
sequenceDiagram
  autonumber
  participant Tip as TcpIpV2
  participant SoAd as SoAdV2
  participant DoIP as DoIP

  Tip->>SoAd: TcpConnected() / TcpAccepted()
  SoAd->>DoIP: DoIP_SoAdTpStartOfReception(id, NULL, TpSduLength=0, &avail)
  DoIP-->>SoAd: BUFREQ_OK，*avail = DOIP_HEADER_LENGTH(8)
  Note over SoAd,DoIP: 连接打开期间逐消息接收（见下图）
  Tip->>SoAd: 对端关闭 / RST / SoAd_CloseSoCon()
  SoAd->>DoIP: DoIP_SoAdTpRxIndication(id, result)
```

**逐消息接收（每个 TCP 段，`SWS_DoIP_00208` / `00259` / `SWS_SoAd_00568`）：**

```mermaid
sequenceDiagram
  autonumber
  participant Tester as 诊断仪
  participant Tip as TcpIpV2
  participant SoAd as SoAdV2
  participant DoIP as DoIP
  participant PduR as PduR

  Tester->>Tip: TCP 段
  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>SoAd: SoAd_DispatchRx() → SoAd_RxTcpFramed()
  loop 本段尚未消费完
    alt 头部未攒齐（可跨段）
      SoAd->>SoAd: 暂存 HeaderLen 字节到 RxStage
    else 头部已攒齐 → 新消息起点
      SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {RxStage, SduLength=0}, &avail=HeaderLen)
      DoIP-->>SoAd: BUFREQ_OK，*avail = payloadLength
    else 载荷流式交付
      SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &avail)
      opt 诊断消息 0x8001
        DoIP->>PduR: PduR_DoIPStartOfReception / PduR_DoIPCopyRxData / PduR_DoIPRxIndication
      end
      DoIP-->>SoAd: BUFREQ_OK + 更新 *avail（0 = 消息结束）
    end
  end
  SoAd->>Tip: TcpIpV2_TcpReceived(SocketId, Length)
```

#### 2.4.3 SoAdV2 接收逻辑

完整实现见 [`SoAd_RxTcpFramed()`](../../infras/communication/SoAdV2/SoAd.c)。每个 TCP 段按「暂存消息头 → 由上层解析头并给出消息长度 → 从当前段原地流式交付载荷」的顺序处理，直到本段消费完毕：只暂存头部长度字节，不缓存整帧；失败则关闭连接，成功则确认整段以释放接收窗口。

```mermaid
sequenceDiagram
  autonumber
  participant Tip as TcpIpV2
  participant SoAd as SoAdV2 (SoAd_RxTcpFramed)
  participant DoIP as DoIP (TpCopyRxData)

  Tip->>SoAd: SoAd_RxIndication(SocketId, RemoteAddrPtr, BufPtr, Length)
  SoAd->>SoAd: 校验 TpCopyRxData / RxTpActive / HeaderLen
  loop 本段未消费完
    alt 头部未攒齐（RxExpected == 0）
      SoAd->>SoAd: memcpy 到 RxStage（可跨段）
    else 头已攒齐 → 新消息起点（含 offset == Length）
      SoAd->>DoIP: TpCopyRxData(id, {RxStage, SduLength=0}, &avail=HeaderLen)
      DoIP-->>SoAd: BUFREQ_OK，*avail = payloadLength
    else 载荷流式交付
      SoAd->>DoIP: TpCopyRxData(id, {&BufPtr[offset], chunk}, &avail)
      DoIP-->>SoAd: BUFREQ_OK + 更新 *avail（0 = 消息结束）
    end
  end
  alt 任一步失败
    SoAd->>SoAd: DET_REPORT_RUNTIME_ERROR() + SoAd_ResetTcpFrame()
    SoAd->>SoAd: SoAd_CloseSoCon(soConId, TRUE) → SoAd_EndTpRx() 发一次 TpRxIndication
  else 正常
    SoAd->>Tip: TcpIpV2_TcpReceived(SocketId, Length)
  end
```

DoIP 侧在头部即分流 UDS 与非 UDS：非 UDS 控制消息用每连接静态小缓冲攒齐并应答，UDS 载荷原地送往 PduR，错误响应按需回显少量诊断字节。细节见 [`DoIP.c`](../../infras/communication/DoIP/DoIP.c)。

发送方向由 SoAdV2 按 TP 单在途拉取 DoIP 数据，写入每 Socket 重传缓冲，待对端确认后再拉下一块。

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
  SoAd-->>Tip: *BufLengthPtr = headerLen + payloadLen（写入重传缓冲）
  loop 单在途，直至 available == 0
    Tip-->>SoAd: SoAd_TxConfirmation(SocketId, Length)（peer ACK）
    SoAd->>DoIP: DoIP_SoAdTpCopyTxData(txPduId, {NULL,0}, NULL, &available)
    DoIP-->>SoAd: BUFREQ_OK + 剩余 available
    opt available > 0
      SoAd->>Tip: TcpIpV2_TcpTransmit() → SoAd_CopyTxData() 拉下一块
    end
  end
  SoAd->>DoIP: DoIP_SoAdTpTxConfirmation(txPduId, E_OK) → PduR_DoIPTxConfirmation()
```

### 2.5 DoIP over SoAd V1（无 TLS）

V1 按协议可配置的 NetMem 小块逐段接收并即时释放，不做整帧重组；`HeaderLen` 仍由下层 SoAd V1 持有，消息起止与 §2.4 同构。实现见 [`SoAd/SoAd.c`](../../infras/communication/SoAd/SoAd.c) 与 [`TcpIp.c`](../../infras/communication/TcpIp/TcpIp.c)。

```mermaid
sequenceDiagram
  autonumber
  participant Tester as 诊断仪
  participant Tip as TcpIp V1
  participant SoAd as SoAd V1
  participant DoIP as DoIP / PduR

  Tester->>Tip: TCP 段（明文）
  SoAd->>SoAd: SoAd_SocketReadyMain() → SoAd_SocketRecvStart()
  SoAd->>Tip: TcpIp_Tell() / TcpIp_Recv() 读入 HeaderLen 字节头（栈上 header[]）
  SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {header, SduLength=0}, &available=HeaderLen)
  DoIP-->>SoAd: BUFREQ_OK，*available = payloadLength
  loop SoAd_SocketRecvLeft()，直至 available == 0
    SoAd->>SoAd: Net_MemAlloc(TCP chunk，例如 512u)
    SoAd->>Tip: TcpIp_Recv(Sock, data, &rxLen)
    SoAd->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, rxLen}, &available)
    DoIP-->>SoAd: BUFREQ_OK + 更新 *available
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
  DoIP-->>SoAd: 明文块
  SoAd->>Tip: TcpIp_Send(Sock, info.SduDataPtr, info.SduLength)
  SoAd->>SoAd: Net_MemFree(data)
  loop SoAd_SocketReadyMain() 检测发送完成
    SoAd->>SoAd: SoAd_TpPullTx() 拉下一块
  end
  SoAd->>DoIP: SoAd_TpConfirm() → DoIP_SoAdTpTxConfirmation(txPduId, E_OK)
```

### 2.6 DoIP over SoAd V1 + TLS

启用 TLS 时，SoAd V1 只负责把密文小块读入并推送给 TLS；解密与 `HeaderLen` 消息起止判定落在 TLS，Tx 仍由 TLS 状态机主动拉取明文、加密分片后经 SoAd V1 单在途发送。实现见 [`TLS.c`](../../infras/communication/TLS/TLS.c) 与 [`SoAd/SoAd.c`](../../infras/communication/SoAd/SoAd.c)。

```mermaid
sequenceDiagram
  autonumber
  participant Tester as 诊断仪
  participant Tip as TcpIp V1
  participant SoAd as SoAd V1
  participant TLS as TLS（下层）
  participant DoIP as DoIP / PduR

  Tester->>Tip: TCP 段（TLS 密文）
  SoAd->>SoAd: SoAd_SocketRecvStart() / SoAd_SocketRecvLeft()
  SoAd->>SoAd: Net_MemAlloc(TCP chunk) → TcpIp_Recv() → Net_MemFree()
  SoAd->>TLS: TLS_SoAdIfRxIndication(rxPduId, &pduInfo)
  TLS->>TLS: TLS_RxPush() → TLS_ServerRecv()（mbedtls_ssl_read 解密）→ TLS_ServerDeliverRx()
  TLS->>DoIP: DoIP_SoAdTpStartOfReception(id, NULL, 0u, &available)（连接级一次）
  TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {RxHeader, SduLength=0}, &available=HeaderLen)
  DoIP-->>TLS: BUFREQ_OK，*available = payloadLength
  loop 直至 *available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyRxData(id, {data, chunk}, &available)
    DoIP-->>TLS: BUFREQ_OK + 更新 *available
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
  loop 直至 available == 0
    TLS->>DoIP: DoIP_SoAdTpCopyTxData(UpperTxPduId, &info{cache}, NULL, &available)
    DoIP-->>TLS: 明文块
    TLS->>TLS: mbedtls_ssl_write() → TLS_NetSend() 分片
    TLS->>SoAd: SoAd_IfTransmit(txPduId, &PduInfo)
    SoAd->>Tip: TcpIp_Send(Sock, data, &len)（SOAD_TX_ON_GOING 单在途）
    Tip-->>SoAd: SoAd_SocketReadyMain() 检测发送完成
    SoAd-->>TLS: TLS_SoAdIfTxConfirmation(txPduId, E_OK) → 回到 PULL
  end
  TLS->>DoIP: DoIP_SoAdTpTxConfirmation(UpperTxPduId, E_OK)
```

## 3. 接手与持续开发指南（Agent Handoff）

本节供后续接手的 AI / 开发者直接沿用：先取得 AUTOSAR 规范原文与编码风格指南，再按不可破坏的设计不变量推进与回归，避免重新推导历史取舍或把 V1 遗留实现误当成规范要求。

### 3.1 设计不变量（改动前先确认）

1. **低 RAM 优先**：UDP 全程零拷贝、多包并发；TCP 因每 Socket 私有重传缓冲与字节流分帧存在受控拷贝。
2. **UDP 与 TCP 的并发语义不同**：UDP IF 可多包在途、无单在途门禁与 TxConfirmation，并发上限由 Eth Tx Buffer 槽位数决定；TCP IF / TP 为单在途并保留确认链。
3. **报文机制分离**：AUTOSAR 8B PDU Header 由 SoAd 自行解析剥头；下层 `HeaderLen` 驱动的 TP 接收与直通 1:1 交付互不耦合，TCP Rx 分派顺序为「PDU Header → 下层 HeaderLen 标准 TP → 无分帧 TP → 直通」，UDP 走原子 IF / PDU Header（基准契约见 §2.4）。
4. **配置唯一来源**：`Network.json` 驱动无条件生成 V1/V2 两套配置；TLS V1/V2 统一走 IF 密文环 + TP 明文拉取，DoIP/SoAdV2/TLS 不使用 `NetMem`，SoAd V1 仅用 `NetMem` 分配可配置接收小块并即时释放；SOME/IP/SD TCP 暂留 NetMem 整帧路径。
5. **RAM 基线**：V2 QEMU 约 `text 139292 / data 84 / bss 30901`（约 30 KB），对比 V1 lwIP 约 `bss 58332` 节省约 47%；任何改动后需复核该基线。

### 3.2 编码风格（必须遵循）

所有新增/修改文件**必须**符合 [C/C++ 编码风格指南](CCodingStyle.md) 与 [Python 编码风格指南](PyCodingStyle.md)，
本页仅列出高风险项，不得以此替代原文：

- 排版以根目录 `.clang-format` 为唯一权威，改动文件执行 `clang-format -i`；段横幅用 `python tools/format.py -i <file>` 重写。
  **所有文本文件一律 LF**（Windows 设 `git config core.autocrlf input`）。
- 版权头、`ref:` 出处、命名、英文 `/* ... */` 注释、`@SWS_*` 标签、`ASLOG` 级别/格式按上述 C 指南；
  公开 API 返回 `Std_ReturnType`，共享状态以局部宏封装 `EnterCritical()` / `ExitCritical()`。
- 模块带 `SConscript`，生成代码放 `GEN/` 由 `tools/generator/<Module>.py` 产出、不手工提交；新增配置项同步改生成器与 `<Module>_Cfg`。
- 改动模块运行 `python tools/cppcheck/cppcheck.py`（`MISRA_C_2012`），新告警应修复而非压制。

### 3.3 开发推进方式（如何继续而非推倒重来）

1. **先向用户索取并阅读原始 AUTOSAR R23-11 SWS PDF**：仓库不含这些 PDF，涉及协议行为的改动必须逐条核对原文
   （SoAd / TcpIp / EthIf / DoIP / SOMEIP / SOMEIP-SD；如 `SWS_SoAd_00197/00198/00542/00554/00653/00667/00742`、
   `SWS_TcpIp_00131`），不凭记忆、二手摘要或本页转述下结论。
2. **统一 TP 接收模型**：V1/V2/TLS 统一由下层持 `HeaderLen` 并暂存头部字节，通过标准 TP 契约管理逐条消息起止，
   连接级 TP 事件各一次（§2.4）；新增协议按同一模型接入。
3. **小步、分层、单主题**：每次只改一个边界（配置生成 / SoAd 路由与确认 / TcpIpV2 缓冲 / EthIf 槽位），
   先核心 C/H/PY，再同步回归；一个提交只含一类改动，不混入文档、测试脚手架或临时脚本。
4. **先复现再修**：用最小单测或抓包/日志定位到具体模块边界，
   不靠加大静态缓冲绕过 TCP 流对齐与内存不足。
5. **本栈类型约定**：Socket 类型用 `TcpIp_SocketTypeType`，TX 长度全链统一 `PduLengthType`；
   其余实现约定一律以 [C/C++ 编码风格指南](CCodingStyle.md) 为准。
6. **配置与代码同步**：改生成器时同时确认 V1/V2 输出、落盘抽取 JSON 及 `--net=TCPIPV2` / `USE_TCPIPV2` / `USE_SOADV2` 开关一致。

### 3.4 关键入口

- 实现：`infras/communication/{SoAd,SoAdV2,DoIP,TcpIpV2,SomeIp,EthIf}/`、`infras/mcal/Eth/`
- 生成：`tools/generator/{Net.py,NetV2.py,SoAd.py,SoAdV2.py,TcpIpV2.py,EthIf.py}` → `GEN/TCPIPV2/{SoAdV2,TcpIpV2,EthIf}`
- 配置：`app/bootloader/config/Net/Network.json`
- 测试：`test/unit_test/communication/{SomeIP,EthIf,TcpIpV2}/`、`test/unit_test/mcal/Eth/`

### 3.5 回归清单

构建、运行与重新部署（含镜像签名与烧写）的步骤以专项文档为准，本页不重复命令：

- 环境与构建：[开发环境搭建指南](build-env-setup.md)——工具链、构建终端、验证构建、诊断仿真测试。
- QEMU 构建与重新部署：[在 QEMU versatilepb 上通过 TCP/IP 验证 Bootloader](BL-DoIP-QEMU.md)——§4 构建、§5 运行、§6 DoIP 烧写、§8 TcpIpV2 构建与烧写。
- 主机模拟器构建与重新部署：[主机模拟器上的 BL over DoIP 示例](BL-DoIP.md)——§4 构建、§5 运行、§6 DoIP 烧写。
- Windows 仿真、签名与内存布局：[AUTOSAR Bootloader（BL）模块配置说明](BL.md)——§5 签名格式、§6 Windows 仿真测试。

按上述文档执行后核对：

- V1/V2 双版本 DoIPBL 与 NetApp 编译通过；单测 `gtest_SomeIp`（30/30）、`gtest_TcpIpV2`（12/12）、`gtest_EthIf`（11/11）、`gtest_Eth`（11/11）。
- 系统级：QEMU 烧写与 Windows 回归（含 DoIP 否定响应计数与 SOME/IP-SD）；
  环境/沙箱导致的链接中断需与代码失败区分，勿误判。
- RAM 基线复核（见 3.1）；仅在用户明确指示时才 commit，提交只含核心 C/H/PY/SConscript，文档与 test 代码先留工作区由用户决定。

## 4. 配置入口

`app/bootloader/config/Net/Network.json` → `tools/generator/NetV2.py` → `GEN/TCPIPV2/{SoAdV2,TcpIpV2,EthIf}`；
`--net=TCPIPV2` 选择 V2 库与 `USE_TCPIPV2` / `USE_SOADV2` 编译开关。
