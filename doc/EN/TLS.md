---
layout: post
title: TLS
category: AUTOSAR
comments: true
---

# TLS Overview

The **TLS** module adds TLS 1.x encryption to socket-based automotive protocols (DoIP, SOME/IP-SD). It is a thin adaptation layer on top of the [mbedTLS](https://www.trustedfirmware.org/projects/mbed-tls/) library. mbedTLS implements the TLS protocol and cryptography, while the AS TLS module connects its BIO (transport) callbacks to [SoAd](SoAd.md) and its decrypted application stream to the upper protocol layer (DoIP/Sd).

The current implementation acts as a **TLS server only** (`MBEDTLS_SSL_IS_SERVER`): the ECU accepts secured TCP connections from external testers or clients.

## 1. Position in the Communication Stack

TLS sits transparently between the upper protocol and the socket adapter:

```mermaid
flowchart TB
    USER["User Application"]
    UPPER["Upper Protocol<br/>(DoIP)"]
    TLS["TLS (this module)<br/>mbedTLS: handshake / record / encrypt"]
    SOAD["SoAd V1/V2"]
    TCPIP["TcpIp / lwIP"]
    ETH["Ethernet Driver"]

    USER -->|"UDS request/response"| UPPER
    UPPER -->|"TLS_IfTransmit (NULL = start TP pull)"| TLS
    TLS -->|"TpCopyTxData (plaintext chunk)"| UPPER
    TLS -->|"SoAd_IfTransmit (ciphertext chunk, 1 in flight)"| SOAD
    SOAD -->|"TLS_SoAdIfTxConfirmation (TCP ACK)"| TLS
    SOAD --> TCPIP --> ETH
    ETH --> TCPIP --> SOAD
    SOAD -->|"TLS_SoAdIfRxIndication (ciphertext) + SoConModeChg"| TLS
    TLS -->|"TpStartOfReception / TpCopyRxData (plaintext)"| UPPER
    UPPER --> USER
```

TLS and the upper layer (DoIP) use the standard AUTOSAR TP pull model (`CopyRxData` for Rx,
`CopyTxData` for Tx) with no `NetMem` full-frame allocation; TLS and SoAd use an IF ciphertext
ring plus single-in-flight confirmation. When TLS is not enabled, the upper protocol talks to SoAd directly.

Source files:

- Public API: [TLS.h](../../infras/include/TLS.h)
- Implementation: [TLS.c](../../infras/communication/TLS/TLS.c)
- Private types: [TLS_Priv.h](../../infras/communication/TLS/TLS_Priv.h)
- Code generator: [TLS.py](../../tools/generator/TLS.py)

## 2. Configuration File (TLS.json)

Real example from [app/app/config/Net/TLS.json](../../app/app/config/Net/TLS.json):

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

### 2.1 Server Parameters

| Field | Type | Required | Default | Description |
| --- | --- | --- | --- | --- |
| `Name` | string | yes | - | Logical server name, used to build the macro `TLS_SERVER_<name>` |
| `Up` | string | yes | - | Upper protocol module: `DoIP`, `SD` or `SOMEIP`; selects the generated upper TP callback table |
| `SoConId` | string | yes | - | SoAd socket this server is bound to. The generator expands it to `SOAD_SOCKID_<SoConId>` and `SOAD_TX_PID_<SoConId>` |
| `RxPduId` | string | yes | - | Upper-layer (DoIP) receive PDU id, expanded as written (e.g. `DOIP_RX_PID_TCP0`), stored as `UpperRxPduId`; the SoAd-facing id is `TLS_RX_PID_<Name>`, and the upper-layer transmit id `TLS_TX_PID_<Name>` is stored as `UpperTxPduId` |
| `ServerCerts` | string | yes | - | PEM file holding the server certificate chain |
| `CasCerts` | string | yes | - | PEM file holding all trusted CA certificates concatenated together |
| `ServerKey` | string | yes | - | PEM file holding the server private key |
| `Repeat` | integer | no | 1 | Creates several server contexts sharing one configuration. Generated names get a numeric suffix (`<name>0`, `<name>1`, ...) to match repeated SoAd sockets |
| `MaxSize` | integer | no | 512 | Maximum size hint kept in the generated configuration |

### 2.2 Top-Level Parameters

| Field | Type | Default | Description |
| --- | --- | --- | --- |
| `Servers` | array | - | TLS server list |
| `UsePostBuildConfig` | bool | `false` | When true, emits `#define TLS_USE_PB_CONFIG` so the configuration pointer passed to `TLS_Init()` is used at runtime |

### 2.3 Certificates

PEM paths are resolved relative to the configuration directory (the parent of the generated `GEN/` folder). In the example above the files live in `app/app/config/Net/Cert/`:

- [TLS0_ServerCerts.pem](../../app/app/config/Net/Cert/TLS0_ServerCerts.pem)
- [TLS0_CasCerts.pem](../../app/app/config/Net/Cert/TLS0_CasCerts.pem)
- [TLS0_ServerKey.pem](../../app/app/config/Net/Cert/TLS0_ServerKey.pem)

The generator embeds every PEM file as a C string constant in `TLS_Cfg.c`, so no file system access is needed on the target. See [How to create CA(x.509)](HowToCreateCA.md) for a workflow to create the root CA, intermediate CA and server certificates with OpenSSL.

## 3. Generated Output

The generator produces `TLS_Cfg.h` and `TLS_Cfg.c` in the `GEN/` directory.

### 3.1 Macros (TLS_Cfg.h)

For each server (and for each instance when `Repeat` is used):

```c
#define TLS_SERVER_DOIP_TCP0 0u
#define TLS_RX_PID_DOIP_TCP0 0u
#define TLS_TX_PID_DOIP_TCP0 0u
```

Other generated macros:

| Macro | Description |
| --- | --- |
| `TLS_RX_RING_SIZE` | Per-server ciphertext ring buffer size (default 2048 bytes), filled by `TLS_SoAdIfRxIndication()` and drained by the BIO `TLS_NetRecv()` |
| `TLS_LOCAL_DATA_MAX_SIZE` | Maximum plaintext chunk size per `mbedtls_ssl_read()` (default 128 bytes) |
| `TLS_RX_CHUNKS_PER_CYCLE` | Maximum plaintext chunks processed per `TLS_MainFunction()` cycle (default 16) |
| `TLS_TX_CHUNK_SIZE` | Maximum plaintext chunk pulled per `TpCopyTxData()` (default 480 bytes, also bounded by `mbedtls_ssl_get_max_out_record_payload()`) |
| `TLS_IF_TX_CHUNK_SIZE` | Maximum ciphertext chunk per `SoAd_IfTransmit()` in `TLS_NetSend()` (default 512 bytes, ≤ `TCPIP_TCP_TX_BUFFER_SIZE`) |
| `TLS_CONVERT_MS_TO_MAIN_CYCLES(x)` | Converts milliseconds to calls of `TLS_MainFunction`, using the application-provided `TLS_MAIN_FUNCTION_PERIOD` |
| `TLS_USE_PB_CONFIG` | Emitted only when `UsePostBuildConfig` is true |

### 3.2 Configuration Structures (TLS_Cfg.c)

For every distinct upper protocol, a standard TP upper-layer interface table is generated:

```c
static const TLS_UpperLayerType TLS_DoIP_IF = {
  DoIP_SoAdTpStartOfReception,
  DoIP_SoAdTpCopyRxData,
  DoIP_SoAdTpRxIndication,
  DoIP_SoAdTpCopyTxData,
  DoIP_SoAdTpTxConfirmation,
};
```

Then per server the generator builds one `TLS_ServerConfigType` entry (runtime context, name, upper-layer TP interface, mode-change callback, the three embedded PEM blobs plus their sizes, SoConId, SoAd `TxPduId`/`RxPduId`, and upper-layer `UpperRxPduId`/`UpperTxPduId`), where `UpperTxPduId` is `TLS_TX_PID_<Name>` used for `TpCopyTxData`/`TpTxConfirmation`; finally:

```c
const TLS_ConfigType TLS_Config = {
  TLS_ServerConfigs,
  TLS_TxPduIds,
  ARRAY_SIZE(TLS_ServerConfigs),
  ARRAY_SIZE(TLS_TxPduIds),
};
```

## 4. Runtime State Machine

Each server owns a `TLS_ServerContextType` holding the mbedTLS contexts (entropy, CTR-DRBG, SSL, SSL config, certificate, private key) and its state:

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> HANDSHAKE: SoConModeChg(ONLINE)\nTLS_ServerInit()
    HANDSHAKE --> READY: mbedtls_ssl_handshake() == 0
    HANDSHAKE --> DEAD: fatal handshake error
    READY --> DEAD: read/write fatal error
    DEAD --> IDLE: SoAd_CloseSoCon + TLS_ServerDeinit()
    READY --> HANDSHAKE: socket re-online after error
```

| State | Value | Meaning |
| --- | --- | --- |
| `TLS_SERVER_IDLE` | 0 | No connection; mbedTLS contexts are not initialized |
| `TLS_SERVER_HANDSHAKE` | 1 | TCP socket online, TLS handshake in progress |
| `TLS_SERVER_READY` | 2 | Handshake done, application data can flow |
| `TLS_SERVER_RESPONSE` | 3 | Reserved response state |
| `TLS_SERVER_DEAD` | 4 | Fatal error; the socket is being closed |

Initialization (`TLS_ServerInit`) performs the standard mbedTLS server setup:

1. Reset the server ciphertext ring buffer and TP receive state (no socket takeover: V1/V2 both use IF RxIndication);
2. Seed the random generator (`mbedtls_ctr_drbg_seed`);
3. Parse server certificates, CA certificates and the private key;
4. `mbedtls_ssl_config_defaults(..., MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, ...)`;
5. Register RNG, debug callback, optional session cache and the own certificate;
6. `mbedtls_ssl_setup()` and install the BIO callbacks (`TLS_NetSend` / `TLS_NetRecv`).

The handshake itself is driven cooperatively by `TLS_MainFunction()` and `TLS_SoAdIfTxConfirmation()`: mbedTLS returns `MBEDTLS_ERR_SSL_WANT_READ/WRITE` while more network I/O is needed and resumes on the next cycle or TCP ACK. Large handshake records (e.g. Certificate, > 512 bytes) are split by `TLS_NetSend()` into `TLS_IF_TX_CHUNK_SIZE` chunks so only one TCP TX is ever in flight. On success the upper layer is notified with `SoConModeChgNotification(SoConId, SOAD_SOCON_ONLINE)`.

## 5. Data Flow

### 5.1 Sending (Upper Layer -> TLS -> Socket, ACK-driven TP pull)

mbedTLS BIO only supports `f_send` push, not active TX pull; therefore the TLS state machine controls the pull cadence so that every TLS connection has at most one in-flight TCP TX:

1. DoIP starts the TP pull stream with `TLS_IfTransmit(TxPduId, NULL)` (`SduDataPtr == NULL`). Short control responses may still pass a caller-owned buffer directly to `mbedtls_ssl_write()`;
2. `TLS_ServerPullTx()` queries the remaining length with `TpCopyTxData(SduLength=0)`, then pulls `min(available, TLS_TX_CHUNK_SIZE, mbedtls_ssl_get_max_out_record_payload())` bytes of plaintext;
3. One `mbedtls_ssl_write()` produces one TLS record; BIO `TLS_NetSend()` sends it via one `SoAd_IfTransmit()` in `TLS_IF_TX_CHUNK_SIZE` chunks and sets `TxSending = TRUE`;
4. `TLS_SoAdIfTxConfirmation()` (TCP peer ACK or SoAd failure) clears `TxSending` on `E_OK` and pulls the next chunk (`TLS_ServerMainFunction()` / `TLS_SoAdIfTxConfirmation()`);
5. If `TLS_NetSend()` returns `MBEDTLS_ERR_SSL_WANT_WRITE`, mbedTLS may still hold unsent ciphertext in its output buffer; `TxFlushPending` is set and `TLS_ServerFlushTx()` flushes it on the next ACK via `mbedtls_ssl_write(&ssl, NULL, 0)` before any new plaintext is pulled, keeping the byte stream aligned;
6. When no data remains, `TpTxConfirmation(E_OK)` completes the DoIP TP PDU; fatal errors or disconnects cancel the pull via `TLS_ServerTxCancel()` / `TLS_ServerFail()` with `TpTxConfirmation(E_NOT_OK)`.

This gives strictly `1 pull = 1 record/chunk = 1 in-flight TCP TX`, with no `NetMem` full-frame buffer.

### 5.2 Receiving (Socket -> TLS -> Upper Layer)

1. SoAd V1/V2 pushes raw ciphertext chunks into the per-server ring buffer via `TLS_SoAdIfRxIndication()`. Ring overflow is fatal (the TLS record stream cannot be resynchronized) and closes the connection;
2. The BIO callback `TLS_NetRecv()` pulls ciphertext from the ring and returns `MBEDTLS_ERR_SSL_WANT_READ` when empty;
3. `TLS_MainFunction()` calls `mbedtls_ssl_read()` in chunks bounded by `TLS_LOCAL_DATA_MAX_SIZE`;
4. Before the first plaintext chunk, `<up>_SoAdTpStartOfReception(UpperRxPduId, NULL, 0, &available)` is called once, then each chunk goes through `<up>_SoAdTpCopyRxData(UpperRxPduId, ...)` so DoIP can handle short messages with its static buffer and stream UDS zero-copy to PduR; fatal errors or connection close trigger `<up>_SoAdTpRxIndication(UpperRxPduId, E_NOT_OK)`;
5. No header-length-based full-frame reassembly or `Net_MemAlloc()` receive buffer is needed.

On a fatal TLS error the server closes the SoAd socket, frees its mbedTLS contexts and notifies the upper layer with `SOAD_SOCON_OFFLINE`.

## 6. SoAd and DoIP Integration

- In the SoAd V1/V2 JSON configuration, a socket with `"Up": "TLS"` generates `SoAd_TLS_IF` with `IfRxIndication = TLS_SoAdIfRxIndication`, `IfTxConfirmation = TLS_SoAdIfTxConfirmation`, `SoConModeChg = TLS_SoConModeChg` and `HeaderLen = 0`;
- The DoIP configuration field `EnableTLS` marks DoIP TCP connections as secured. The DoIP generator then guards the TLS transmit path with the compile switch `USE_TLS` and stores the flag `bEnableTLS` per connection;
- At runtime, when `bEnableTLS == TRUE`, DoIP sends responses through `TLS_IfTransmit()` instead of calling `SoAd_IfTransmit()` directly;
- Define the `USE_TLS` preprocessor symbol in the application build to compile the DoIP TLS path, and make sure the TLS library is linked.

## 7. Build Integration

The TLS [SConscript](../../infras/communication/TLS/SConscript) only links `MbedTls` (the ciphertext ring and plaintext/TX chunks are static buffers; no `MemPool`/`NetMem` dependency remains).

Application requirements:

- Provide an mbedTLS configuration override when the default one does not fit the target (for example `config/mbedtls_config.h`, registered as the `MbedTls` configuration, with `MBEDTLS_CONFIG_FILE`);
- Schedule `TLS_MainFunction()` periodically and define `TLS_MAIN_FUNCTION_PERIOD` (in milliseconds), which the generated `TLS_CONVERT_MS_TO_MAIN_CYCLES()` macro depends on;
- Call `TLS_Init(&TLS_Config)` during startup (handled by the generated EcuM configuration in the demo application).

## 8. Public API

Declared in [TLS.h](../../infras/include/TLS.h):

| Function | Description |
| --- | --- |
| `TLS_Init(config)` | Initializes all server contexts (zeroed). Uses the post-build pointer when `TLS_USE_PB_CONFIG` is defined |
| `TLS_MainFunction()` | Drives handshakes, plaintext reception and active TX pulling for every server; call periodically |
| `TLS_SoConModeChg(SoConId, Mode)` | SoAd socket mode-change entry; starts or tears down the TLS session |
| `TLS_IfTransmit(TxPduId, PduInfoPtr)` | Upper-layer transmit; `SduDataPtr == NULL` starts a TP pull stream, otherwise encrypts the short caller-owned buffer directly |
| `TLS_SoAdIfRxIndication(RxPduId, PduInfoPtr)` | SoAd IF ciphertext receive indication; pushes into the server ring |
| `TLS_SoAdIfTxConfirmation(TxPduId, result)` | SoAd IF ciphertext confirmation (TCP ACK/failure); resumes handshake or pulls the next plaintext chunk |

## 9. Limitations

- Server role only; no TLS client initiation;
- Stream transport only (`MBEDTLS_SSL_TRANSPORT_STREAM`, TCP);
- TLS records are bounded by `TCPIP_TCP_TX_BUFFER_SIZE`; large handshake records are split by `TLS_NetSend()`;
- All generated transmit PDU ids map to server contexts (`bServer = TRUE`).
