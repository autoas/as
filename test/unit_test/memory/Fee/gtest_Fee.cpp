/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>
#include <algorithm>
#include <vector>
#include <map>
#include <thread>
#include <iomanip>
#include <sstream>

#include "Fee.h"
#include "Fee_Priv.h"
#include "Fls.h"
#include "Fls_Priv.h"
#include "Std_Debug.h"
#include "Std_Types.h"
#include "Crc.h"
#include <string.h>

#include "FlsAcMock.hpp"

#include "Log.hpp"

#include "Std_Debug.h"

#include "GEN/Fee_Factory.h"

using namespace as;
/* ================================ [ MACROS    ] ============================================== */
#define TEST_SECTOR_SIZE 512
#define DEFAULT_NUM_BLOCKS 32
#define DEFAULT_MIN_SIZE 1
#define DEFAULT_MAX_SIZE 128
#define DEFAULT_NUM_BANKS 2
#define DEFAULT_BLOCK_SIZE 0x10000 // 64KB

#define T_FEE_RESULT_UNKNOWN 0
#define T_FEE_RESULT_OK 1
#define T_FEE_RESULT_FAIL 2
#define T_FEE_RESULT_PANIC 3
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
#define AS_LOG_TEST 0
/* ================================ [ DATAS     ] ============================================== */
extern "C" {
Fls_ConfigType Fls_Config;
Fee_ConfigType Fee_Config;
}

static Fls_SectorType *Fls_Sectors = nullptr;
static Fee_BankType *Fee_Banks = nullptr;
static Fee_BlockConfigType *Fee_BlockConfig = nullptr;
static Fee_BlockContextType *Fee_BlockContexts = nullptr;
static bool lConfigured = false;
static int lResult = T_FEE_RESULT_UNKNOWN;
static uint8_t lFault = 0;
static bool lPowerOn = false;
static uint8_t *lDataPtr = nullptr;
static uint32_t *Fee_WorkingArea = nullptr;
static uint16_t NumBlocks = 0;
/* ================================ [ LOCALS    ] ============================================== */
extern "C" void Fee_PanicUserAction(uint8_t fault) {
  // Do not assert, just log the fault
  ASLOG(TEST, ("Fee panic: %d\n", fault));
  lResult = T_FEE_RESULT_PANIC;
  lFault = fault;
}

static void JobEndNotification(void) {
  ASLOG(TEST, ("JobEndNotification\n"));
  lResult = T_FEE_RESULT_OK;
}

static void JobErrorNotification(void) {
  ASLOG(TEST, ("JobErrorNotification\n"));
  lResult = T_FEE_RESULT_FAIL;
}

static void FillRandomData(uint8_t *data, uint32_t size) {
  for (uint32_t i = 0; i < size; i++) {
    data[i] = rand() % 256;
  }
}

static std::string BytesToString(uint8_t *data, uint32_t size) {
  std::ostringstream oss;
  oss << "[";
  for (uint32_t i = 0; i < size; i++) {
    if (i > 0) {
      oss << ",";
    }
    oss << std::uppercase << std::hex << std::setfill('0') << std::setw(2) << (int)data[i];
  }
  oss << "]";
  return oss.str();
}

void SetupConfig(uint16_t numBlocks, uint16_t minSize, uint16_t maxSize, uint16_t numBanks,
                 uint32_t blockSize, uint32_t sectorSize) {
  // Configure Flash
  Fls_Sectors = new Fls_SectorType[numBanks];
  for (uint32_t i = 0; i < numBanks; i++) {
    Fls_Sectors[i].NumberOfSectors = blockSize / sectorSize;
    Fls_Sectors[i].PageSize = FEE_PAGE_SIZE;
    Fls_Sectors[i].SectorSize = sectorSize;
    Fls_Sectors[i].SectorStartAddress = i * blockSize;
    Fls_Sectors[i].SectorEndAddress = (i + 1) * blockSize;
  }

  Fls_Config.JobEndNotification = Fee_JobEndNotification;
  Fls_Config.JobErrorNotification = Fee_JobErrorNotification;
  Fls_Config.defaultMode = MEMIF_MODE_FAST;
  Fls_Config.MaxReadFastMode = 4096;
  Fls_Config.MaxReadNormalMode = 512;
  Fls_Config.MaxWriteFastMode = 4096;
  Fls_Config.MaxWriteNormalMode = 512;
  Fls_Config.MaxEraseFastMode = 4096;
  Fls_Config.MaxEraseNormalMode = 512;
  Fls_Config.SectorList = Fls_Sectors;
  Fls_Config.numOfSectors = numBanks;

  // Configure Fee
  NumBlocks = numBlocks;
  Fee_BlockConfig = new Fee_BlockConfigType[numBlocks];
  uint32_t maxDataSize = 0;

  for (uint16_t i = 0; i < numBlocks; i++) {
    uint16_t blockSize = (rand() % (maxSize - minSize + 1)) + minSize;
    Fee_BlockConfig[i].BlockNumber = i + 1;
    Fee_BlockConfig[i].BlockSize = blockSize;
    Fee_BlockConfig[i].NumberOfWriteCycles = 10000000;
    uint8_t *rom = new uint8_t[blockSize];
    memset(rom, 0, blockSize);
    Fee_BlockConfig[i].Rom = rom;
    if (blockSize > maxDataSize) {
      maxDataSize = blockSize;
    }
  }

  Fee_BlockContexts = new Fee_BlockContextType[numBlocks];

  Fee_Banks = new Fee_BankType[numBanks];
  for (uint32_t i = 0; i < numBanks; i++) {
    Fee_Banks[i].LowAddress = blockSize * i;
    Fee_Banks[i].HighAddress = blockSize * (i + 1);
  }

  lDataPtr = new uint8_t[maxDataSize + 32];

  uint32_t workingAreaSize = maxDataSize + 32;
  if (workingAreaSize < (numBanks * sizeof(Fee_BankAdminType))) {
    workingAreaSize = numBanks * sizeof(Fee_BankAdminType);
  }
  workingAreaSize = ((workingAreaSize + 31) / 32) * 32;

  if (sizeof(Fee_BankAdminType) * (numBanks + 1) > workingAreaSize) {
    workingAreaSize = sizeof(Fee_BankAdminType) * (numBanks + 1);
  }

  Fee_WorkingArea = new uint32_t[workingAreaSize / sizeof(uint32_t)];

  Fee_Config.JobEndNotification = JobEndNotification;
  Fee_Config.JobErrorNotification = JobErrorNotification;
  Fee_Config.BlockContexts = Fee_BlockContexts;
  Fee_Config.Blocks = Fee_BlockConfig;
  Fee_Config.NumOfBlocks = numBlocks;
  Fee_Config.Banks = Fee_Banks;
  Fee_Config.NumOfBanks = numBanks;
  Fee_Config.WorkingArea = (uint8_t *)Fee_WorkingArea;
  Fee_Config.SizeOfWorkingArea = workingAreaSize;
  Fee_Config.MaxJobRetry = 1;
  Fee_Config.MaxDataSize = maxDataSize;
  Fee_Config.NumberOfErasedCycles = 10000000;

  lConfigured = true;
}

void CleanupConfig() {
  if (Fls_Sectors) {
    delete[] Fls_Sectors;
    Fls_Sectors = nullptr;
  }
  if (Fee_Banks) {
    delete[] Fee_Banks;
    Fee_Banks = nullptr;
  }
  if (Fee_BlockConfig) {
    for (uint16_t i = 0; i < NumBlocks; i++) {
      if (Fee_BlockConfig[i].Rom) {
        delete[] Fee_BlockConfig[i].Rom;
      }
    }
    delete[] Fee_BlockConfig;
    Fee_BlockConfig = nullptr;
  }
  if (Fee_BlockContexts) {
    delete[] Fee_BlockContexts;
    Fee_BlockContexts = nullptr;
  }
  if (lDataPtr) {
    delete[] lDataPtr;
    lDataPtr = nullptr;
  }
  if (Fee_WorkingArea) {
    delete[] Fee_WorkingArea;
    Fee_WorkingArea = nullptr;
  }
  NumBlocks = 0;
  lConfigured = false;
}

static void PreCheck() {
  if (false == lConfigured) {
    throw std::runtime_error("Fee has not been configured");
  }

  if (false == lPowerOn) {
    throw std::runtime_error("Fee is not powered on");
  }
}

int Schedule(int nLoops = 0) {
  int r = 0;
  int i;

  PreCheck();

  if (nLoops > 0) {
    for (i = 0; i < nLoops; i++) {
      Fee_MainFunction();
      Fls_MainFunction();
      auto status = Fee_GetStatus();
      if (MEMIF_IDLE == status) {
        break;
      }
    }
    r = i;
  } else {
    auto status = Fee_GetStatus();
    while (MEMIF_IDLE != status) {
      Fee_MainFunction();
      Fls_MainFunction();
      status = Fee_GetStatus();
      r++;
    }
  }

  return r;
}

void PowerOn() {
  if (false == lConfigured) {
    throw std::runtime_error("Fee has not been configured");
  }

  if (true == lPowerOn) {
    throw std::runtime_error("Fee is already powered on");
  }

  lResult = T_FEE_RESULT_UNKNOWN;
  Fls_Init(&Fls_Config);
  Fee_Init(&Fee_Config);
  lPowerOn = true;
}

void PowerOff() {
  int timeouts = 100;
  if (false == lConfigured) {
    throw std::runtime_error("Fee has not been configured");
  }

  if (false == lPowerOn) {
    throw std::runtime_error("Fee is already powered off");
  }

  while ((!Fls_AcIsIdle()) && (timeouts-- > 0)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  if (timeouts <= 0) {
    throw std::runtime_error("powered off failed");
  }

  lPowerOn = false;
}

class FeeTest : public ::testing::Test {
protected:
  void SetUp() override {
    lResult = T_FEE_RESULT_UNKNOWN;
    Fls_AcMockReset();
  }
  void TearDown() override {
    PowerOff();
    CleanupConfig();
  }

  void Initialize(uint16_t numBlocks, uint16_t minSize, uint16_t maxSize, uint16_t numBanks,
                  uint32_t blockSize, uint32_t sectorSize) {
    SetupConfig(numBlocks, minSize, maxSize, numBanks, blockSize, sectorSize);
    PowerOn();
    Schedule();
    ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());
  }

  void ReadAndVerify(uint16_t blockNo, uint8_t *dataG, uint32_t dataSize, bool powerOffOn = true) {
    std::vector<uint8_t> dataR(dataSize);
    if (powerOffOn) {
      PowerOff();
      PowerOn();

      Schedule();
      ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());
    }

    Std_ReturnType ret = Fee_Read(blockNo, 0, dataR.data(), dataSize);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;

    ASSERT_EQ(0, memcmp(dataG, dataR.data(), dataSize))
      << "Block " << blockNo << " data mismatch:\n"
      << BytesToString(dataR.data(), dataSize) << "\n!=\n"
      << BytesToString(dataG, dataSize);
  }

  void ModifyBlockAndTest(uint16_t blockNo, uint32_t blockAddress, Fee_BlockType &block,
                          uint8_t *dataG, uint32_t dataSize) {
    FlsAc_MemWrite(blockAddress, (uint8_t *)&block, sizeof(block));
    ReadAndVerify(blockNo, dataG, dataSize);
  }

  void UpdateBlockCRC(Fee_BlockType &block) {
    block.Crc = Crc_CalculateCRC16((uint8_t *)&block, offsetof(Fee_BlockType, Crc), 0, TRUE);
    block.InvCrc = ~block.Crc;
  }

protected:
  // Helper class for injecting errors during backup or init process
  class ErrorInjector {
  private:
    bool m_bInjected = false;
    uint32_t m_targetNodeId;
    const char *m_logMessage;
    Fls_AcApiType m_apiType;
    uint32_t m_targetMachineId;

  public:
    ErrorInjector(Fls_AcApiType apiType, uint32_t targetMachineId, uint32_t targetNodeId,
                  const char *logMessage)
      : m_targetNodeId(targetNodeId),
        m_logMessage(logMessage),
        m_apiType(apiType),
        m_targetMachineId(targetMachineId) {
      Fls_AcMockCtrlParamType &param = FlsAc_GetMockCtrlParam(m_apiType);
      param.Reset();
    }

    void InjectError(int errorType = 0) {
      // Check if we're in the target machine and node
      if ((false == m_bInjected) && (Fee_Factory.context->machineId == m_targetMachineId) &&
          (Fee_Factory.context->nodeId == m_targetNodeId)) {
        // Inject error
        Fls_AcMockCtrlParamType &param = FlsAc_GetMockCtrlParam(m_apiType);
        param.Reset();
        param.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
        if (1 == errorType) {
          param.masks = {true, true};
        }
        param.ret = E_NOT_OK;
        const char *opStr = "unknown";
        if (m_apiType == FLS_AC_READ) {
          opStr = "read";
        } else if (m_apiType == FLS_AC_WRITE) {
          opStr = "write";
        } else if (m_apiType == FLS_AC_ERASE) {
          opStr = "erase";
        } else if (m_apiType == FLS_AC_BLANK_CHECK) {
          opStr = "blank check";
        }
        ASLOG(TEST, ("Injecting %s error during %s\n", opStr, m_logMessage));
        m_bInjected = true;
      }
    }
  };

  // Helper function to test backup error injection
  void TestBackupErrorInjection(Fls_AcApiType apiType, uint32_t targetNodeId,
                                const char *logMessage) {
    Std_ReturnType ret = E_OK;
    uint8_t data[100];

    // Initialize with default configuration
    Initialize(10, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);

    Fee_Config.MaxJobRetry = 3;

    // First, let's fill the bank to near capacity
    uint32_t maxWrites =
      (DEFAULT_BLOCK_SIZE - sizeof(Fee_BankAdminType)) / FEE_BLOCK_ADMIN_AND_DATA_SIZE(100) - 1;

    for (uint32_t i = 0; i < maxWrites; i++) {
      uint16_t blockId = (i % 10) + 1;
      FillRandomData(data, 100);
      ret = Fee_Write(blockId, data);
      ASSERT_EQ(E_OK, ret);
      Schedule();
      ASSERT_EQ(lResult, T_FEE_RESULT_OK);
      lResult = T_FEE_RESULT_UNKNOWN;
    }

    // Write one more block to trigger backup
    FillRandomData(data, 100);
    ret = Fee_Write(1, data);
    ASSERT_EQ(E_OK, ret);

    if (FEE_NODE_BACKUP_SEARCH_NEXT_DATA == targetNodeId) {
      Fls_AcMockCtrlParamType &param = FlsAc_GetMockCtrlParam(FLS_AC_WRITE);
      param.Reset();
      param.data.resize(FEE_PAGE_SIZE);
      param.masks = {false, false, false, true};
      param.mockCtrl = FLS_AC_MOCK_CTRL_DATA;
      memset(param.data.data(), 0xA5, sizeof(param.data.size()));
    }

    if (FEE_NODE_BACKUP_SET_NEXT_BANK_ADMIN == targetNodeId) {
      // Add some data to the blocks area to indicate the bank has data
      uint8_t data[FEE_PAGE_SIZE];
      memset(data, 0xAA, sizeof(data));
      FlsAc_MemWrite(DEFAULT_BLOCK_SIZE + offsetof(Fee_BankAdminType, Blocks), data, sizeof(data));
    }

    // Run a few cycles to get into the backup process
    MemIf_StatusType status = Fee_GetStatus();
    ErrorInjector ej1(apiType, FEE_MACHINE_BACKUP, targetNodeId, logMessage);
    while (MEMIF_IDLE != status) {
      Fee_MainFunction();
      // Inject error before each main function call
      ej1.InjectError();
      Fls_MainFunction();
      // Call Fee_MainFunction again to process the error event
      Fee_MainFunction();
      status = Fee_GetStatus();
    }

    ASSERT_EQ(lResult, T_FEE_RESULT_PANIC);
    ASSERT_EQ(lFault, FEE_FAULT_RETRY_MAX_REACHED);

    PowerOff();
    PowerOn();

    status = Fee_GetStatus();
    ErrorInjector ej2(apiType, FEE_MACHINE_BACKUP, targetNodeId, logMessage);
    while (MEMIF_IDLE != status) {
      Fee_MainFunction();
      // Inject error before each main function call
      ej2.InjectError(1);
      Fls_MainFunction();
      // Call Fee_MainFunction again to process the error event
      Fee_MainFunction();
      status = Fee_GetStatus();
    }

    ASSERT_EQ(lResult, T_FEE_RESULT_UNKNOWN);

    Fee_AdminInfoType adminInfo;
    Fee_GetAdminInfo(&adminInfo);
    ASSERT_EQ(adminInfo.CurWorkingBank, 1);
  }

  // Helper function to test init error injection
  void TestInitErrorInjection(Fls_AcApiType apiType, uint32_t targetNodeId,
                              const char *logMessage) {
    // Setup configuration
    SetupConfig(10, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);

    Fee_Config.MaxJobRetry = 3;

    // Create an invalid bank admin structure to force the init process to fix it
    // This will trigger the error paths we want to test
    Fee_BankAdminType bankAdmin;
    memset(&bankAdmin, 0, sizeof(bankAdmin));
    // Set invalid magic number to force init to fix it
    bankAdmin.HeaderMagic.MagicNumber = 0xDEADBEEF;
    bankAdmin.HeaderMagic.InvMagicNumber = 0xDEADBEEF;
    bankAdmin.Info.Number = 0;
    bankAdmin.Info.InvNumber = ~0;
    bankAdmin.Status.FullMagic = FEE_BANK_NOT_FULL_MAGIC;

    // Write the invalid bank admin to both banks
    for (uint32_t i = 0; i < DEFAULT_NUM_BANKS; i++) {
      uint32_t bankAddress = i * DEFAULT_BLOCK_SIZE;
      FlsAc_MemWrite(bankAddress, (uint8_t *)&bankAdmin, sizeof(bankAdmin));
    }

    // Power on to trigger init process
    PowerOn();

    // Run main functions to get into the init process
    MemIf_StatusType status = Fee_GetStatus();
    ErrorInjector ej1(apiType, FEE_MACHINE_INIT, targetNodeId, logMessage);
    while (MEMIF_IDLE != status) {
      Fee_MainFunction();
      // Inject error before each main function call
      ej1.InjectError();
      Fls_MainFunction();
      // Call Fee_MainFunction again to process the error event
      Fee_MainFunction();
      status = Fee_GetStatus();
    }

    ASSERT_EQ(lResult, T_FEE_RESULT_PANIC);
    ASSERT_EQ(lFault, FEE_FAULT_RETRY_MAX_REACHED);

    PowerOff();
    PowerOn();

    status = Fee_GetStatus();
    ErrorInjector ej2(apiType, FEE_MACHINE_INIT, targetNodeId, logMessage);
    while (MEMIF_IDLE != status) {
      Fee_MainFunction();
      // Inject error before each main function call
      ej2.InjectError(1);
      Fls_MainFunction();
      // Call Fee_MainFunction again to process the error event
      Fee_MainFunction();
      status = Fee_GetStatus();
    }

    ASSERT_EQ(lResult, T_FEE_RESULT_UNKNOWN);
  }
};

/* ================================ [ FUNCTIONS ] ============================================== */
TEST_F(FeeTest, init) {
  Initialize(DEFAULT_NUM_BLOCKS, DEFAULT_MIN_SIZE, DEFAULT_MAX_SIZE, DEFAULT_NUM_BANKS,
             DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
}

TEST_F(FeeTest, initWithFullBank) {
  Fee_AdminInfoType adminInfo;
  Std_ReturnType ret = E_OK;
  uint8_t dataW[10][100];

  // Reconfigure with smaller bank size
  uint32_t smallBankSize = 4 * 1024; // 4KB

  Initialize(10, 100, 100, 2, smallBankSize, TEST_SECTOR_SIZE);

  // Fill the bank with data to make it full
  for (uint16_t i = 1; i <= 40u; i++) {
    uint16_t blockNo = 1 + (i % 10);
    FillRandomData(dataW[blockNo - 1], 100);
    ret = Fee_Write(blockNo, dataW[blockNo - 1]);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;
  }

  PowerOff();
  PowerOn();

  ASSERT_EQ(MEMIF_BUSY, Fee_GetStatus());
  Schedule();
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());
  for (uint16_t i = 1; i <= 10u; i++) {
    uint8_t dataR[100];
    uint16_t blockNo = 1 + (i % 10);
    ret = Fee_Read(blockNo, 0, dataR, sizeof(dataR));
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;
    ASSERT_EQ(memcmp(dataR, dataW[blockNo - 1], sizeof(dataR)), 0);
  }

  Fee_GetAdminInfo(&adminInfo);
  ASSERT_EQ(adminInfo.CurWorkingBank, 1);
}

TEST_F(FeeTest, errorInjection) {
  Std_ReturnType ret = E_OK;
  Initialize(DEFAULT_NUM_BLOCKS, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  { // Test with mock error enabled for Write
    Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_WRITE);
    ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
    ctrlParam.ret = E_NOT_OK;

    uint8_t data[100];
    FillRandomData(data, 100);

    // This should fail due to mock error
    ret = Fee_Write(1, data);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_NE(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;

    ctrlParam.Reset();
  }
}

TEST_F(FeeTest, writeCycleLimit) {
  Std_ReturnType ret = E_OK;
  // Initialize with a single block
  Initialize(1, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  // Set NumberOfWriteCycles to 10 for the first block
  Fee_BlockConfig[0].NumberOfWriteCycles = 10;

  uint8_t data[100];
  FillRandomData(data, 100);
  // Write 10 times - should all succeed
  for (int i = 0; i < 10; i++) {
    data[0] = i;
    ret = Fee_Write(1, data);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;
  }

  // 11th write - should fail
  data[0] = 11;
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_FAIL);
  lResult = T_FEE_RESULT_UNKNOWN;
}

TEST_F(FeeTest, readWriteData) {
  // This test case is designed to cover the data unchanged branch in
  // Fee_Write_WriteCheckDataChanged_End
  Std_ReturnType ret = E_OK;
  // Initialize with a single block
  Initialize(1, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  Fee_Config.MaxJobRetry = 3;

  uint8_t data[100];
  FillRandomData(data, 100);

  // First write - should succeed
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;

  Fls_AcMockCtrlParamType &writeParam = FlsAc_GetMockCtrlParam(FLS_AC_WRITE);
  writeParam.Reset();

  // Write the same data again - should be skipped (data unchanged)
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;
  ASSERT_EQ(writeParam.history.size(), 0);

  // Write different data - should succeed
  data[0] = ~data[0]; // Invert the first byte
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;
  ASSERT_NE(writeParam.history.size(), 0);

  /* cover Fee_Write_WriteCheckDataChanged_Error  */
  Fls_AcMockCtrlParamType &readParam = FlsAc_GetMockCtrlParam(FLS_AC_READ);
  readParam.Reset();
  readParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
  readParam.ret = E_NOT_OK;
  readParam.masks = {true};

  /* covert Fee_Write_WriteData_Error */
  writeParam.Reset();
  writeParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
  writeParam.ret = E_NOT_OK;
  writeParam.masks = {false, false, true, true, true, true, true};
  uint8_t data2[100];
  FillRandomData(data2, 100);
  ret = Fee_Write(1, data2);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_PANIC);
  ASSERT_EQ(lFault, FEE_FAULT_RETRY_MAX_REACHED);

  readParam.Reset();
  readParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
  readParam.ret = E_NOT_OK;
  readParam.masks = {true};

  ret = Fee_Read(1, 0, data2, sizeof(data2));
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;
  ASSERT_EQ(memcmp(data, data2, sizeof(data)), 0);

  /* cover Fee_Write_WriteCheckDataChanged_End data block corrupted */
  readParam.Reset();
  readParam.mockCtrl = FLS_AC_MOCK_CTRL_DATA;
  readParam.data.resize(FEE_DATA_ALIGNED(100));
  memset(readParam.data.data(), 0x00, sizeof(readParam.data.size()));

  writeParam.Reset();
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;
  ASSERT_NE(writeParam.history.size(), 0);

  /* cover Fee_Write_WriteCheckDataChanged_End CRC invalid */
  readParam.Reset();
  readParam.mockCtrl = FLS_AC_MOCK_CTRL_DATA;
  readParam.data.resize(FEE_DATA_ALIGNED(100));
  memset(readParam.data.data(), 0x00, sizeof(readParam.data.size()));
  uint16_t *pCrc = (uint16_t *)&readParam.data[FEE_DATA_ALIGNED(100) - 4u];
  uint16_t *pInvCrc = &pCrc[1];
  pCrc[0] = 0x1234;
  pInvCrc[0] = ~pCrc[0];

  writeParam.Reset();
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;
  ASSERT_NE(writeParam.history.size(), 0);

  /* cover Fee_Write_WriteAdmin_End No space left, flash is dead.
   * Block must not hold valid data here: otherwise the write takes the "data
   * changed" path and reads BlockSize (0xFFFF) bytes into the working area,
   * which is only MaxDataSize + 32 bytes big. */
  writeParam.Reset();
  Fee_BlockConfig[0].BlockSize = 0xFFFF;
  Fee_Config.BlockContexts[0].Address = FEE_INVALID_ADDRESS;
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();

  ASSERT_EQ(lResult, T_FEE_RESULT_FAIL);
  lResult = T_FEE_RESULT_UNKNOWN;
  ASSERT_EQ(writeParam.history.size(), 0);
}

TEST_F(FeeTest, dataPadding) {
  Std_ReturnType ret = E_OK;
  // Initialize with a single block
  uint32_t bankSize = 4 * 1024; // 4KB bank
  Initialize(1, FEE_PAGE_SIZE - 3, FEE_PAGE_SIZE - 3, 1, bankSize, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  uint8_t data[FEE_PAGE_SIZE - 3];
  for (int i = 0; i < FEE_PAGE_SIZE - 3; i++) {
    data[i] = i; // Fill with 0x00, 0x01, ...
  }

  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_WRITE);
  ctrlParam.Reset();
  ASSERT_EQ(ctrlParam.history.size(), 0);

  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;

  // Find the last write operation
  size_t number = ctrlParam.history.size();
  ASSERT_EQ(number, 4); // 4 for case FEE_PAGE_SIZE = 8, 2 for admin and 2 for data
  Fls_AcMockHistoryType lastWriteData = ctrlParam.history[number - 2];
  ASSERT_EQ(lastWriteData.api, FLS_AC_WRITE);

  // Verify the data length is at least FEE_PAGE_SIZE (data + padding)
  ASSERT_GE(lastWriteData.data.size(), FEE_PAGE_SIZE);

  // Verify the written data
  for (int i = 0; i < FEE_PAGE_SIZE - 3; i++) {
    ASSERT_EQ(lastWriteData.data[i], data[i]) << "Written data mismatch at offset " << i;
  }

  // Verify padding with FLS_ERASED_VALUE (0xFF) for the last 3 bytes before CRC
  for (int i = FEE_PAGE_SIZE - 3; i < FEE_PAGE_SIZE; i++) {
    ASSERT_EQ(lastWriteData.data[i], 0xFF) << "Padding not set to 0xFF at offset " << i;
  }
}

TEST_F(FeeTest, panicWithTooManyFullBanks) {
  // Initialize with default configuration
  Initialize(DEFAULT_NUM_BLOCKS, DEFAULT_MIN_SIZE, DEFAULT_MAX_SIZE, DEFAULT_NUM_BANKS,
             DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  // Power off and prepare two full banks to trigger panic
  PowerOff();

  // Create two full banks
  Fee_BankAdminType bankAdmin;
  memset(&bankAdmin, 0, sizeof(bankAdmin));

  // Set valid magic number
  bankAdmin.HeaderMagic.MagicNumber = FEE_MAGIC_NUMBER;
  bankAdmin.HeaderMagic.InvMagicNumber = ~FEE_MAGIC_NUMBER;
  bankAdmin.Info.Number = 0;
  bankAdmin.Info.InvNumber = ~0;
  bankAdmin.Status.FullMagic = FEE_BANK_FULL_MAGIC; // Mark bank as full

  // Write the full bank admin to both banks
  for (uint32_t i = 0; i < DEFAULT_NUM_BANKS; i++) {
    uint32_t bankAddress = i * DEFAULT_BLOCK_SIZE;
    FlsAc_MemWrite(bankAddress, (uint8_t *)&bankAdmin, sizeof(bankAdmin));

    // Add some data to the blocks area to indicate the bank has data
    uint8_t data[FEE_PAGE_SIZE];
    memset(data, 0xAA, sizeof(data));
    FlsAc_MemWrite(bankAddress + offsetof(Fee_BankAdminType, Blocks), data, sizeof(data));
  }

  // Power on and expect panic
  PowerOn();

  // Run main functions to trigger the panic
  Schedule(100);

  // Check if panic was triggered
  ASSERT_EQ(lResult, T_FEE_RESULT_PANIC);
}

TEST_F(FeeTest, getVersionInfo) {
  // Initialize with default configuration
  Initialize(DEFAULT_NUM_BLOCKS, DEFAULT_MIN_SIZE, DEFAULT_MAX_SIZE, DEFAULT_NUM_BANKS,
             DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  // Test Fee_GetVersionInfo function
  Std_VersionInfoType versionInfo;
  Fee_GetVersionInfo(&versionInfo);

  // The function only has DET validation, so we just check it executes without errors
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());
}

TEST_F(FeeTest, setMode) {
  // Initialize with default configuration
  Initialize(DEFAULT_NUM_BLOCKS, DEFAULT_MIN_SIZE, DEFAULT_MAX_SIZE, DEFAULT_NUM_BANKS,
             DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  // Test Fee_SetMode function with both modes
  Fee_SetMode(MEMIF_MODE_FAST);
  Fee_SetMode(MEMIF_MODE_SLOW);

  // Verify the mode was set (we can't directly check, but the function should execute without
  // errors)
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());
}

TEST_F(FeeTest, readSearchNextMain) {
  // This test case is designed to cover Fee_Read_SearchNext_Main function
  // by creating a scenario where FEE needs to search for valid data due to CRC failure

  // Initialize with a single block
  Initialize(1, 100, 100, 1, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  // Write data to the block
  uint8_t data[100];
  memset(data, 0xAA, sizeof(data));
  Std_ReturnType ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;

  memset(data, 0xBB, sizeof(data));
  ret = Fee_Write(1, data);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;

  // Set up mock to return corrupted data when reading the block
  // This will cause the CRC check to fail, triggering the search next functionality
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_READ);
  ctrlParam.Reset();
  ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_DATA;
  ctrlParam.masks = {true, false, true};
  // Create corrupted data
  std::vector<uint8_t> corruptedData(100 + 4); // Data + CRC
  memset(corruptedData.data(), 0xEE, 100);     // Same data as before
  // Corrupt the CRC
  corruptedData[100] = 0xFF;
  corruptedData[101] = 0xFF;
  corruptedData[102] = 0xFF;
  corruptedData[103] = 0xFF;
  ctrlParam.data = corruptedData;

  // Read the block - this should trigger CRC failure and search for valid data
  uint8_t readData[100];
  ret = Fee_Read(1, 0, readData, sizeof(readData));
  ASSERT_EQ(E_OK, ret);
  Schedule();

  for (int i = 0; i < 100; i++) {
    ASSERT_EQ(0xAA, readData[i]) << "data mismatch at " << i;
  }

  // Run schedule again to complete the search
  Schedule();

  // The search should find the ROM data
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;

  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  // Reset mock to return success for subsequent reads
  ctrlParam.Reset();
  ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_DATA;
  ctrlParam.masks = {true, false, true};
  ctrlParam.data = corruptedData;

  // Read the block - this should trigger CRC failure and search for valid data
  ret = Fee_Read(1, 0, readData, sizeof(readData));
  ASSERT_EQ(E_OK, ret);
  auto status = Fee_GetStatus();
  bool bInject = false;
  while (MEMIF_IDLE != status) {
    Fee_MainFunction();
    Fls_MainFunction();
    status = Fee_GetStatus();
    if ((false == bInject) && (Fee_Factory.context->nodeId == FEE_NODE_READ_SEARCH_NEXT)) {
      bInject = true;
      /* to cover Fee_Read_SearchNext_Error */
      ctrlParam.Reset();
      ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
      ctrlParam.masks = {true};
      ctrlParam.ret = E_NOT_OK;
    }
  }

  for (int i = 0; i < 100; i++) {
    ASSERT_EQ(0xBB, readData[i]) << "data mismatch at " << i;
  }

  ctrlParam.Reset();
  ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_DATA;
  ctrlParam.data = corruptedData;

  ret = Fee_Read(1, 0, readData, sizeof(readData));
  ASSERT_EQ(E_OK, ret);

  Schedule();
  /* default ROM data */
  for (int i = 0; i < 100; i++) {
    ASSERT_EQ(0x0, readData[i]) << "data mismatch at " << i;
  }
}

TEST_F(FeeTest, initWithInvalidBankInfo) {
  // This test case is designed to cover Fee_Init_GetWorkingBank_Main function
  // by creating a scenario with invalid bank info

  // Create a bank with invalid info
  Fee_BankAdminType bankAdmin;
  memset(&bankAdmin, 0xFF, sizeof(bankAdmin));

  // Set valid magic number but invalid info
  bankAdmin.HeaderMagic.MagicNumber = FEE_MAGIC_NUMBER;
  bankAdmin.HeaderMagic.InvMagicNumber = (uint32_t)~FEE_MAGIC_NUMBER;
  bankAdmin.Info.Number = 0;
  bankAdmin.Info.InvNumber = 1;                         // Invalid inverse number
  bankAdmin.Status.FullMagic = FEE_BANK_NOT_FULL_MAGIC; // Not full

  // Write the invalid bank admin
  uint32_t bankAddress = 0 * DEFAULT_BLOCK_SIZE;
  FlsAc_MemWrite(bankAddress, (uint8_t *)&bankAdmin, sizeof(bankAdmin));

  // Initialize with default configuration
  Initialize(DEFAULT_NUM_BLOCKS, DEFAULT_MIN_SIZE, DEFAULT_MAX_SIZE, DEFAULT_NUM_BANKS,
             DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);

  // The initialization should handle the invalid bank info
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  Fls_AcMockCtrlParamType &eraseCtrl = FlsAc_GetMockCtrlParam(FLS_AC_ERASE);
  ASSERT_EQ(DEFAULT_NUM_BANKS * DEFAULT_BLOCK_SIZE / Fls_Config.MaxEraseNormalMode,
            eraseCtrl.history.size());
}

TEST_F(FeeTest, initWithTwoBanksNoFull) {
  // This test case is designed to cover Fee_Init_GetWorkingBank_Main function
  // by creating a scenario with 2 banks having data but no one is full

  // Manually set up the configuration
  uint32_t blockSize = DEFAULT_BLOCK_SIZE;
  uint16_t numBanks = DEFAULT_NUM_BANKS;

  // Erase all memory first
  FlsAc_Memset(0, 0, numBanks * blockSize);

  // Setup configuration
  SetupConfig(DEFAULT_NUM_BLOCKS, DEFAULT_MIN_SIZE, DEFAULT_MAX_SIZE, numBanks, blockSize,
              TEST_SECTOR_SIZE);

  // Write valid bank admin structures to both banks with non-erased blocks
  for (uint32_t i = 0; i < numBanks; i++) {
    uint32_t bankAddress = i * blockSize;

    // Create a valid bank admin structure
    Fee_BankAdminType bankAdmin;
    memset(&bankAdmin, 0, sizeof(bankAdmin));

    // Set valid magic number
    bankAdmin.HeaderMagic.MagicNumber = FEE_MAGIC_NUMBER;
    bankAdmin.HeaderMagic.InvMagicNumber = ~FEE_MAGIC_NUMBER;

    // Set bank info
    bankAdmin.Info.Number = i;
    bankAdmin.Info.InvNumber = ~i;

    // Set status as not full
    bankAdmin.Status.FullMagic = FEE_BANK_NOT_FULL_MAGIC;

    // Write non-erased data to the blocks area
    memset(bankAdmin.Blocks, 0xAA, sizeof(bankAdmin.Blocks));

    // Write the bank admin to flash
    FlsAc_MemWrite(bankAddress, (uint8_t *)&bankAdmin, sizeof(bankAdmin));
  }

  // Power on (which calls Fee_Init)
  PowerOn();

  // Run the main functions to trigger the panic
  Schedule();

  // The initialization should detect the impossible case and trigger panic
  ASSERT_EQ(lResult, T_FEE_RESULT_PANIC);
  ASSERT_EQ(lFault, FEE_FAULT_NO_BANK_IS_FULL);
}

TEST_F(FeeTest, initWithBackupProcess) {
  // This test case is designed to cover backup-related functions
  // by creating a scenario that triggers the backup process during initialization
  // with 10 blocks of size 100, writing different values to each block,
  // then marking bank 0 as full and verifying backup to bank 1

  Fee_AdminInfoType adminInfo;
  Std_ReturnType ret = E_OK;
  uint8_t dataW[10][100];
  uint8_t dataR[10][100];
  uint32_t i;

  // Initialize with 10 blocks, each with size 100
  Initialize(10, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  uint32_t maxWrites =
    (DEFAULT_BLOCK_SIZE - sizeof(Fee_BankAdminType)) / FEE_BLOCK_ADMIN_AND_DATA_SIZE(100) - 1;

  for (i = 0; i < maxWrites; i++) {
    uint16_t blockId = (i % 10) + 1;
    FillRandomData(dataW[blockId - 1], 100);
    ret = Fee_Write(blockId, dataW[blockId - 1]);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;
    ASLOG(TEST,
          ("Write Block %d data: %s\n", blockId, BytesToString(dataW[blockId - 1], 100).c_str()));
  }

  Fee_GetAdminInfo(&adminInfo);
  ASSERT_EQ(adminInfo.CurWorkingBank, 0);

  PowerOff();

  // Now use FlsAc_MemRead to read bank0 admin data and mark it as full
  uint32_t bank0Address = Fee_Banks[0].LowAddress;
  Fee_BankAdminType bankAdmin0;

  // Read the current bank admin from flash
  FlsAc_MemRead(bank0Address, (uint8_t *)&bankAdmin0, sizeof(bankAdmin0));

  // Mark the bank as full by setting FullMagic to FEE_BANK_FULL_MAGIC
  bankAdmin0.Status.FullMagic = FEE_BANK_FULL_MAGIC;

  // Write the modified bank admin back to flash
  FlsAc_MemWrite(bank0Address, (uint8_t *)&bankAdmin0, sizeof(bankAdmin0));

  uint32_t bank1Address = Fee_Banks[1].LowAddress;
  Fee_BankAdminType bankAdmin1;

  // Read the current bank admin from flash
  FlsAc_MemRead(bank1Address, (uint8_t *)&bankAdmin1, sizeof(bankAdmin1));

  // Mark the bank as full by setting FullMagic to FEE_BANK_FULL_MAGIC
  memcpy(bankAdmin1.Blocks, bankAdmin0.Blocks, sizeof(bankAdmin1.Blocks));

  // Write the modified bank admin back to flash
  FlsAc_MemWrite(bank1Address, (uint8_t *)&bankAdmin1, sizeof(bankAdmin1));

  Fee_Config.MaxDataSize = 500; /* increase max data size to trigger back up during Init */

  // Power on - this should trigger the backup process
  PowerOn();

  // Run the main functions to trigger the backup
  Schedule();

  // Get admin info and verify CurWorkingBank is 1
  Fee_GetAdminInfo(&adminInfo);
  ASSERT_EQ(adminInfo.CurWorkingBank, 1);

  // Read back and verify all blocks match what was written before
  for (i = 0; i < 10; i++) {
    memset(dataR[i], 0, 100);
    ret = Fee_Read(i + 1, 0, dataR[i], 100);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;
    ASLOG(TEST, ("Read Block %d data: %s\n", i + 1, BytesToString(dataR[i], 100).c_str()));
    ASSERT_EQ(0, memcmp(dataW[i], dataR[i], 100))
      << "Block " << i + 1 << " data mismatch: " << BytesToString(dataR[i], 100)
      << " != " << BytesToString(dataW[i], 100);
  }
}

TEST_F(FeeTest, initWithInvalidBlock) {
  // This test case is designed to cover Fee_SearchFreeSpace_Analyze

  Std_ReturnType ret = E_OK;
  uint8_t dataW[2][100];
  uint8_t dataR[100];
  // Initialize with 10 blocks, each with size 100
  Initialize(10, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  for (int i = 0; i < 2; i++) {
    FillRandomData(dataW[i], 100);
    ret = Fee_Write(1, dataW[i]);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;

    ASLOG(TEST, ("Write Block 1 data: %s\n", BytesToString(dataW[i], 100).c_str()));
  }

  uint32_t block1Address = Fee_Banks[0].LowAddress + __offsetof(Fee_BankAdminType, Blocks) +
                           FEE_ALIGNED(sizeof(Fee_BlockType));
  Fee_BlockType block1;

  /* corrupt crc of block 1 */
  FlsAc_MemRead(block1Address, (uint8_t *)&block1, sizeof(block1));
  block1.Crc += 1;
  ModifyBlockAndTest(1, block1Address, block1, dataW[0], 100);

  /* corrupt block number */
  memset(dataR, 0, 100);
  block1.Crc -= 1;
  block1.BlockNumber += 1;
  ModifyBlockAndTest(1, block1Address, block1, dataW[0], 100);

  /* invalid block number */
  memset(dataR, 0, 100);
  block1.BlockNumber = 1234;
  UpdateBlockCRC(block1);
  ModifyBlockAndTest(1, block1Address, block1, dataW[0], 100);

  /* invalid block number 0 */
  memset(dataR, 0, 100);
  block1.BlockNumber = 0;
  UpdateBlockCRC(block1);
  ModifyBlockAndTest(1, block1Address, block1, dataW[0], 100);

  /* invalid block size */
  memset(dataR, 0, 100);
  block1.BlockNumber = 1;
  block1.BlockSize = 200;
  UpdateBlockCRC(block1);
  ModifyBlockAndTest(1, block1Address, block1, dataW[0], 100);

  /* invalid address */
  memset(dataR, 0, 100);
  block1.BlockNumber = 1;
  block1.BlockSize = 100;
  block1.Address = 0x10000000;
  UpdateBlockCRC(block1);
  ModifyBlockAndTest(1, block1Address, block1, dataW[0], 100);

  uint32_t maxBlockAdmins =
    (Fee_Banks[0].HighAddress - Fee_Banks[0].LowAddress - FEE_BLOCK_ADMIN_AND_DATA_SIZE(100)) /
      FEE_ALIGNED(sizeof(Fee_BlockType)) -
    1;
  for (uint32_t i = 0; i < maxBlockAdmins; i++) {
    block1.Address = 0x10000000 + i;
    UpdateBlockCRC(block1);
    uint32_t blockAddress = block1Address + i * FEE_ALIGNED(sizeof(Fee_BlockType));
    FlsAc_MemWrite(blockAddress, (uint8_t *)&block1, sizeof(block1));
  }

  ReadAndVerify(1, dataW[0], 100);

  Fee_AdminInfoType adminInfo;
  Fee_GetAdminInfo(&adminInfo);
  ASSERT_EQ(adminInfo.CurWorkingBank, 1);

  block1Address = Fee_Banks[1].LowAddress + __offsetof(Fee_BankAdminType, Blocks) +
                  FEE_ALIGNED(sizeof(Fee_BlockType));
  maxBlockAdmins =
    (Fee_Banks[1].HighAddress - Fee_Banks[1].LowAddress) / FEE_ALIGNED(sizeof(Fee_BlockType)) - 1;
  for (uint32_t i = 0; i < maxBlockAdmins; i++) {
    block1.Address = 0x20000000 + i;
    block1.BlockSize = 0x1000;
    UpdateBlockCRC(block1);
    uint32_t blockAddress = block1Address + i * FEE_ALIGNED(sizeof(Fee_BlockType));
    FlsAc_MemWrite(blockAddress, (uint8_t *)&block1, sizeof(block1));
  }

  memset(dataW[1], 0, 100);
  ReadAndVerify(1, dataW[1], 100);

  Fee_GetAdminInfo(&adminInfo);
  ASSERT_EQ(adminInfo.CurWorkingBank, 0);

  for (int i = 0; i < 2; i++) {
    FillRandomData(dataW[i], 100);
    ret = Fee_Write(1, dataW[i]);
    ASSERT_EQ(E_OK, ret);
    Schedule();
    ASSERT_EQ(lResult, T_FEE_RESULT_OK);
    lResult = T_FEE_RESULT_UNKNOWN;

    ASLOG(TEST, ("Write Block 1 data: %s\n", BytesToString(dataW[i], 100).c_str()));
  }

  block1Address = Fee_Banks[0].LowAddress + __offsetof(Fee_BankAdminType, Blocks) +
                  FEE_ALIGNED(sizeof(Fee_BlockType));
  maxBlockAdmins =
    (Fee_Banks[0].HighAddress - Fee_Banks[0].LowAddress) / FEE_ALIGNED(sizeof(Fee_BlockType)) - 1;
  for (uint32_t i = 0; i < maxBlockAdmins; i++) {
    block1.Address = 0x20000000 + i;
    block1.BlockSize = 0xFFFF;
    UpdateBlockCRC(block1);
    uint32_t blockAddress = block1Address + i * FEE_ALIGNED(sizeof(Fee_BlockType));
    FlsAc_MemWrite(blockAddress, (uint8_t *)&block1, sizeof(block1));
  }

  memset(dataW[1], 0, 100);
  ReadAndVerify(1, dataW[1], 100);

  Fee_GetAdminInfo(&adminInfo);
  ASSERT_EQ(adminInfo.CurWorkingBank, 1);
}

#ifdef FEE_USE_BLANK_CHECK
TEST_F(FeeTest, initWithBlankBankInfo) {
  // This test case is designed to cover Fee_Init_BlankCheckInfo_End
  // by creating a bank with valid magic but blank info, which should trigger the end path

  Std_ReturnType ret;
  uint8_t dataW[100];
  // Setup configuration
  Initialize(DEFAULT_NUM_BLOCKS, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);
  FillRandomData(dataW, 100);
  ret = Fee_Write(1, dataW);
  ASSERT_EQ(E_OK, ret);
  Schedule();
  ASSERT_EQ(lResult, T_FEE_RESULT_OK);
  lResult = T_FEE_RESULT_UNKNOWN;
  PowerOff();

  // Set up mock to return OK for Fls_BlankCheck on info area (simulating blank)
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_BLANK_CHECK);
  ctrlParam.Reset();
  ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
  ctrlParam.masks = {true};
  ctrlParam.ret = E_OK; // Return OK to simulate blank area

  // Power on - this should trigger the blank check end path
  PowerOn();

  // Run the main functions
  Schedule();

  // Verify the initialization completed successfully
  ASSERT_EQ(MEMIF_IDLE, Fee_GetStatus());

  ReadAndVerify(1, dataW, 100, false);

  // Reset mock
  ctrlParam.Reset();
}
#endif

TEST_F(FeeTest, initReadBackAdminFailed) {
  // This test case is designed to cover Fee_Init_ReadBankAdmin_Error
  Fls_AcMockCtrlParamType &ctrlParam = FlsAc_GetMockCtrlParam(FLS_AC_READ);
  ctrlParam.Reset();
  ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
  ctrlParam.masks = {true, true};
  ctrlParam.ret = E_NOT_OK;

  Initialize(DEFAULT_NUM_BLOCKS, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);

  ASSERT_EQ(T_FEE_RESULT_PANIC, lResult);

  PowerOff();
  PowerOn();

  Fee_Config.MaxJobRetry = 3;
  ctrlParam.Reset();
  ctrlParam.mockCtrl = FLS_AC_MOCK_CTRL_RETURN;
  ctrlParam.masks = {true, true, true};
  ctrlParam.ret = E_NOT_OK;

  Schedule();

  ASSERT_EQ(T_FEE_RESULT_UNKNOWN, lResult);
}

TEST_F(FeeTest, initCheckBankMagicError) {
  // This test case is designed to cover Fee_Init_CheckBankMagic_Error
  // by injecting a write error during init process
  TestInitErrorInjection(FLS_AC_WRITE, FEE_NODE_INIT_CHECK_BANK_MAGIC, "Init_CheckBankMagic");
}

TEST_F(FeeTest, initEraseInvalidBankError) {
  // This test case is designed to cover Fee_Init_EraseInvalidBank_Error
  // by injecting an erase error during init process
  TestInitErrorInjection(FLS_AC_ERASE, FEE_NODE_INIT_ERASE_INVALID_BANK, "Init_EraseInvalidBank");
}

TEST_F(FeeTest, initBlankCheckInfoError) {
  // This test case is designed to cover Fee_Init_BlankCheckInfo_Error
  // by injecting a blank check error during init process
  // Note: Blank check errors during init are expected and should not cause a panic
  // Setup configuration
  SetupConfig(10, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);

  Fee_Config.MaxJobRetry = 3;

  // Create an invalid bank admin structure to force the init process to fix it
  Fee_BankAdminType bankAdmin;
  memset(&bankAdmin, 0, sizeof(bankAdmin));
  // Set invalid magic number to force init to fix it
  bankAdmin.HeaderMagic.MagicNumber = 0xDEADBEEF;
  bankAdmin.HeaderMagic.InvMagicNumber = 0xDEADBEEF;
  bankAdmin.Info.Number = 0;
  bankAdmin.Info.InvNumber = ~0;
  bankAdmin.Status.FullMagic = FEE_BANK_NOT_FULL_MAGIC;

  // Write the invalid bank admin to both banks
  for (uint32_t i = 0; i < DEFAULT_NUM_BANKS; i++) {
    uint32_t bankAddress = i * DEFAULT_BLOCK_SIZE;
    FlsAc_MemWrite(bankAddress, (uint8_t *)&bankAdmin, sizeof(bankAdmin));
  }

  // Power on to trigger init process
  PowerOn();

  // Run main functions to get into the init process
  MemIf_StatusType status = Fee_GetStatus();
  ErrorInjector ej1(FLS_AC_BLANK_CHECK, FEE_MACHINE_INIT, 1, "Init_BlankCheckInfo");
  while (MEMIF_IDLE != status) {
    Fee_MainFunction();
    // Inject error before each main function call
    ej1.InjectError();
    Fls_MainFunction();
    // Call Fee_MainFunction again to process the error event
    Fee_MainFunction();
    status = Fee_GetStatus();
  }

  // Blank check errors during init should not cause a panic
  ASSERT_NE(lResult, T_FEE_RESULT_PANIC);

  PowerOff();
  PowerOn();

  status = Fee_GetStatus();
  ErrorInjector ej2(FLS_AC_BLANK_CHECK, FEE_MACHINE_INIT, 1, "Init_BlankCheckInfo");
  while (MEMIF_IDLE != status) {
    Fee_MainFunction();
    // Inject error before each main function call
    ej2.InjectError(1);
    Fls_MainFunction();
    // Call Fee_MainFunction again to process the error event
    Fee_MainFunction();
    status = Fee_GetStatus();
  }

  // Blank check errors during init should not cause a panic
  ASSERT_NE(lResult, T_FEE_RESULT_PANIC);
}

TEST_F(FeeTest, initBlankCheckBlockError) {
  // This test case is designed to cover Fee_Init_BlankCheckBlock_Error
  // by injecting a blank check error during init process
  // Note: Blank check errors during init are expected and should not cause a panic
  SetupConfig(10, 100, 100, DEFAULT_NUM_BANKS, DEFAULT_BLOCK_SIZE, TEST_SECTOR_SIZE);

  Fee_Config.MaxJobRetry = 3;

  // Create an invalid bank admin structure to force the init process to fix it
  Fee_BankAdminType bankAdmin;
  memset(&bankAdmin, 0, sizeof(bankAdmin));
  // Set invalid magic number to force init to fix it
  bankAdmin.HeaderMagic.MagicNumber = 0xDEADBEEF;
  bankAdmin.HeaderMagic.InvMagicNumber = 0xDEADBEEF;
  bankAdmin.Info.Number = 0;
  bankAdmin.Info.InvNumber = ~0;
  bankAdmin.Status.FullMagic = FEE_BANK_NOT_FULL_MAGIC;

  // Write the invalid bank admin to both banks
  for (uint32_t i = 0; i < DEFAULT_NUM_BANKS; i++) {
    uint32_t bankAddress = i * DEFAULT_BLOCK_SIZE;
    FlsAc_MemWrite(bankAddress, (uint8_t *)&bankAdmin, sizeof(bankAdmin));
  }

  // Power on to trigger init process
  PowerOn();

  // Run main functions to get into the init process
  MemIf_StatusType status = Fee_GetStatus();
  ErrorInjector ej1(FLS_AC_BLANK_CHECK, FEE_MACHINE_INIT, 2, "Init_BlankCheckBlock");
  while (MEMIF_IDLE != status) {
    Fee_MainFunction();
    // Inject error before each main function call
    ej1.InjectError();
    Fls_MainFunction();
    // Call Fee_MainFunction again to process the error event
    Fee_MainFunction();
    status = Fee_GetStatus();
  }

  // Blank check errors during init should not cause a panic
  ASSERT_NE(lResult, T_FEE_RESULT_PANIC);

  PowerOff();
  PowerOn();

  status = Fee_GetStatus();
  ErrorInjector ej2(FLS_AC_BLANK_CHECK, FEE_MACHINE_INIT, 2, "Init_BlankCheckBlock");
  while (MEMIF_IDLE != status) {
    Fee_MainFunction();
    // Inject error before each main function call
    ej2.InjectError(1);
    Fls_MainFunction();
    // Call Fee_MainFunction again to process the error event
    Fee_MainFunction();
    status = Fee_GetStatus();
  }

  // Blank check errors during init should not cause a panic
  ASSERT_NE(lResult, T_FEE_RESULT_PANIC);
}

TEST_F(FeeTest, initCheckBankInfoError) {
  // This test case is designed to cover Fee_Init_CheckBankInfo_Error
  // by injecting a write error during init process
  TestInitErrorInjection(FLS_AC_WRITE, FEE_NODE_INIT_CHECK_BANK_INFO, "Init_CheckBankInfo");
}

TEST_F(FeeTest, initSearchFreeSpaceError) {
  // This test case is designed to cover Fee_Init_SearchFreeSpace_Error
  // by injecting a read error during init process
  TestInitErrorInjection(FLS_AC_READ, FEE_NODE_INIT_SEARCH_FREE_SPACE, "Init_SearchFreeSpace");
}

TEST_F(FeeTest, backupCopyAdminError) {
  // This test case is designed to cover Fee_Backup_CopyAdmin_Error
  // by injecting a write error during backup process
  TestBackupErrorInjection(FLS_AC_WRITE, FEE_NODE_BACKUP_COPY_ADMIN, "Backup_CopyAdmin");
}

TEST_F(FeeTest, backupCopyDataError) {
  // This test case is designed to cover Fee_Backup_CopyData_Error
  // by injecting a write error during backup process
  TestBackupErrorInjection(FLS_AC_WRITE, FEE_NODE_BACKUP_COPY_DATA, "Backup_CopyData");
}

TEST_F(FeeTest, backupCopyReadDataError) {
  // This test case is designed to cover Fee_Backup_CopyReadData_Error
  // by injecting a read error during backup process
  TestBackupErrorInjection(FLS_AC_READ, FEE_NODE_BACKUP_COPY_READ_DATA, "Backup_CopyReadData");
}

TEST_F(FeeTest, backupEnsureFullError) {
  // This test case is designed to cover Fee_Backup_EnsureFull_Error
  // by injecting a write error during backup process
  TestBackupErrorInjection(FLS_AC_WRITE, FEE_NODE_BACKUP_ENSURE_FULL, "Backup_EnsureFull");
}

TEST_F(FeeTest, backupReadNextBankAdminError) {
  // This test case is designed to cover Fee_Backup_ReadNextBankAdmin_Error
  // by injecting a read error during backup process
  TestBackupErrorInjection(FLS_AC_READ, FEE_NODE_BACKUP_READ_NEXT_BANK_ADMIN,
                           "Backup_ReadNextBankAdmin");
}

TEST_F(FeeTest, backupEraseBankError) {
  // This test case is designed to cover Fee_Backup_EraseBank_Error
  // by injecting an erase error during backup process
  TestBackupErrorInjection(FLS_AC_ERASE, FEE_NODE_BACKUP_ERASE_BANK, "Backup_EraseBank");
}

TEST_F(FeeTest, backupSetBankAdminError) {
  // This test case is designed to cover Fee_Backup_SetBankAdmin_Error
  // by injecting a write error during backup process
  TestBackupErrorInjection(FLS_AC_WRITE, FEE_NODE_BACKUP_SET_BANK_ADMIN, "Backup_SetBankAdmin");
}

TEST_F(FeeTest, backupSearchNextDataError) {
  // This test case is designed to cover Fee_Backup_SearchNextData_Error
  // by injecting a read error during backup process
  TestBackupErrorInjection(FLS_AC_READ, FEE_NODE_BACKUP_SEARCH_NEXT_DATA, "Backup_SearchNextData");
}

TEST_F(FeeTest, backupEraseNextBankError) {
  // This test case is designed to cover Fee_Backup_EraseNextBank_Error
  // by injecting an erase error during backup process
  TestBackupErrorInjection(FLS_AC_ERASE, FEE_NODE_BACKUP_READ_ADMIN, "Backup_EraseNextBank");
}

TEST_F(FeeTest, backupSetNextBankAdminError) {
  // This test case is designed to cover Fee_Backup_SetNextBankAdmin_Error
  // by injecting a write error during backup process
  TestBackupErrorInjection(FLS_AC_WRITE, FEE_NODE_BACKUP_SET_NEXT_BANK_ADMIN,
                           "Backup_SetNextBankAdmin");
}

TEST_F(FeeTest, backupReadAdminError) {
  // This test case is designed to cover Fee_Backup_ReadAdmin_Error
  // by injecting a read error during backup process
  TestBackupErrorInjection(FLS_AC_READ, FEE_NODE_BACKUP_READ_ADMIN, "Backup_ReadAdmin");
}

int main(int argc, char **argv) {
  Log::SetName("Fee");
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
