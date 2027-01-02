---
layout: post
title: AUTOSAR CanTSyn - 基于 CAN 的时间同步
category: AUTOSAR
comments: true
---

# CanTSyn - CAN 时间同步（AUTOSAR CP R23-11）

> **一句话概括：** CanTSyn 时间主节点在 CAN 上发布 SYNC/FUP 两帧时间元组，时间从节点
> 根据本地收发时刻校正自己的 StbM 全局时间。

| 项目 | 内容 |
| --- | --- |
| 模块 | `infras/communication/CanTSyn`（对外接口：`infras/include/CanTSyn.h`） |
| 所处层次 | CanIf 之上，连接 CanIf 与 StbM |
| 配置文件 | `app/app/config/CanTSyn/{master,slave}/CanTSyn.json` |
| 生成器 | `tools/generator/CanTSync.py` -> `GEN/CanTSyn_Cfg.c` / `GEN/CanTSyn_Cfg.h` |
| JSON 中的 Class | `CanTSyn`（模块名；生成器文件沿用历史拼写 `CanTSync.py`） |
| 标准 | AUTOSAR CP R23-11 [SWS_TimeSyncOverCAN](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_TimeSyncOverCAN.pdf) |
| 单元测试 | `test/unit_test/communication/CanTSyn/gtest_CanTSyn.cpp`，目标 `gtest_CanTSyn` |
| 演示 | `CanApp` 默认使用 **slave** JSON，运行在虚拟 CAN 总线上 |

**目录**

1. [模块用途](#1-模块用途)
2. [在协议栈中的位置](#2-在协议栈中的位置)
3. [配置说明](#3-配置说明)
4. [运行机制](#4-运行机制)
5. [公开 API](#5-公开-api)
6. [生成、编译与测试](#6-生成编译与测试)
7. [关键注意事项](#7-关键注意事项)
8. [问题排查](#8-问题排查)
9. [已知局限](#9-已知局限)

---

## 1. 模块用途

CanTSyn 负责在 CAN 总线上分发全局时基。主节点不只是发送一个“当前时间”，而是发送
一对报文，使从节点能够补偿主节点打时间戳与实际总线活动之间的时间差：

* **SYNC** 携带 `t0r`：请求发送时通过 `StbM_GetCurrentTime()` 取到的同步时间和虚拟本地时间。
* **FUP**（Follow-Up）携带 `t4r`：`t0r` 与实际发送时刻 `t1r` 之间的纳秒差值；
  `t1r` 由主节点在 `CanTSyn_TxConfirmation()` 中采样。
* 从节点在 SYNC 到达时（`CanTSyn_RxIndication()`）采样 `t2r`，在 FUP 路径中采样 `t3r`，
  按 `t0r + (t3r - t2r) + t4r` 计算全局时间，并调用 `StbM_BusSetGlobalTime()`。

实现遵循 R23-11 中有关帧格式、CRC8-H2F、序列号校验、去抖、立即同步和发送确认监控的
需求。代码中用 `/* @SWS_CanTSyn_xxxxx */` 标注对应需求。

它**不负责**：

* 不实现时基本身，时基由 StbM 管理；
* 不做 PDU 路由，CAN PDU 路由由 CanIf 管理；
* 不实现 Csm/TMAC 新鲜度保护；相关配置字段目前只是保留。

## 2. 在协议栈中的位置

```mermaid
flowchart LR
    subgraph TM["主节点 ECU"]
        STBM1[StbM 时基] --> CTM[CanTSyn 主节点]
        CTM --> CANIF1[CanIf]
    end

    CANIF1 --> BUS[CAN 总线：先 SYNC 后 FUP]
    BUS --> CANIF2[CanIf]

    subgraph TS["从节点 ECU"]
        CANIF2 --> CTS[CanTSyn 从节点]
        CTS --> STBM2[StbM 时基]
    end
```

每个全局时间域是一个角色（主或从），有独立上下文。CanIf 把网络索引作为
`rxPduId` / `txPduId` 传给 CanTSyn 回调，因此 **`Domains[]` 的顺序必须与 CanIf 中
`Up: "CanTSyn"` 的网络顺序一致**。参考应用只有一个网络和一个从域，所以两个 id 都是 `0`。

主节点调用 `CanIf_Transmit()` 使用的 PDU id 可按域配置：

* `"TxPdu": "CANTSYN_TX"` 生成 `CANIF_CANTSYN_TX`；
* `"TxPduId": "MY_SYMBOL"` 原样输出 `MY_SYMBOL`。

生成文件在定义 `USE_CANIF` 时会包含 `CanIf_Cfg.h`。由于 CanIf 被注册为库，构建系统会自动定义该宏。

## 3. 配置说明

### 3.1 最小示例

时间主节点（`app/app/config/CanTSyn/master/CanTSyn.json`）：

```json
{
  "Class": "CanTSyn",
  "MainFunctionPeriod": 10,
  "NumOfControllerIds": 1,
  "Domains": [
    {
      "Name": "GlobalTimeMaster0",
      "Role": "Master",
      "ControllerId": 0,
      "GlobalTimeDomainId": 0,
      "SynchronizedTimeBaseRef": 0,
      "GlobalTimeTxPeriod": 5000,
      "TxPdu": "CANTSYN_TX",
      "GlobalTimeTxCrcSecured": true,
      "ImmediateTimeSync": true
    }
  ]
}
```

时间从节点（`app/app/config/CanTSyn/slave/CanTSyn.json`）：

```json
{
  "Class": "CanTSyn",
  "Domains": [
    {
      "Name": "GlobalTimeSlave0",
      "Role": "Slave",
      "GlobalTimeDomainId": 0,
      "SynchronizedTimeBaseRef": 0,
      "RxCrcValidated": "Ignored"
    }
  ]
}
```

每个域都需要 `Role`（`Master` / `Slave`），并最好有唯一的 `Name`。若省略 `Name`，
生成器会按数组下标使用 `Master0`、`Slave1` 等。`Class` 必须是 `CanTSyn`，构建系统用
这个名字把生成源文件挂到 `CanTSyn` 库上。

### 3.2 顶层字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `Class` | 必填 | 必须是 `CanTSyn` |
| `Domains` / `GlobalTimeDomains` | 必填 | 非空的时间域数组 |
| `MainFunctionPeriod` | `10` | `CanTSyn_MainFunction()` 周期（ms）；JSON 中的时间均为 ms，由 `CANTSYN_CONVERT_MS_TO_MAIN_CYCLES()` 转成主函数周期数 |
| `NumOfControllerIds` | 最大主节点 `ControllerId` + 1 | 生成的控制器→域映射表长度，`CanTSyn_SetTransmissionMode()` 用它做范围校验 |

### 3.3 域通用字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `Name` | `Master<index>` / `Slave<index>` | 上下文、配置、Data ID 数组的 C 标识符前缀；必须唯一 |
| `Role` | 必填 | `Master` 或 `Slave`（也接受 `CANTSYN_MASTER` / `CANTSYN_SLAVE`） |
| `EnableTimeValidation` | `false` | 时间校验配置字段（当前实现未使用） |
| `GlobalTimeDomainId` | `0` | 放在 byte 2 的 bit 7..4；范围 0..31；主从必须一致 |
| `GlobalTimeNetworkSegmentId` | `0` | 域结构中的网络段 id |
| `ControllerId` | 域数组下标 | 可选 CanIf 控制器索引。只有主节点会写入生成的 `CanTSyn_ControllerIdToDomainIdMap`，从节点的值被忽略；主节点 `ControllerId` 重复会在生成时报错 |
| `GlobalTimeSecureTmacLength` | `0` | TMAC 长度配置字段（当前实现未使用） |
| `UseExtendedMsgFormat` | `false` | `false`：8 字节 SYNC/FUP；`true`：16 字节扩展格式 |
| `SynchronizedTimeBaseRef` | `0` | 传给所有 StbM API 的时基索引 |

### 3.4 主节点字段

| 字段 | 默认值 | 单位 | 说明 |
| --- | --- | --- | --- |
| `CyclicMsgResumeTime` | `2000` | ms | 立即 SYNC 确认后暂停周期 SYNC 的时间；`0` 表示不暂停 |
| `GlobalTimeDebounceTime` | `100` | ms | 每次成功确认后的去抖时间；期间推迟 SYNC/FUP |
| `GlobalTimeTxPeriod` | `5000` | ms | 周期 SYNC 周期；`0` 表示关闭周期发送 |
| `TxPdu` | `CANTSYN_TX` | - | CanIf 发送 PDU 名；生成 `CANIF_<大写名>` |
| `TxPduId` | 由 `TxPdu` 推导 | - | 原样覆盖生成的发送 PDU 表达式 |
| `TxConfirmationTimeout` | `2000` | ms | SYNC/FUP 确认超时；迟到确认不会触发 FUP |
| `SyncTransmissionsPerCycle` | `0` | 帧 | `0` 表示不限；否则是一次主函数中最多发送的 SYNC 数量 |
| `GlobalTimeTxCrcSecured` | `true` | - | 发送带 CRC 的 SYNC/FUP，并使用 Data ID 列表 |
| `ImmediateTimeSync` | `true` | - | `StbM_GetTimeBaseUpdateCounter()` 变化时立即触发 SYNC |
| `TxTmacCalculated` | `true` | - | 配置字段（当前实现未使用） |
| `SyncDataIdList` | `0..15` | 16 字节 | 以序列号为索引的 SYNC CRC Data ID |
| `FupDataIdList` | `16..31` | 16 字节 | 以序列号为索引的 FUP CRC Data ID |

### 3.5 从节点字段

| 字段 | 默认值 | 单位 | 说明 |
| --- | --- | --- | --- |
| `GlobalTimeFollowUpTimeout` | `100` | ms | 已接收 SYNC 等待 FUP 的最大时间 |
| `GlobalTimeMinMsgGap` | `10` | ms | SYNC 最小间隔配置字段（当前实现未使用） |
| `GlobalTimeSequenceCounterJumpWidth` | `3` | 次 | 非 timeout 状态允许的 SC 跳变；`0` 表示关闭 SC 检查 |
| `GlobalTimeSequenceCounterHysteresis` | `0` | 次 | timeout 状态下需要的连续有效跳变次数 |
| `GlobalTimeRxDebounceTime` | `0` | ms | 每收到 SYNC/FUP 重启的接收去抖窗口；窗口内再次收到 SYNC/FUP 会被丢弃 |
| `RxCrcValidated` | `Ignored` | - | `Ignored`、`NotValidated`、`Optional`、`Validated`；`Mandatory` 作为 `Validated` 的别名 |
| `RxTmacValidated` | `false` | - | 配置字段（当前实现未使用） |
| `SyncDataIdList` | `0..15` | 16 字节 | 校验 CRC 时必须与主节点一致 |
| `FupDataIdList` | `16..31` | 16 字节 | 校验 CRC 时必须与主节点一致 |

CRC 校验模式：

| 模式 | 无 CRC 的 SYNC/FUP | 带 CRC 的 SYNC/FUP |
| --- | --- | --- |
| `Ignored` | 接受，CRC 字节按 User Byte 处理 | 接受，但不校验 CRC |
| `NotValidated` | 接受 | 拒绝 |
| `Optional` | 接受 | 接受并校验 CRC |
| `Validated` | 拒绝 | 接受并校验 CRC |

`RxCrcValidated` 会输出为 `CanTSyn_Priv.h` 中的 `CANTSYN_CRC_*` 宏。Data ID 列表不足
16 项时用 `0` 补齐，超过 16 项时生成器报错。

### 3.6 生成结果

`CanTSync.py` 会把两个文件写到 JSON 所在目录的 `GEN/` 子目录：

```text
app/app/config/CanTSyn/slave/CanTSyn.json
  -> app/app/config/CanTSyn/slave/GEN/CanTSyn_Cfg.h
  -> app/app/config/CanTSyn/slave/GEN/CanTSyn_Cfg.c
```

生成的 C 文件定义 `CanTSyn_Config`，也就是 `CanTSyn_Init(&CanTSyn_Config)` 需要传入的
对象。`GEN/` 被 `.gitignore` 忽略；JSON 修改后重新生成，或由 SCons 自动重新生成。

## 4. 运行机制

```mermaid
sequenceDiagram
    participant S as StbM（主）
    participant M as CanTSyn 主节点
    participant C as CAN 总线
    participant T as CanTSyn 从节点
    participant U as StbM（从）

    S->>M: t0 时间元组 + user bytes
    M->>C: SYNC(D,SC,UserByte0,t0.seconds)
    C->>T: SYNC；此处采样 t2r
    M->>M: TxConfirmation 采样 t1r
    M->>C: FUP(D,SC,OVS/SGW,t4r)
    C->>T: FUP；此处采样 t3r
    T->>T: CRC + SC + D + FUP 状态检查
    T->>U: BusSetGlobalTime(timestamp, userData, t3r)
```

### 4.1 主节点状态机

`IDLE -> SYNC -> SYNCED -> FUP -> FUPED -> IDLE`。只有处于 `IDLE` 时才接受新触发；
SYNC/FUP 序列进行中的触发会被忽略（`_00118`、`_00028`）。`SYNCED`/`FUPED` 在确认超时后
进入 `TIMEOUT`，该状态只是等待迟到 confirmation，收到后重置到 `IDLE`（`_00033`）。
正常配置的同步间隔远大于一次 SYNC/FUP 序列。

`CanTSyn_SetTransmissionMode(controller, CANTSYN_TX_OFF)` 会把该控制器上的主节点
置为 `SUSPEND`（`_00043`）。挂起期间不查询 StbM、不递减任何定时器、也不发送任何帧；
`CANTSYN_TX_ON` 会保留定时器值并回到 `IDLE`（`_00044`）。控制器通过生成的
`ControllerIdToDomainIdMap` 直接定位，无需遍历域数组。

* **周期触发**：`GlobalTimeTxPeriod`；立即 SYNC 后通过 `CyclicMsgResumeCounter`
  恢复周期发送（`_00120`、`_00121`）。
* **立即触发**：全局时基有效且 `StbM_GetTimeBaseUpdateCounter()` 变化
  （`SWS_CanTSyn_00117`、`_00118`）。触发后进入 `SYNC_IMMEDIATE`，发送后进入
  `SYNCED_IMMEDIATE`，去抖和每周期限制只推迟实际发送（`_00125`）。只有该立即 SYNC
  收到 `E_OK` 确认时才把 `CyclicMsgResumeTime` 装入 `CyclicMsgResumeCounter`
  （`_00120`），因此发送失败的立即 SYNC 不会暂停周期发送。SYNC/FUP 序列仍在进行时
  发现的时基更新不会立即消费，而是等序列结束后再触发（`_00233`）。
* **去抖**：每个主函数递减；成功确认后重新装载。去抖计数非 0 时推迟 SYNC/FUP。
* **每周期限制**：`SyncTransmissionsPerCycle` 与每个 `CanTSyn_MainFunction()` 开始时清零
  的计数器比较；`0` 表示不限（`_00228` - `_00230`）。
* **发送确认**：`E_OK` 推进 `SYNCED -> FUP` 并采样 `t1r`；`E_NOT_OK` 回到 `IDLE`
  （`_00027`）。`TxConfirmationTimeout` 到期时进入 `TIMEOUT`，不发送 FUP，也不接受新的
  SYNC 触发；直到 `CanTSyn_TxConfirmation()` 以 `E_OK` 或 `E_NOT_OK` 到来后才重置到
  `IDLE`，下一次 SYNC 只在新的触发到期后开始（`_00033`）。

不带 CRC 的 SYNC 在 byte 3 写 User Byte 0，在 byte 1 写 User Byte 1。FUP 在 byte 3 的
bit 1..0 写 OVS、bit 2 写 SGW；不带 CRC 时 byte 1 是 User Byte 2。

CRC 使用 CRC8-H2F：对 payload 第 2 字节到第 n-1 字节计算，初值 `0xFF`，再用
`Crc_CalculateCRC8H2F(..., crc, FALSE)` 计算 Data ID 字节
（`_00054`、`_00055`）。

### 4.2 从节点状态机

`IDLE -> SYNC -> IDLE`，由 FUP 超时驱动。

* 只有帧类型、CRC 策略、域 id 和序列号都合法时，SYNC 才会被接受。`t2r` 在校验之前采样，
  避免 CRC 计算影响接收时刻（`_00144`）。
* FUP 超时期间收到的 SYNC 会被丢弃并复位序列（`_00182`）；在上一条时间报文之后
  `GlobalTimeRxDebounceTime` 窗口内收到的任意 SYNC/FUP 也会被丢弃（`_00183`）。
* 启动后的第一个 SC 无条件接受（`_00221`）；`JumpWidth == 0` 关闭 SC 检查（`_00222`）；
  非 timeout 状态下 `0 < delta <= JumpWidth` 接受（`_00223`）。
* timeout 状态下，停滞的 SC 被拒绝，第一个非停滞 SC 被接受，之后的跳变需要连续
  `Hysteresis` 次有效跳变（`_00224` - `_00227`）。即使当前跳变尚未被接受，迟滞计数也会推进。
* FUP 必须处于 `SYNC` 状态、携带相同 SC 和域 id，并且能放进 `StbM_TimeStampType`。
  OVS 和 SGW 会更新时间与状态。
* `StbM_BusSetGlobalTime()` 收到来自 SYNC/FUP 的三个 user byte，pathDelay 固定为 0
  （`_00115`）。

## 5. 公开 API

| 函数 | 调用方 | 用途 |
| --- | --- | --- |
| `CanTSyn_Init(const CanTSyn_ConfigType *)` | EcuM | 复位域上下文；传入生成 C 中的 `&CanTSyn_Config` |
| `CanTSyn_GetVersionInfo(Std_VersionInfoType *)` | 任意 | 模块版本（4.1.1） |
| `CanTSyn_SetTransmissionMode(uint8_t, CanTSyn_TransmissionModeType)` | ComM / 应用 | 按控制器使能/禁止主节点发送 |
| `CanTSyn_RxIndication(PduIdType, const PduInfoType *)` | CanIf | 接收 SYNC/FUP；id 为 CanIf 网络索引 |
| `CanTSyn_TxConfirmation(PduIdType, Std_ReturnType)` | CanIf | 主节点 SYNC/FUP 的成功/失败确认 |
| `CanTSyn_MainFunction(void)` | 调度器，每 `MainFunctionPeriod` | 主节点发送状态机与从节点 FUP 超时 |

DET 错误包括 `CANTSYN_E_INVALID_PDUID`、`CANTSYN_E_UNINIT`、
`CANTSYN_E_NULL_POINTER`、`CANTSYN_E_INIT_FAILED`、`CANTSYN_E_PARAM`、
`CANTSYN_E_INV_CTRL_IDX`。`CANTSYN_E_FRESHNESSFAILURE` 是规范保留的运行时错误码。

## 6. 生成、编译与测试

SCons 会在编译应用时自动调用 JSON 生成器：

```sh
# 默认 CanApp 使用 slave 配置
scons --app=CanApp

# 编译主节点：把 app/app/SConscript 中 CanTSyn 一项改成 master/CanTSyn.json
# 然后重新编译
scons --app=CanApp

# 规范驱动的 gtest（仅公开 API，共 29 个用例）
scons --app=gtest_CanTSyn
```

测试源码是 `test/unit_test/communication/CanTSyn/gtest_CanTSyn.cpp`。每个 `TEST_F` 前都有
`// Spec:` 注释标明验证的 R23-11 需求。测试只通过公开 API、回调和 StbM/CanIf stub 驱动，
不访问 CanTSyn 内部上下文。测试套件自动重复两轮，分别把 `ASLOG` 日志级别设为 0 和 4，
以覆盖两条日志分支。设置 `CANTSYN_TEST_CALL_LOG=1` 可打印精简调用日志便于调试。

## 7. 关键注意事项

1. **域顺序就是回调 id。** CanIf 传给 `CanTSyn_RxIndication()` /
   `CanTSyn_TxConfirmation()` 的是网络索引；`Domains[]` 顺序必须与 CanIf 中
   `Up: "CanTSyn"` 的网络顺序一致。
2. **主/从通常是两种镜像。** 演示工程选择 slave JSON；要做纯主节点镜像，请把
   `app/app/SConscript` 中 `CanTSyn` 一项切换到 master JSON。
3. **这里的 CRC 不依赖 Csm。** CRC8-H2F 直接通过 `Crc` 库和配置的 Data ID 列表计算。
4. **8 字节与 16 字节必须一致。** `UseExtendedMsgFormat` 同时影响发送长度和接收长度，
   不匹配时报文会被丢弃。
5. **没有已接受 SYNC 的 FUP 会被忽略。** 排查时先确认主从的域 id、CRC 模式和 Data ID 列表。
6. **JSON 中的时间单位是毫秒。** 生成器用 `CANTSYN_CONVERT_MS_TO_MAIN_CYCLES()` 转换；
   小于 `MainFunctionPeriod` 的值会被算作一个主函数周期。

## 8. 问题排查

| 现象 | 可能原因 |
| --- | --- |
| 完全没有 SYNC | `StbM_GetCurrentTime()` 未上报 `STBM_STATUS_GLOBAL_TIME_BASE`，或 `SetTransmissionMode()` 设置了 `TX_OFF` |
| 发了 SYNC 但没有 FUP | Tx confirmation 是 `E_NOT_OK` 或迟到超过 `TxConfirmationTimeout`；检查 `t1r >= t0r` |
| 从节点拒绝所有帧 | 主从的 `GlobalTimeDomainId`、`RxCrcValidated` 或 Data ID 列表不一致 |
| SC 跳变被拒绝 | `JumpWidth` / `Hysteresis` 太小，或 timeout 期间出现过停滞 SC |
| DET 报 `CANTSYN_E_INVALID_PDUID` | CanIf 网络索引超过 `Domains[]`，或把主节点 PDU id 用于 RX / 从节点 PDU id 用于 TX |
| 生成器报 "unsupported Role" | 请使用 `Master` 或 `Slave`，不要写大小写不规范的 `CANTSYN_MASTER` |

## 9. 已知局限

1. **没有实现 TMAC。** `TxTmacCalculated`、`RxTmacValidated` 和
   `GlobalTimeSecureTmacLength` 仅为 API/ECU 兼容性生成。
2. **`EnableTimeValidation` 和 `GlobalTimeMinMsgGap` 只是保存，当前状态机未使用。**
3. **`CanTSyn_Init()` 在校验指针非空后使用链接进来的 `CanTSyn_Config`**；传入另一个配置对象不受支持。
4. **仅支持 CAN**，没有 LinTSyn / Ethernet TSyn。
5. **每个域同时只允许一个在途主节点发送。** 延迟的确认会阻塞下一个 SYNC。超时后进入
   `TIMEOUT` 等待迟到 confirmation，不发 FUP，收到后重置到 `IDLE`；下一次 SYNC 只在新触发
   到期后开始。
6. **主机仿真默认 StbM**（`std_timer.c` 中的 `USE_STBM_DFT`）会上报
   `STBM_STATUS_GLOBAL_TIME_BASE` 并返回虚拟本地时间，使主节点 demo 能完成一对 SYNC/FUP 发送。

**相关文档：** [CanIf](CanIf.md) - [ComM](ComM.md) - [虚拟 CAN 环境](virtual-can-env.md)
