---
layout: post
title: AUTOSAR Fee - Flash EEPROM Emulation
category: AUTOSAR
comments: true
---

# Fee - Flash EEPROM 模拟

> **一句话概括：** Fee 在按页擦除的 Flash 上模拟可按字节写的 EEPROM：块带管理头
> 追加写入，写满后切换到下一个 bank（环形轮换），切换过程中回收旧副本。

| 项目 | 值 |
| --- | --- |
| 模块 | `infras/memory/Fee`（API：`infras/include/Fee.h`） |
| 层级 | Fls 之上，[NvM](NvM.md)（经 MemIf）之下 |
| 配置 | 由 `tools/generator/NvM.py` 生成到 `GEN/Fee_Cfg.c`（`Fee_Banks[]`），另加 `config/NvM/Fls_Cfg.c`（bank 地址） |
| 标准 | AUTOSAR CP 4.4 [SWS_FlashEEPROMEmulation](https://www.autosar.org/fileadmin/standards/R23-11/CP/AUTOSAR_CP_SWS_FlashEEPROMEmulation.pdf)（子集） |
| 演示 | `CanApp`，`target: Fee`，模拟器上启用 `FLS_DIRECT_ACCESS` |

**目录**

1. [模块用途](#1-模块用途)
2. [配置](#2-配置)
3. [运行时行为](#3-运行时行为)
4. [FEE 实现原理](#4-fee-实现原理)
5. [公开 API](#5-公开-api)
6. [关键注意事项](#6-关键注意事项)
7. [已知局限](#7-已知局限)

---

## 1. 模块用途

* **追加式块存储** - 每次写都在活跃 bank 的下一个空闲页追加 `{管理头, CRC, 数据}`；
  最新的副本生效。
* **Bank 切换** - 活跃 bank 写满后，把有效块拷到下一个 bank 并切换（环形轮换）；
  所有 bank 都满才会"Flash 报废"。
* **磨损分散** - 因为是追加写，频繁更新的小块不会磨损单一 Flash 页。
* **掉电安全** - bank/块管理结构带 magic 及其取反副本，每个块另有自己的数据
  CRC；写了一半的块在读取时被识别并回退到上一份副本（或块的 ROM 默认值），
  被打断的切换在开机时重做。

---

## 2. 配置

Fee **没有自己的 JSON**；配置经 NvM 生成器下发：

| 来源 | 内容 |
| --- | --- |
| `NvM.json` 的 `target: "Fee"` | 在 `app/app/SConscript` 中选择 Fee（加入 `Fls_Cfg.c`） |
| `NvM.json` 的 `Banks[]` | 可选的显式 bank 表 `{Address, Size, Repeat}`；为空时生成器按 `FLS_BANK0/1_ADDRESS` + `FLS_BANK0/1_SIZE` 默认值输出 |
| `NvM.json` 的 `UseContextCrc` / `UseFaults` | 生成 `FEE_USE_CONTEXT_CRC` / `FEE_USE_FAULTS` |
| `config/NvM/Fls_Cfg.c` | `FLS_BANK0_ADDRESS/SIZE`、`FLS_BANK1_ADDRESS/SIZE` |
| 编译定义 | `FEE_PAGE_SIZE`（默认 **8**）、`FEE_WORKING_AREA_SIZE`、`FLS_ERASED_VALUE`（默认 0xFF）、`FLS_DIRECT_ACCESS`、`FEE_USE_BLANK_CHECK` |
| 生成默认值 | `FEE_MAX_JOB_RETRY`（0xFF）、`FEE_MAX_ERASED_NUMBER`（1000000），都在 `GEN/Fee_Cfg.c` 里用 `#ifndef` 保护 |

生成的 `Fee_Banks[]`（演示）：

```c
static CONSTANT(Fee_BankType, FEE_CONST) Fee_Banks[] = {
  {FLS_BANK0_ADDRESS, FLS_BANK0_ADDRESS + FLS_BANK0_SIZE},
  {FLS_BANK1_ADDRESS, FLS_BANK1_ADDRESS + FLS_BANK1_SIZE},
};
```

bank 数量不限，环形轮换使用 - `Fee_Init` 选中第一个没有有效管理 magic 的
bank 作为工作 bank，备份切换到下一个 bank，到尾部再回到第一个。

---

## 3. 运行时行为

```mermaid
stateDiagram-v2
    [*] --> BankScan: Fee_Init
    BankScan --> Active: 找到有效管理页（或格式化）
    Active --> Active: Fee_Write 追加块
    Active --> Swap: bank 写满
    Swap --> Active: 拷贝有效块并写管理页
    Active --> Dead: 无空间且无有效备份
```

* **读** - 最新副本的地址在扫描 bank 时确定，副本损坏时再按需回溯查找；数据用
  `Fls_Read`（开 `FLS_DIRECT_ACCESS` 时直接内存访问）读出并校验 CRC，失败则退到
  上一份副本，最后退到块的 `Rom` 默认值。
* **写** - 在 `AdminFreeAddr` 追加块管理头、在 `DataFreeAddr` 追加数据（含 CRC）；
  新的管理头一落盘旧副本即失效，追加写不需要擦除或空页检查。
* **切换** - 把所有最新块拷到另一 bank，写入其管理 magic，随后擦除旧 bank。
* `Fee_GetAdminInfo()` 暴露当前 bank/计数，供测试使用（`NvM_Test` 会打印）。

---

## 4. FEE 实现原理

Fee（Flash EEPROM Emulation）把按页/块擦除的 Flash 模拟成可按块读写的非易失存储。配置与 API 见上文，本节深入说明它的内部实现，以便理解 `Banks[]` 与运行时行为。

### 4.1 为什么需要 Fee

Flash 与 EEPROM 的关键差异在于最小擦除单元：EEPROM 通常按字节（或 8~32 字节）擦写，而 Flash 必须先整块擦除（常见 512 字节以上）才能重写。因此无法像 EEPROM 那样给每个数据分配固定地址反复覆盖，而需要一种把更新「追加」到空闲空间、并在空间耗尽时回收的机制——这就是 Flash 模拟 EEPROM。

AUTOSAR 把这个职责交给 Fee：向上通过 MemIf 为 NvM 提供 `Fee_Read` / `Fee_Write` 等块作业接口，向下调用 `Fls` 完成擦除与读写。核心做法是**追加写 + 多 bank 环形轮换**：

* 每个 bank 从低地址和高地址两端向中间对向增长：低地址端依次追加块管理头（`Fee_BlockType`），高地址端依次追加块数据（含 CRC），中间是空闲区。
* 每次写块都在空闲区追加一份新副本，最新副本生效；旧的副本自然作废，无需擦除。
* 当空闲区不足以容纳下一个块时，把当前 bank 中所有最新有效块拷贝到下一个 bank，再擦除旧 bank，如此环形轮换，把擦写均匀分散到各个 bank 上。

<center><img src="../images/fee.svg" alt="AUTOSAR FEE 原理图" /></center>
<center> 图1 AUTOSAR FEE 原理图 </center>

图1 以两个 bank 为例展示了这个过程：Group1 中块按写入顺序从两端向中间动态分配（各块数据长度可以不同），Group2 中两端合拢、空间耗尽时把所有最新数据备份到 BANK1，Group3 中擦除 BANK0 留待下一轮。每个数据块尾部带 CRC 与取反 CRC，用于识别写一半或损坏的副本。bank 数量不限于两个，布局与轮换方式相同。

### 4.2 内存布局与掉电保护

[Fee_Priv.h](../../infras/memory/Fee/Fee_Priv.h) 给出了完整的 bank 映射（`Fee_BankAdminType`）：

```c
 High:
       | data ...     | Crc | ~Crc | <-+
   +-> | data ...     | Crc | ~Crc |   |
   |   | ...                       |   | ----------\
   |   | ...                       |   |           + Free Space
   |   | ...                       |   | ----------/
   |   | BN  | BS   |  Crc |  ~CRC |   | ----------\
   |   |   Address  |  NoOfWrite   |   |           + Admin Data of Fee Block {BN}
   |         + ------------------------+           |
   |   |   Address  |  NoOfWrite   | ------------/
   |   |  BN | BS   | Crc | ~CRC   | ----------\
   +--------+                      |            + Admin Data of Fee Block {BN}
       |  Address   |  NoOfWrite   | ----------/
       |       Full Magic          | <- Status -\
       | Number     | ~ Number     | <- Info     + <- Bank Admin
 Low:  | FEE Magic  | ~ FEE Magic  | <- Header -/
```

bank 低地址端是 Bank Admin，由三个独立 page 组成，各自带一份取反副本，以便单独写入：

* **Header（FEE Magic）**：`'FEEF'` 及其取反，标识该 bank 已被 Fee 管理；为空或无效说明是待格式化的 bank。
* **Info（Number）**：该 bank 累计擦除次数，达到 `NumberOfErasedCycles` 阈值即视为寿命耗尽。
* **Status（Full Magic）**：默认 `FEE_BANK_NOT_FULL_MAGIC`（`FLS_ERASED_VALUE`，通常是 `0xFFFFFFFF`），备份开始时被写成 `FEE_BANK_FULL_MAGIC`（`'DEAD'`），标记该 bank 已满、需要回收。

Bank Admin 之上的块管理头 `Fee_BlockType` 记录块号、长度、`Address`（该块数据在 bank 内的地址）、`NumberOfWriteCycles` 及自身的 `Crc`/`InvCrc`。数据块尾部另有一组 `Crc`/`InvCrc`。所有页按 `FEE_PAGE_SIZE`（默认 8 字节）对齐，数据区长度还额外留出 4 字节存放 CRC 与取反 CRC（`FEE_DATA_ALIGNED`）。

掉电安全依赖这些 magic 与双重 CRC：写入过程中断留下的半截块会在读取时因 CRC 校验失败被丢弃并回退到上一份有效副本；被中断的备份在开机 `Fee_Init` 时通过检查 bank 状态重新完成。`FEE_USE_CONTEXT_CRC` 还会对 RAM 中的 `Fee_Context` 和 factory 上下文做 CRC 校验，防止损坏的上下文被继续写入。

### 4.3 状态机与工序

Fee 使用自研的 [factory 库](../../infras/libraries/factory) 组织作业，[factory.json](../../infras/memory/Fee/factory.json) 定义了四个状态机及其工序节点，每个节点实现 `Main` / `End` / `Error` 三个回调，由 `Fee_MainFunction()` 推进，失败时重试。四个状态机对应四种工作状态：

* `Init`（初始化）：`ReadBankAdmin` → `BlankCheckInfo` → `BlankCheckBlock` → `EraseInvalidBank` → `CheckBankInfo` → `CheckBankMagic` → `GetWorkingBank` → `SearchFreeSpace`
* `Read`（读数据）：`ReadData` → `SearchNext`
* `Write`（写数据）：`WriteCheckDataChanged` → `WriteAdmin` → `WriteData`
* `Backup`（数据备份）：见 4.3.4 节

#### 4.3.1 初始化（Fee_Init）

初始化遍历所有 bank 的 Admin，恢复各 bank 的计数与 magic、确定活动 bank，并检查剩余空闲空间是否足够；若不足则直接转入备份。工序迁移见 图2。

<center><img src="../images/Fee_Init.svg" alt="FEE 初始化" /></center>
<center> 图2 FEE 初始化 </center>

* **ReadBankAdmin**：逐个读取每个 bank 的 Bank Admin 及紧随其后的第一个块管理页。magic 不合法的 bank 视为无效，由 `EraseInvalidBank` 擦除；因 Flash 擦除后未必恒为 `FLS_ERASED_VALUE`，`BlankCheckInfo` / `BlankCheckBlock` 用 `Fls_BlankCheck` 确认 Info 与首个块是否真的为空（可选，用于兼容 tc387 等器件）。
* **CheckBankInfo**：若某个 bank 的擦除次数 Number 无效（如写 Number 时掉电），写入已知的最大 Number 值，避免该 bank 被继续擦写。
* **CheckBankMagic**：若存在非法 magic（刚被擦除的 bank），补写合法 magic。
* **GetWorkingBank**：按「有数据的 bank 数量」决定活动 bank——没有数据时选 bank 0；只有一个 bank 有数据时选它；有两个 bank 有数据时，其中一个必为 FULL 状态，选它作为活动 bank 以便后续备份回收；更多 bank 同时有数据视为异常。
* **SearchFreeSpace**：从活动 bank 的 `AdminFreeAddr` 向后扫描块管理头，重建每个块的最新地址（`BlockContexts`），同时推进 `AdminFreeAddr` 与 `DataFreeAddr`。若剩余空间小于 `FEE_MIN_FREE_SPACE`，切换到 `Backup` 状态机；否则初始化完成。

#### 4.3.2 读数据（Fee_Read）

`Fee_Read()` 只做参数校验（`DET_VALIDATE`）、`Fee_CheckContextCrc()`、启动 `READ` 状态机并填充作业上下文（`JobBlockId` / `JobBlockOffset` / `JobDataBufferPtr` / `JobLength` / `JobNextAddr`），随即异步返回；后续由 `Fee_MainFunction()` 驱动 `ReadData`、`SearchNext` 两个节点完成，Fls 异步结束后经 `Fee_JobEndNotification()` → `factory_on_event()` 触发节点 `End` 回调。节点间的跳转与回跳循环见 图3：

<center><img src="../images/Fee_Read.svg" alt="FEE 读数据" /></center>
<center> 图3 FEE 读数据 </center>

要点：

* **ReadData**：若块有有效地址，读出 `FEE_DATA_ALIGNED(BlockSize)` 字节并校验尾部 `Crc`/`~Crc` 与 CRC16，通过则拷贝请求区间；若地址为 `FEE_INVALID_ADDRESS`，直接拷贝块的 `Rom` 默认值。
* **SearchNext 的回跳**：CRC 无效时把当前副本地址置为无效，从 `JobNextAddr` 向低地址回溯扫描更早的块管理头。每轮扫描都会把 `JobNextAddr` 往前回退一批页：找到有效副本就更新 `BlockContexts` 并 `factory_goto(ReadData)` 重读；这一批没找到则继续留在 `SearchNext` 扫更早的页（不会回 `ReadData`）；一直扫到 bank 起始处仍无有效副本，则结束并从 `Rom` 默认值读取。
* **访问方式差异**：非 `FLS_DIRECT_ACCESS` 时 `SearchNext` 通过 `Fls_Read` 异步载入一批管理头，在 `End` 回调里做上面的判断（`E_OK` → `goto ReadData`，否则 `goto SearchNext`）；`FLS_DIRECT_ACCESS` 时经 `FEE_ADDRESS()` 直接读 `g_FlsAcMirror`，在 `Main` 内同步完成同样的判断。

#### 4.3.3 写数据（Fee_Write）

`Fee_Write()` 同样只做参数校验（含 `FLS_DIRECT_ACCESS` 下的写次数寿命检查）、`Fee_CheckContextCrc()`、启动 `WRITE` 状态机并填充作业上下文，随后异步返回。写作业全程追加，无须擦除或空页检查，由 `WriteCheckDataChanged`、`WriteAdmin`、`WriteData` 三个节点依次推进，见 图4：

<center><img src="../images/Fee_Write.svg" alt="FEE 写数据" /></center>
<center> 图4 FEE 写数据 </center>

要点：

* **WriteCheckDataChanged**：若块有有效副本，先读出并校验 CRC，再与待写数据 `memcmp`；完全一致则直接结束（忽略本次写），数据变化或 CRC 无效才进入写流程；无有效副本时跳过比较。
* **WriteAdmin**：确认空闲区能容纳 `FEE_BLOCK_ADMIN_AND_DATA_SIZE(BlockSize)`，在 `AdminFreeAddr` 追加一条 `Fee_BlockType` 管理头（含新数据地址、写次数及 CRC）；新管理头一落盘，旧副本即失效。空间不足则报 `No space left, flash is dead`。
* **WriteData**：在 `DataFreeAddr` 追加数据及 `Crc`/`~Crc`，更新 `BlockContexts` 地址；若剩余空间低于 `FEE_MIN_FREE_SPACE`，`factory_switch(BACKUP)` 切换到备份状态机回收 bank。

#### 4.3.4 数据备份（Backup）

当活动 bank 空间耗尽时，把它的全部最新有效块迁移到下一个 bank，再擦除旧 bank。工序迁移见 图5。

<center><img src="../images/Fee_Backup.svg" alt="FEE 数据备份" /></center>
<center> 图5 FEE 数据备份 </center>

* **ReadAdmin** / **CheckBankStatus** / **EnsureFull**：读取当前 bank 的 Admin，对 Status 做 BlankCheck 并在为空时写入 `FEE_BANK_FULL_MAGIC`（`'DEAD'`），把当前 bank 标记为满。
* **ReadNextBankAdmin** / **BlankCheckNextBankEmpty** / **EnsureNextBankEmpty** / **EraseNextBank** / **SetNextBankAdmin**：检查下一个 bank 是否为空；若非空则先擦除，再为其写入合法的 Bank Admin。这样即使备份过程中掉电，也可从「目标 bank 非空」这一状态得知备份未完成，干脆擦掉重来，无需逐条遍历目标 bank 来推断进度。
* **CopyAdmin** / **CopyReadData** / **SearchNextData** / **CopyData**：循环扫描当前 bank，逐个读出 CRC 有效的最新块并追加写入下一个 bank，直到全部有效数据拷贝完毕。
* **EraseBank** / **SetBankAdmin**：擦除原 bank 并重建其合法 Bank Admin，使其成为一个干净的空 bank，供下一轮轮换使用。

---

## 5. 公开 API

| 函数 | 用途 |
| --- | --- |
| `Fee_Init(ConfigPtr)` | 扫描 bank、恢复状态 |
| `Fee_Read(BlockNumber, offset, dst, len)` | 异步读作业 |
| `Fee_Write(BlockNumber, src)` | 异步追加作业 |
| `Fee_GetStatus()` / `Fee_SetMode(Mode)` | 忙状态 / 转发给 `Fls_SetMode` |
| `Fee_InvalidateBlock` / `Fee_EraseImmediateBlock(BlockNumber)` | 失效 / 擦除 |
| `Fee_Cancel()` / `Fee_GetJobResult()` | 作业控制 |
| `Fee_JobEndNotification` / `Fee_JobErrorNotification()` | Fls 回调 |
| `Fee_MainFunction()` | 作业执行 |
| `Fee_GetAdminInfo(*info)` | bank 状态自省（SSAS 扩展） |
| `Fee_GetVersionInfo` | 版本 |

---

## 6. 关键注意事项

1. **页大小 8 字节**（`FEE_PAGE_SIZE`）- 小写入也要占整页（含管理头）；别期待
   字节级效率。
2. **bank 大小就是全部磨损均衡策略** - 每次写追加整块副本，备份时把所有最新
   块拷进下一个 bank；目标 bank 至少要装下所有块一次，只有两个 bank 时则每个
   bank 都要装下所有块（活跃 + 切换副本）。
3. **`FLS_ERASED_VALUE` 必须与 Flash 一致** - 错了会破坏空页检查；演示设置
   `FLS_ERASED_VALUE=0xFF` 和 `FEE_USE_BLANK_CHECK`。
4. **模拟器上** `FLS_DIRECT_ACCESS` 把 Flash 映射到 `g_FlsAcMirror` RAM；真机
   上千万不要打开。
5. **切换耗时与有效数据成正比** - 避开实时关键阶段（好在 NvM 作业本来就跑在
   `NvM_MainFunction` 里）。
6. **"flash is dead" 记为 `FEEE` 日志** - 看到
   `No space left, flash is dead` 表示所有 bank 都耗尽；请扩大 bank。

---

## 7. 已知局限

1. **没有立即块优先级/逃生线** - AUTOSAR immediate 块没有特殊处理。
2. **`FEE_USE_CONTEXT_CRC` 保护的是 RAM 上下文，不是 Flash** - 它对
   `Fee_Context` 加 factory 上下文算 CRC，防止损坏的副本被写回；块管理头和块
   数据本身始终各带自己的 CRC。
3. **没有压缩、没有去重** - 每次写都追加整块。
4. **`Fee_SetMode(MemIf_ModeType)` 只是转发给 `Fls_SetMode()`** - Fee 自身没有
   FAST/SLOW 差异行为。

**相关文档：** [NvM](NvM.md) - [Ea](Ea.md)
