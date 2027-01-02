---
layout: post
title: TLS 概览
category: AUTOSAR
comments: true
---

# TLS 概览

**TLS** 模块为基于套接字的车载协议（DoIP、SOME/IP-SD）增加 TLS 1.x 加密能力。它是 [mbedTLS](https://www.trustedfirmware.org/projects/mbed-tls/) 库之上的一层薄适配层：mbedTLS 实现 TLS 协议与密码学，AS 的 TLS 模块则把 mbedTLS 的BIO（传输）回调对接到 [SoAd](SoAd.md)，并把解密后的应用数据流交给上层协议（DoIP/Sd）。

当前实现仅作为 **TLS 服务器**（`MBEDTLS_SSL_IS_SERVER`）：ECU 接受外部测试仪或客户端发起的安全 TCP 连接。

## 1. 在通信栈中的位置

TLS 透明地位于上层协议与套接字适配层之间：

```mermaid
flowchart TB
    USER["用户应用"]
    UPPER["上层协议<br/>(DoIP)"]
    TLS["TLS（本模块）<br/>mbedTLS：握手 / 记录 / 加解密"]
    SOAD["SoAd V1/V2"]
    TCPIP["TcpIp / lwIP"]
    ETH["以太网驱动"]

    USER -->|"UDS 请求/响应"| UPPER
    UPPER -->|"TLS_IfTransmit（NULL = 启动 TP 拉取）"| TLS
    TLS -->|"TpCopyTxData（明文分块）"| UPPER
    TLS -->|"SoAd_IfTransmit（密文分块，单在途）"| SOAD
    SOAD -->|"TLS_SoAdIfTxConfirmation（TCP ACK）"| TLS
    SOAD --> TCPIP --> ETH
    ETH --> TCPIP --> SOAD
    SOAD -->|"TLS_SoAdIfRxIndication（密文）+ SoConModeChg"| TLS
    TLS -->|"TpStartOfReception / TpCopyRxData（明文）"| UPPER
    UPPER --> USER
```

TLS 与上层（DoIP）之间采用标准 AUTOSAR TP 拉取模型（Rx `CopyRxData`、Tx `CopyTxData`）：
Rx 先暂存 `HeaderLen` 字节头并以 `SduLength=0` 交给上层解析，再按 `*bufferSizePtr` 逐块交付明文；
Tx 由 TLS 按 TLS 记录上限通过 `TpCopyTxData` 主动分块拉取明文。
TLS 与 SoAd 之间是 IF 密文环 + 单在途确认，收到 `TLS_SoAdIfTxConfirmation()` 后拉取下一块。
不启用 TLS 时，上层协议直接与 SoAd 通信。

源码文件：

- 公共 API：[TLS.h](../../infras/include/TLS.h)
- 实现：[TLS.c](../../infras/communication/TLS/TLS.c)
- 私有类型：[TLS_Priv.h](../../infras/communication/TLS/TLS_Priv.h)
- 代码生成器：[TLS.py](../../tools/generator/TLS.py)

## 2. 配置文件（TLS.json）

来自 [app/app/config/Net/TLS.json](../../app/app/config/Net/TLS.json) 的真实示例：

```json
{
  "Class": "TLS",
  "Servers": [
    {
      "Name": "DOIP_TCP",
      "ServerCerts": "Cert/TLS0_ServerCerts.pem",
      "CasCerts": "Cert/TLS0_CasCerts.pem",
      "ServerKey": "Cert/TLS0_ServerKey.pem",
      "MaxSize": 512,
      "Up": "DoIP",
      "SoConId": "DOIP_TCP_APT",
      "RxPduId": "DOIP_RX_PID_TCP",
      "Repeat": 3
    }
  ]
}
```

### 2.1 服务器参数

| 字段 | 类型 | 必需 | 默认值 | 说明 |
| --- | --- | --- | --- | --- |
| `Name` | string | 是 | - | 服务器逻辑名，用于生成宏 `TLS_SERVER_<name>` |
| `Up` | string | 是 | - | 上层协议模块：`DoIP`、`SD` 或 `SOMEIP`，决定生成的上层 TP 回调表 |
| `SoConId` | string | 是 | - | 绑定的 SoAd 套接字，生成器展开为 `SOAD_SOCKID_<SoConId>` 和 `SOAD_TX_PID_<SoConId>` |
| `RxPduId` | string | 是 | - | 上层（DoIP）接收 PDU 标识，按原文展开（例如 `DOIP_RX_PID_TCP0`），写入 `UpperRxPduId`；SoAd 侧另用 `TLS_RX_PID_<Name>`，上层发送侧用 `TLS_TX_PID_<Name>` 写入 `UpperTxPduId` |
| `ServerCerts` | string | 是 | - | 服务器证书链 PEM 文件 |
| `CasCerts` | string | 是 | - | 所有受信 CA 证书拼接而成的 PEM 文件 |
| `ServerKey` | string | 是 | - | 服务器私钥 PEM 文件 |
| `Repeat` | integer | 否 | 1 | 为同一份配置创建多个服务器实例。生成的名称带数字后缀（`<name>0`、`<name>1`……），与重复的 SoAd 套接字对应 |
| `MaxSize` | integer | 否 | 512 | 写入生成配置的最大长度提示 |

### 2.2 顶层参数

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `Servers` | array | - | TLS 服务器列表 |
| `UsePostBuildConfig` | bool | `false` | 为 true 时生成 `#define TLS_USE_PB_CONFIG`，运行时使用传入 `TLS_Init()` 的配置指针 |

### 2.3 证书

PEM 路径相对于配置目录（即生成目录 `GEN/` 的上一级）解析。上例中的文件位于`app/app/config/Net/Cert/`：

- [TLS0_ServerCerts.pem](../../app/app/config/Net/Cert/TLS0_ServerCerts.pem)
- [TLS0_CasCerts.pem](../../app/app/config/Net/Cert/TLS0_CasCerts.pem)
- [TLS0_ServerKey.pem](../../app/app/config/Net/Cert/TLS0_ServerKey.pem)

生成器把每个 PEM 文件以 C 字符串常量形式嵌入 `TLS_Cfg.c`，目标机无需访问文件系统。使用 OpenSSL 创建根 CA、中间 CA 和服务器证书的流程见[如何创建 CA(x.509)](HowToCreateCA.md)。

## 3. 生成产物

生成器在 `GEN/` 目录下产出 `TLS_Cfg.h` 和 `TLS_Cfg.c`。

### 3.1 宏（TLS_Cfg.h）

对每个服务器（使用 `Repeat` 时对每个实例）生成：

```c
#define TLS_SERVER_DOIP_TCP0 0u
#define TLS_RX_PID_DOIP_TCP0 0u
#define TLS_TX_PID_DOIP_TCP0 0u
```

其他生成的宏：

| 宏 | 说明 |
| --- | --- |
| `TLS_RX_RING_SIZE` | 每个服务器的密文接收环形缓冲大小（默认 2048 字节），由 `TLS_SoAdIfRxIndication()` 写入、BIO `TLS_NetRecv()` 拉取 |
| `TLS_LOCAL_DATA_MAX_SIZE` | 每次 `mbedtls_ssl_read()` 解密的明文分块上限（默认 128 字节） |
| `TLS_RX_CHUNKS_PER_CYCLE` | 每个 `TLS_MainFunction()` 周期最多处理的明文分块数（默认 16） |
| `TLS_TX_CHUNK_SIZE` | 每次 `TpCopyTxData()` 拉取的明文上限（默认 480 字节，且受 `mbedtls_ssl_get_max_out_record_payload()` 限制） |
| `TLS_IF_TX_CHUNK_SIZE` | `TLS_NetSend()` 单次 `SoAd_IfTransmit()` 的密文上限（默认 512 字节，≤ `TCPIP_TCP_TX_BUFFER_SIZE`） |
| `TLS_CONVERT_MS_TO_MAIN_CYCLES(x)` | 借助应用提供的 `TLS_MAIN_FUNCTION_PERIOD`，把毫秒换算为 `TLS_MainFunction` 的调用次数 |
| `TLS_USE_PB_CONFIG` | 仅在 `UsePostBuildConfig` 为 true 时生成 |

### 3.2 配置结构体（TLS_Cfg.c）

对每种不同的上层协议生成一张标准 TP 上层接口表：

```c
static const TLS_UpperLayerType TLS_DoIP_IF = {
  DoIP_SoAdTpStartOfReception,
  DoIP_SoAdTpCopyRxData,
  DoIP_SoAdTpRxIndication,
  DoIP_SoAdTpCopyTxData,
  DoIP_SoAdTpTxConfirmation,
};
```

然后为每个服务器生成一个 `TLS_ServerConfigType` 条目（运行时上下文、名称、上层 TP 接口、模式变化回调、三段嵌入的 PEM 数据及其长度、SoConId、SoAd 侧 `TxPduId`/`RxPduId` 以及上层 DoIP 侧 `UpperRxPduId`、`UpperTxPduId`），其中 `UpperTxPduId` 取 `TLS_TX_PID_<Name>`，供 `TpCopyTxData`/`TpTxConfirmation` 使用；最后生成：

```c
const TLS_ConfigType TLS_Config = {
  TLS_ServerConfigs,
  TLS_TxPduIds,
  ARRAY_SIZE(TLS_ServerConfigs),
  ARRAY_SIZE(TLS_TxPduIds),
};
```

## 4. 运行时状态机

每个服务器拥有一个 `TLS_ServerContextType`，其中保存 mbedTLS 上下文（entropy、CTR-DRBG、SSL、SSL 配置、证书、私钥）和当前状态：

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> HANDSHAKE: SoConModeChg(ONLINE)\nTLS_ServerInit()
    HANDSHAKE --> READY: mbedtls_ssl_handshake() == 0
    HANDSHAKE --> DEAD: 握手致命错误
    READY --> DEAD: 读写致命错误
    DEAD --> IDLE: SoAd_CloseSoCon + TLS_ServerDeinit()
    READY --> HANDSHAKE: 出错后套接字重新上线
```

| 状态 | 取值 | 含义 |
| --- | --- | --- |
| `TLS_SERVER_IDLE` | 0 | 无连接，mbedTLS 上下文未初始化 |
| `TLS_SERVER_HANDSHAKE` | 1 | TCP 套接字已上线，TLS 握手进行中 |
| `TLS_SERVER_READY` | 2 | 握手完成，可传输应用数据 |
| `TLS_SERVER_RESPONSE` | 3 | 保留的响应状态 |
| `TLS_SERVER_DEAD` | 4 | 致命错误，正在关闭套接字 |

初始化（`TLS_ServerInit`）执行标准的 mbedTLS 服务器配置流程：

1. 复位该服务器的密文环形缓冲与 TP 接收状态（不接管 SoAd 套接字，V1/V2 统一走 IF RxIndication）；
2. 为随机数发生器播种（`mbedtls_ctr_drbg_seed`）；
3. 解析服务器证书、CA 证书和私钥；
4. 调用 `mbedtls_ssl_config_defaults(..., MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, ...)`；
5. 注册 RNG、调试回调、可选的会话缓存以及本机证书；
6. `mbedtls_ssl_setup()` 并安装 BIO 回调（`TLS_NetSend` / `TLS_NetRecv`）。

握手本身由 `TLS_MainFunction()` 协作式驱动：当还需要更多网络 I/O 时，mbedTLS 返回 `MBEDTLS_ERR_SSL_WANT_READ/WRITE`，主函数或 `TLS_SoAdIfTxConfirmation()` 在下一 ACK 继续重试。握手大 record（如 Certificate，超过 512 字节）由 `TLS_NetSend()` 按 `TLS_IF_TX_CHUNK_SIZE` 分片，保持单在途；成功后通过 `SoConModeChgNotification(SoConId, SOAD_SOCON_ONLINE)` 通知上层。

## 5. 数据流

### 5.1 发送（上层 -> TLS -> 套接字，ACK 驱动的 TP 拉取）

mbedTLS 的 BIO 只支持 `f_send` 推送，不支持主动 pull TX，因此由 TLS 状态机掌握拉取节奏，
保证每条 TLS 连接任意时刻只有 1 个在途 TCP TX：

1. DoIP 通过 `TLS_IfTransmit(TxPduId, NULL)`（`SduDataPtr == NULL`）启动 TP 拉取流；
   短控制响应仍可直接传调用方缓冲，走 `mbedtls_ssl_write()`；
2. `TLS_ServerPullTx()` 先以 `TpCopyTxData(SduLength=0)` 查询剩余长度，再按
   `min(available, TLS_TX_CHUNK_SIZE, mbedtls_ssl_get_max_out_record_payload())` 拉取一块明文；
3. 一次 `mbedtls_ssl_write()` 生成一条 TLS record，BIO `TLS_NetSend()` 把它按
   `TLS_IF_TX_CHUNK_SIZE` 分片交给一次 `SoAd_IfTransmit()`，随后置 `TxSending = TRUE`；
4. 等待 `TLS_SoAdIfTxConfirmation()`（TCP peer ACK 或 SoAd 失败确认）；收到 E_OK 后清
   `TxSending`，再拉下一块（`TLS_ServerMainFunction()` / `TLS_SoAdIfTxConfirmation()` 驱动）；
5. 若 `TLS_NetSend()` 返回 `MBEDTLS_ERR_SSL_WANT_WRITE`，mbedTLS 输出缓冲可能仍有残留密文，
   置 `TxFlushPending`，在下一 ACK 通过 `TLS_ServerFlushTx()` 续 flush，
   直到排空后才允许拉取新明文，避免字节流错位；
6. 剩余长度为 0 时调用 `TpTxConfirmation(E_OK)` 完成整条 DoIP TP PDU；致命错误或断链
   则 `TLS_ServerTxCancel()` / `TLS_ServerFail()` 向上层回 `E_NOT_OK`。

上述设计满足 `1 pull = 1 record/chunk = 1 in-flight TCP TX`，且全程无 `NetMem` 整帧缓冲。

### 5.2 接收（套接字 -> TLS -> 上层）

1. SoAd V1/V2 把原始密文分块通过 `TLS_SoAdIfRxIndication()` 推入该服务器的密文环形缓冲；缓冲溢出时视为 TLS 流不可恢复，关闭连接；
2. BIO 回调 `TLS_NetRecv()` 从环形缓冲按需拉取密文，空时返回 `MBEDTLS_ERR_SSL_WANT_READ`；
3. `TLS_MainFunction()` 调用 `mbedtls_ssl_read()` 解密，按 `TLS_LOCAL_DATA_MAX_SIZE` 分块；
4. 首个明文分块前调用一次 `<up>_SoAdTpStartOfReception(UpperRxPduId, NULL, 0, &available)`，随后每块调用 `<up>_SoAdTpCopyRxData(UpperRxPduId, ...)`，由上层 DoIP 完成短包缓存与 UDS 零拷贝转发 PduR；致命错误或连接关闭时调用 `<up>_SoAdTpRxIndication(UpperRxPduId, E_NOT_OK)`；
5. 不再按头部长度重组整帧，也不需要 `Net_MemAlloc()` 整帧接收缓冲。

发生致命 TLS 错误时，服务器关闭 SoAd 套接字、释放 mbedTLS 上下文，并以`SOAD_SOCON_OFFLINE` 通知上层。

## 6. 与 SoAd、DoIP 的集成

- 在 SoAd V1/V2 JSON 配置中，`"Up": "TLS"` 的套接字会生成 `SoAd_TLS_IF`，`IfRxIndication = TLS_SoAdIfRxIndication`、`IfTxConfirmation = TLS_SoAdIfTxConfirmation`、模式变化回调为 `TLS_SoConModeChg`，`HeaderLen = 0`；SoAd 侧 IF 发送确认使用连接的 `TxPduId`（`SOAD_TX_PID_<SoConId>`），与 `TLS_ServerConfigs[].TxPduId` 一致，TLS 握手与密文 ACK 驱动均依赖该匹配；
- DoIP 配置项 `EnableTLS` 用于标记走安全通道的 DoIP TCP 连接。DoIP 生成器随后用编译开关 `USE_TLS` 包住 TLS 发送路径，并按连接保存 `bEnableTLS` 标志；
- 运行时当 `bEnableTLS == TRUE` 时，DoIP 的响应通过 `TLS_IfTransmit()`发送，而不是直接调用 `SoAd_IfTransmit()`；
- 需在应用构建中定义预处理宏 `USE_TLS` 才会编译 DoIP 的 TLS 路径，同时确保链接 TLS 库。

## 7. 构建集成

TLS 的 [SConscript](../../infras/communication/TLS/SConscript) 只链接 `MbedTls`（接收环、明文/Tx 分块均为静态缓冲，不再依赖 `MemPool`/`NetMem`）。

应用侧要求：

- 默认 mbedTLS 配置不满足目标平台需求时，提供自定义配置（例如`config/mbedtls_config.h`，注册为 `MbedTls` 配置并设置`MBEDTLS_CONFIG_FILE`）；
- 周期性调度 `TLS_MainFunction()`，并定义 `TLS_MAIN_FUNCTION_PERIOD`（单位毫秒），生成的 `TLS_CONVERT_MS_TO_MAIN_CYCLES()` 宏依赖该宏；
- 启动时调用 `TLS_Init(&TLS_Config)`（示例应用中由生成的 EcuM 配置完成）。

### 7.1 手动验证 DoIP over TLS

端到端手动验证命令与步骤已记录在 [DoIP.md](DoIP.md)，本节只给出入口链接：

- [DoIP.md §3.3 TLS](DoIP.md#33-tls)：`EnableTLS` 与 `TLS.json`/证书配置、TLS 与 DoIP 之间的 TP 数据流；
- [DoIP.md §6.1 主机实验](DoIP.md#61-主机实验)：构建/启动 `NetApp.exe` 与 `DoIPSend.exe`（含 DoIP 激活线切换方式）；
- [DoIP.md §6.2 DoIPSend 命令行](DoIP.md#62-doipsend-命令行)：`-T <pem>` 加密连接用法（例如 `build/nt/GCC/DoIPSend/DoIPSend.exe -v 1001 -T app/app/config/Net/Cert/TLS0_CasCerts.pem`）；
- [DoIP.md §8 排错](DoIP.md#8-排错)：TLS 握手失败、激活线与网卡等常见问题。

Bootloader 同样支持 DoIP over TLS（`app/bootloader/config/Net/TLS.json` + `Network.json` 的 `EnableTLS`，V1/V2 通用），但默认明文 TCP；构建时设置 `DOIP_ENABLE_TLS=YES`（`1`/`YES`/`TRUE`/`ON`）即可由 `app/bootloader/SConscript` 统一打开 TLS（同时切换生成配置并链接 `TLS`/`MbedTls`），无需手动修改 `Network.json`，例如 `DOIP_ENABLE_TLS=YES scons --app=DoIPBL`。证书直接复用 NetApp 的 [app/app/config/Net/Cert](../../app/app/config/Net/Cert)（不另存副本）；诊断仪 [`Loader.exe`](../../tools/libraries/loader/utils/loader_cmd.cpp) 用 `-C <ca_pem>` 指定同一份 CA 证书即可走 TLS，例如：

```sh
build/nt/GCC/Loader/Loader.exe -d DOIP.224.244.224.245 -c FBL -S crc32 \
  -C app/app/config/Net/Cert/TLS0_CasCerts.pem \
  -f build/FlashDriverDummy.s19.sign -a build/AppDummy.s19.A.sign
```

## 8. 公共 API

声明于 [TLS.h](../../infras/include/TLS.h)：

| 函数 | 说明 |
| --- | --- |
| `TLS_Init(config)` | 初始化（清零）所有服务器上下文；定义了 `TLS_USE_PB_CONFIG` 时使用 post-build 指针 |
| `TLS_MainFunction()` | 为所有服务器驱动握手、明文接收与主动 Tx 拉取，需周期性调用 |
| `TLS_SoConModeChg(SoConId, Mode)` | SoAd 套接字模式变化入口，用于启动或拆除 TLS 会话 |
| `TLS_IfTransmit(TxPduId, PduInfoPtr)` | 上层发送接口；`SduDataPtr == NULL` 启动 TP 拉取流，否则按短控制响应直接加密发送 |
| `TLS_SoAdIfRxIndication(RxPduId, PduInfoPtr)` | SoAd IF 密文接收指示，写入服务器密文环 |
| `TLS_SoAdIfTxConfirmation(TxPduId, result)` | SoAd IF 密文发送确认（TCP ACK/失败），驱动握手续发或下一块明文拉取 |

## 9. 限制

- 仅支持服务器角色，不支持主动发起 TLS 客户端连接；
- 仅支持流传输（`MBEDTLS_SSL_TRANSPORT_STREAM`，TCP）；
- 加密记录受 `TCPIP_TCP_TX_BUFFER_SIZE` 限制，握手大 record 由 `TLS_NetSend()` 分片；
- 所有生成的发送 PDU 标识都映射到服务器上下文（`bServer = TRUE`）。
