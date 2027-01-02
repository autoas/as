/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <gtest/gtest.h>

#include <cstring>

#include "Std_Debug.h"
#include "Std_Types.h"
#include "Dem.h"
#include "Dcm.h"
#include "Det.h"

#include "Log.hpp"

using namespace as;

/* Dem_Priv.h declares C types (Dem_ConfigType) and the generated config
 * instance used to inspect internals (e.g. the occurrence-order queues) */
extern "C" {
#include "Dem_Priv.h"
#include "NvM.h"
/* NvM_Cfg.h first: it defines NVM_BLOCK_USE_CRC which adds the ROM default
 * pointer to NvM_BlockDescriptorType */
#include "NvM_Cfg.h"
#undef DET_THIS_MODULE_ID
#include "NvM_Priv.h"

/* implemented in Dem_Test.c (part of the Dem library), declared in the
 * generated Dem_Cfg.c */
Std_ReturnType Dem_TestStart(const uint8_t *dataIn, Dcm_OpStatusType opStatus, uint8_t *dataOut,
                             uint16_t *currentDataLength, Dcm_NegativeResponseCodeType *errorCode);

/* generated Dem_Cfg.c: the module configuration, Dem.c uses &Dem_Config as
 * DEM_CONFIG (non post-build build) */
extern CONSTANT(Dem_ConfigType, DEM_CONST) Dem_Config;

/* generated NvM_Cfg.c defines the Ram instances, Dem operates on them
 * directly, NvM only persists the content (stubbed below) */
extern Dem_NvmDtcFailedOrderQueueType Dem_NvmDtcFailedOrderQueue_Ram;
extern Dem_NvmDtcConfirmedOrderQueueType Dem_NvmDtcConfirmedOrderQueue_Ram;

/* the freeze frame / extended data record Ram slots, used to inject an
 * invalid (out of range) DTC id for the displacement tests */
extern Dem_NvmPrimaryFreezeFrameRecordType Dem_NvmPrimaryFreezeFrameRecord0_Ram;
extern Dem_NvmPrimaryFreezeFrameRecordType Dem_NvmPrimaryFreezeFrameRecord1_Ram;
extern Dem_NvmPrimaryExtendedDataRecordType Dem_NvmPrimaryExtendedDataRecord0_Ram;
extern Dem_NvmPrimaryExtendedDataRecordType Dem_NvmPrimaryExtendedDataRecord1_Ram;

/* generated NvM_Cfg.c: the NvM configuration holding the Ram block
 * descriptors and their ROM defaults */
extern CONSTANT(NvM_ConfigType, NVM_CONST) NvM_Config;

/* extended data getters generated in Dem_Cfg.c, called directly to cover
 * their parameter validation branches */
Std_ReturnType Dem_EXTD_GetFaultOccurrenceCounter(Dem_DtcIdType dtcId, uint8_t *data,
                                                  Dem_DTCOriginType dtcOrigin);
Std_ReturnType Dem_EXTD_GetAgingCounter(Dem_DtcIdType dtcId, uint8_t *data,
                                        Dem_DTCOriginType dtcOrigin);
Std_ReturnType Dem_EXTD_GetAgedCounter(Dem_DtcIdType dtcId, uint8_t *data,
                                       Dem_DTCOriginType dtcOrigin);
}

/* mirror of the Dem.c internal DEM_CONFIG macro for the test readouts */
#define TEST_DEM_CONFIG (&Dem_Config)

/* ================================ [ MACROS    ] ============================================== */
#define AS_LOG_TEST 0

/* DTC number and DtcId (index in the Dem.json "DTCs" array) of the DTCs the
 * tests check. The array also holds ExampleError3, DTC0 and DTC4, those are
 * only used through their DEM_EVENT_ID_xxx */
#define DTC_NUMBER_EXAMPLE_DTC 0x000001u
#define DTC_NUMBER_EXAMPLE_ERROR2 0x000002u
#define DTC_NUMBER_DTC1 0x112201u
#define DTC_NUMBER_DTC2 0x112202u
#define DTC_NUMBER_DTC3 0x112203u
#define DTC_NUMBER_DTC_COMB0 0x112205u

#define DTCID_DTC1 4u
#define DTCID_DTC2 5u
#define DTCID_DTC3 6u
#define DTCID_DTC_COMB0 8u

/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static bool g_ffdFail = false; /* force the freeze frame data getter to fail */
static int g_nvmWriteCount = 0;
static bool g_nvmWriteFail = false;
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */
extern "C" {
Std_ReturnType NvM_WriteBlock(NvM_BlockIdType BlockId, const void *NvM_SrcPtr) {
  (void)BlockId;
  (void)NvM_SrcPtr;
  g_nvmWriteCount++;
  return (true == g_nvmWriteFail) ? E_NOT_OK : E_OK;
}

/* freeze frame data getters, generated Dem_Cfg.c declares them */
Std_ReturnType Dem_FFD_GetBattery(Dem_EventIdType EventId, uint8_t *data,
                                  Dem_DTCOriginType DTCOrigin) {
  (void)EventId;
  (void)DTCOrigin;
  if (true == g_ffdFail) {
    return E_NOT_OK;
  }
  data[0] = 0x0B;
  data[1] = 0xB8; /* 3000 mV */
  return E_OK;
}

Std_ReturnType Dem_FFD_GetVehileSpeed(Dem_EventIdType EventId, uint8_t *data,
                                      Dem_DTCOriginType DTCOrigin) {
  (void)EventId;
  (void)DTCOrigin;
  data[0] = 0x00;
  data[1] = 0x64; /* 100 km/h */
  return E_OK;
}

Std_ReturnType Dem_FFD_GetEngineSpeed(Dem_EventIdType EventId, uint8_t *data,
                                      Dem_DTCOriginType DTCOrigin) {
  (void)EventId;
  (void)DTCOrigin;
  data[0] = 0x0E;
  data[1] = 0x20; /* 3616 r/min */
  return E_OK;
}

Std_ReturnType Dem_FFD_GetTime(Dem_EventIdType EventId, uint8_t *data,
                               Dem_DTCOriginType DTCOrigin) {
  (void)EventId;
  (void)DTCOrigin;
  data[0] = 26; /* year */
  data[1] = 11; /* month */
  data[2] = 24; /* day */
  data[3] = 9;  /* hour */
  data[4] = 0;  /* minute */
  data[5] = 0;  /* second */
  return E_OK;
}
}

/* restore the fresh-flash content of every NvM Ram block from its ROM
 * default, exactly what the NvM initial readout does on a real ECU */
static void NvM_RamInit(void) {
  for (uint16_t i = 0; i < NvM_Config.NumOfBlocks; i++) {
    const NvM_BlockDescriptorType *blk = &NvM_Config.Blocks[i];
    memcpy(blk->RamBlockDataAddress, blk->Rom, blk->NvBlockLength);
  }
}

class DemTest : public ::testing::Test {
public:
  void SetUp() override {
    /* reset the persisted NvM content: in a real ECU a fresh flash would
     * provide this state through the NvM initial readout */
    NvM_RamInit();
    g_ffdFail = false;
    g_nvmWriteCount = 0;
    g_nvmWriteFail = false;
    Dem_Init(NULL);
    /* all events are referenced to the ignition operation cycle, it must be
     * started before any event status can be reported */
    ASSERT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                               DEM_OPERATION_CYCLE_STARTED));
  }

  void TearDown() override {
  }

  /* assert the DTC level UDS status via the filter readout */
  void ExpectDtcStatus(uint32_t dtcNumber, uint8_t expectedStatus) {
    uint32_t dtc;
    uint8_t status;
    ASSERT_EQ(E_OK, Dem_SetDTCFilter(0, 0xFF, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY,
                                     FALSE, 0, FALSE));
    while (E_OK == Dem_GetNextFilteredDTC(0, &dtc, &status)) {
      if (dtc == dtcNumber) {
        ASSERT_EQ(expectedStatus, status & 0x7F) << "DTC " << std::hex << dtcNumber;
        return;
      }
    }
    FAIL() << "DTC " << std::hex << dtcNumber << " not found in filter result";
  }

  /* one aging qualifying cycle: pass clears TNCTOC of this cycle, stop ages the
   * DTC (AgingCounter++), start re-arms TNCTOC for the next cycle. Note: the
   * first stop after a failure is skipped because TFTOC is only cleared by the
   * cycle start, so a full aging needs 6 calls of this helper */
  void AgeOneCycle(Dem_EventIdType eventId) {
    EXPECT_EQ(E_OK, Dem_SetEventStatus(eventId, DEM_EVENT_STATUS_PASSED));
    EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                               DEM_OPERATION_CYCLE_STOPPED));
    EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                               DEM_OPERATION_CYCLE_STARTED));
  }
};

/* ================================ [ TESTS ] ============================================== */

/* ========================================================================
 * COVERAGE TARGET: Dem_GetVersionInfo
 * Purpose: verify the version information is filled correctly
 * ======================================================================== */
TEST_F(DemTest, GetVersionInfo) {
  Std_VersionInfoType version;
  Dem_GetVersionInfo(&version);
  EXPECT_EQ(STD_VENDOR_ID_AS, version.VendorId);
  EXPECT_EQ(MODULE_ID_DEM, version.ModuleId);
  EXPECT_EQ(4, version.SwMajorVersion);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetEventUdsStatus - valid and invalid event id
 * Line: 1688 | Branch: DET_VALIDATE(eventId < NumOfEvents)
 * Purpose: the initial event status is 0x50 (TNCSLC|TNCTOC) restored from
 *          NvM; an out-of-range event id is rejected
 * ======================================================================== */
TEST_F(DemTest, GetEventUdsStatus) {
  Dem_UdsStatusByteType status = 0;
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TNCSLC | DEM_UDS_STATUS_TNCTOC, status);

  EXPECT_EQ(E_NOT_OK, Dem_GetEventUdsStatus(TEST_DEM_CONFIG->NumOfEvents, &status));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetOperationCycleState - start, no-change and invalid
 * cycle id; Dem_RestartOperationCycle - started and stopped cycle
 * Purpose: cover the start/stop dispatch and the parameter validation
 * ======================================================================== */
TEST_F(DemTest, OperationCycleControl) {
  /* already started by SetUp: setting the same state again shall not restart */
  EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                             DEM_OPERATION_CYCLE_STARTED));

  EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                             DEM_OPERATION_CYCLE_STOPPED));
  /* restart while stopped is not allowed */
  EXPECT_EQ(E_NOT_OK, Dem_RestartOperationCycle(DEM_OPERATION_CYCLE_IGNITION));

  EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                             DEM_OPERATION_CYCLE_STARTED));
  /* restart while started: stop + start */
  EXPECT_EQ(E_OK, Dem_RestartOperationCycle(DEM_OPERATION_CYCLE_IGNITION));

  /* invalid cycle id */
  EXPECT_EQ(E_NOT_OK, Dem_SetOperationCycleState(2, DEM_OPERATION_CYCLE_STARTED));
  EXPECT_EQ(E_NOT_OK, Dem_RestartOperationCycle(2));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetEventStatus - report while operation cycle stopped
 * Line: 1649 | Branch: Dem_IsOperationCycleStarted
 * Purpose: event status cannot be reported when its operation cycle is
 *          stopped (@SWS_Dem_00470 related)
 * ======================================================================== */
TEST_F(DemTest, ReportWhileCycleStopped) {
  EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                             DEM_OPERATION_CYCLE_STOPPED));
  EXPECT_EQ(E_NOT_OK,
            Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetEventStatus - invalid event status value
 * Line: 1645 | Branch: DET_VALIDATE(eventStatus <= PREFAILED)
 * Purpose: only PASSED/PREFAILED/FAILED/PREPASSED are valid inputs
 * ======================================================================== */
TEST_F(DemTest, ReportInvalidEventStatus) {
  EXPECT_EQ(E_NOT_OK,
            Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FDC_THRESHOLD_REACHED));
  EXPECT_EQ(E_NOT_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, 0xFF));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetEventStatusDebounce - PREFAILED increments and
 * PREPASSED decrements the debounce counter; Dem_GetFaultDetectionCounter
 * Line: 532-544, 1718-1725 | Branch: counter based debounce + FDC mapping
 * Purpose: verify the debounce counter based algorithm and the linear
 *          mapping to the UDS FDC range -128..127 (@SWS_Dem_00415)
 * ======================================================================== */
TEST_F(DemTest, DebounceCounterAndFDC) {
  sint8_t fdc = 0;
  Dem_UdsStatusByteType status = 0;

  /* FAILED directly jumps the counter to the failed threshold: FDC = 127 */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, &fdc));
  EXPECT_EQ(127, fdc);
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC | DEM_UDS_STATUS_PDTC |
              DEM_UDS_STATUS_TFSLC,
            status);

  /* PASSED directly jumps to the passed threshold: FDC = -128 */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, &fdc));
  EXPECT_EQ(-128, fdc);

  /* PREFAILED steps the counter up from 0 by IncrementStepSize 1, five steps
   * reach counter 5: FDC = (255*15 - 128*20)/20 = 63 */
  for (int i = 0; i < 5; i++) {
    EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREFAILED));
  }
  EXPECT_EQ(E_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, &fdc));
  EXPECT_EQ(63, fdc);
  /* not finally defective yet */
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(0, (status & DEM_UDS_STATUS_TF));

  /* PREPASSED steps the counter down by DecrementStepSize 2: 5 -> 3
   * FDC = (255*13 - 2560)/20 = 37 */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREPASSED));
  EXPECT_EQ(E_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, &fdc));
  EXPECT_EQ(37, fdc);

  /* more PREFAILED reach the failed threshold -> finally defective */
  for (int i = 0; i < 10; i++) {
    EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREFAILED));
  }
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF, (status & DEM_UDS_STATUS_TF));

  /* PREPASSED while still testFailed: counter decreases from 127 downwards,
   * status stays FAILED until the passed threshold is reached (recovery) */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREPASSED));
  EXPECT_EQ(E_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, &fdc));
  EXPECT_EQ(101, fdc); /* counter 10 -> 8 */
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF, (status & DEM_UDS_STATUS_TF));

  /* PREFAILED after healing: JumpUp is enabled with value 0, the counter
   * jumps up to 0 before incrementing: counter 1, FDC = (255*11-2560)/20 = 12 */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREPASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREFAILED));
  EXPECT_EQ(E_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, &fdc));
  EXPECT_EQ(12, fdc);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetEnableCondition - enable/disable and invalid id
 * Line: 2419-2445 | Branch: DEM_USE_ENABLE_CONDITION handling
 * Purpose: an event with an enable condition cannot report until the
 *          condition is fulfilled (@SWS_Dem_00449)
 * ======================================================================== */
TEST_F(DemTest, EnableCondition) {
  /* DTC0 references the enable condition BatteryNormal (id 0), it is not
   * fulfilled initially */
  EXPECT_EQ(E_NOT_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC0, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SetEnableCondition(0, TRUE));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC0, DEM_EVENT_STATUS_FAILED));
  Dem_UdsStatusByteType status = 0;
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_DTC0, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF, (status & DEM_UDS_STATUS_TF));

  /* disable the condition again: further reports of DTC0 are rejected */
  EXPECT_EQ(E_OK, Dem_SetEnableCondition(0, FALSE));
  EXPECT_EQ(E_NOT_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC0, DEM_EVENT_STATUS_FAILED));

  /* invalid condition id */
  EXPECT_EQ(E_NOT_OK, Dem_SetEnableCondition(DEM_NUM_OF_ENABLE_CONDITION, TRUE));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DisableDTCSetting / Dem_EnableDTCSetting
 * Line: 1652 | Branch: demContext.DisableDtcSetting
 * Purpose: while DTC setting is disabled no event status can be reported
 * ======================================================================== */
TEST_F(DemTest, DisableDTCSetting) {
  EXPECT_EQ(E_OK, Dem_DisableDTCSetting(0));
  EXPECT_EQ(E_NOT_OK,
            Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_EnableDTCSetting(0));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_EventUpdateOnFailed + Dem_DtcUpdateOnFailed
 * Line: 1115-1296 | Branch: FOC increment, FF/EE capture on TF edge
 * Purpose: one DTC failure stores TF|TFTOC|PDTC|TFSLC, increments the fault
 *          occurrence counter and captures freeze frame + extended data
 * ======================================================================== */
TEST_F(DemTest, DtcFailureStorage) {
  uint16_t num = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));

  ExpectDtcStatus(DTC_NUMBER_EXAMPLE_DTC,
                  DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC | DEM_UDS_STATUS_PDTC |
                    DEM_UDS_STATUS_TFSLC);

  /* the freeze frame and extended data records have been captured */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(1, num);

  /* one NvM write per changed record: event status, DTC status, FF, EE */
  EXPECT_LT(0, g_nvmWriteCount);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetDTCFilter / Dem_GetNumberOfFilteredDTC /
 * Dem_GetNextFilteredDTC - status mask filtering and list exhaustion
 * Line: 1386-1416 | Branch: Dem_IsFilteredDTC status mask
 * Purpose: verify 0x19 0x13-0x15 style readout with a status availability
 *          mask; status mask 0 reports all DTCs
 * ======================================================================== */
TEST_F(DemTest, FilterByStatusMask) {
  uint32_t dtc;
  uint8_t status;
  uint16_t num = 0;

  /* no failure yet: TF mask matches nothing */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(0, num);
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTC(0, &dtc, &status));

  /* fail two DTCs */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(2, num);

  /* both are reported, then the list is exhausted */
  EXPECT_EQ(E_OK, Dem_GetNextFilteredDTC(0, &dtc, &status));
  EXPECT_EQ(DTC_NUMBER_EXAMPLE_DTC, dtc);
  EXPECT_EQ(E_OK, Dem_GetNextFilteredDTC(0, &dtc, &status));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTC(0, &dtc, &status));

  /* status mask 0 deactivates the status byte filtering: all 9 DTCs */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(9, num);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetNextFilteredDTCAndFDC
 * Line: 1973-2004 | Branch: FDC filter readout
 * Purpose: verify 0x19 0x16 readout returns the DTC and its FDC
 * ======================================================================== */
TEST_F(DemTest, GetNextFilteredDTCAndFDC) {
  uint32_t dtc;
  sint8_t fdc = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNextFilteredDTCAndFDC(0, &dtc, &fdc));
  EXPECT_EQ(DTC_NUMBER_EXAMPLE_DTC, dtc);
  EXPECT_EQ(127, fdc);
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndFDC(0, &dtc, &fdc));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetNextFilteredDTCAndSeverity
 * Line: 2006-2043 | Branch: severity readout
 * Purpose: verify 0x19 0x17-style severity readout (severity is not
 *          configured so 0 is returned)
 * ======================================================================== */
TEST_F(DemTest, GetNextFilteredDTCAndSeverity) {
  uint32_t dtc;
  uint8_t status;
  Dem_DTCSeverityType severity;
  uint8_t functionalUnit;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNextFilteredDTCAndSeverity(0, &dtc, &status, &severity, &functionalUnit));
  EXPECT_EQ(DTC_NUMBER_EXAMPLE_DTC, dtc);
  EXPECT_EQ(DEM_SEVERITY_NO_SEVERITY, severity);
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndSeverity(0, &dtc, &status, &severity,
                                                        &functionalUnit));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_IsFilteredDTC - FilterWithSeverity and
 * FilterForFaultDetectionCounter
 * Line: 1401-1413 | Branch: severity mask and FDC range filter
 * Purpose: cover the two optional filter modes of @SWS_Dem_00208
 * ======================================================================== */
TEST_F(DemTest, FilterWithSeverityAndFDC) {
  uint16_t num = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));

  /* severity filtering: no DTC has a severity configured -> nothing matches */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, TRUE, 0xFF, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(0, num);

  /* FDC filtering: only FDC in 1..0x7E is reported. FAILED gives FDC 127
   * which is out of the range */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE, 0, TRUE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(0, num);

  /* debounce to FDC 63 (counter 5) which is inside the range */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PASSED));
  for (int i = 0; i < 5; i++) {
    EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PREFAILED));
  }
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, TRUE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(1, num);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetDTCFilter with a wrong origin
 * Line: 1967-1969 | Branch: Dem_LookupMemory fails
 * Purpose: readout with an unsupported origin returns DEM_WRONG_DTCORIGIN
 * ======================================================================== */
TEST_F(DemTest, FilterWithWrongOrigin) {
  uint16_t num = 0;
  uint32_t dtc;
  uint8_t status;

  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_OBD_RELEVANT_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_GetNextFilteredDTC(0, &dtc, &status));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetDTCFilter / Dem_GetNumberOfFilteredDTC on the
 * mirror memory
 * Line: 1924 | Branch: Dem_LookupMemory(mirror)
 * Purpose: DTC0-DTC4 and DTC_COMB0 are stored in both memories, the mirror
 *          memory reports the same status
 * ======================================================================== */
TEST_F(DemTest, MirrorMemoryFilter) {
  uint16_t num = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_MIRROR_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFilteredDTC(0, &num));
  EXPECT_EQ(1, num);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetDTCByOccurrenceTime / Dem_GetDTCAndStatusByOccurrenceTime
 * Line: 2056-2122 | Branch: head/tail of both occurrence-order queues
 * Purpose: verify the 0x19 0x0B-0x0E readout of the new occurrence-order
 *          tracking, see doc/EN/Dem.md 3.7
 * ======================================================================== */
TEST_F(DemTest, GetDTCByOccurrenceTime) {
  uint32_t dtc = 0;
  Dem_UdsStatusByteType status = 0;

  /* both queues are empty initially */
  EXPECT_EQ(DEM_NO_SUCH_ELEMENT,
            Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DEM_NO_SUCH_ELEMENT,
            Dem_GetDTCByOccurrenceTime(0, DEM_MOST_REC_DET_CONFIRMED_DTC, &dtc));

  /* fail DTC1, DTC2, DTC3 in this order */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC3, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
  EXPECT_EQ(E_OK, Dem_GetDTCAndStatusByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc, &status));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
  EXPECT_EQ(DEM_UDS_STATUS_TF, (status & DEM_UDS_STATUS_TF));
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_MOST_RECENT_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC3, dtc);

  /* nothing confirmed yet */
  EXPECT_EQ(DEM_NO_SUCH_ELEMENT,
            Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_DET_CONFIRMED_DTC, &dtc));

  /* the queue content matches the reported order */
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DTCID_DTC2, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(DTCID_DTC3, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[2]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[3]);

  /* an unsupported request kind has no queue behind it */
  EXPECT_EQ(E_NOT_OK, Dem_GetDTCByOccurrenceTime(0, (Dem_DTCRequestType)0x99, &dtc));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_FailedOrderQueueInsert - re-failure keeps the first
 * entry position and appends the latest occurrence
 * Line: 187-215 | Branch: already-present handling of the history queue
 * Purpose: D1 F, D2 F, D1 recover, D1 F again -> first failed is still D1
 *          and most recent failed is D1 too (ISO 14229-1 11.3.1.12)
 * ======================================================================== */
TEST_F(DemTest, OccurrenceQueueRefail) {
  uint32_t dtc = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));
  /* DTC1 recovers and fails again */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  /* the history queue keeps every occurrence in time order: DTC1 first and
   * latest, DTC2 in the middle */
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DTCID_DTC2, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[2]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[3]);

  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_MOST_RECENT_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_FailedOrderQueueInsert - the middle entry is erased
 * as soon as it would become a third occurrence of one DTC
 * Line: 187-215 | Branch: the 2-entry-per-DTC invariant
 * Purpose: a DTC never occupies more than 2 slots (first + latest), the
 *          queue can therefore never overflow (doc/EN/Dem.md 3.7)
 * ======================================================================== */
TEST_F(DemTest, OccurrenceQueueMiddleEntryErased) {
  uint32_t dtc = 0;

  /* DTC1 fails three times (with recovery in between so the TF edge
   * happens at DTC level each time) */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  /* DTC3 fails, this pushes the queue beyond the temporary overflow */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC3, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  /* DTC1 keeps exactly 2 entries (first + latest), DTC2 and DTC3 one each */
  int dtc1Count = 0, dtc2Count = 0, dtc3Count = 0;
  for (int i = 0; i < 18; i++) {
    uint16_t id = Dem_NvmDtcFailedOrderQueue_Ram.DtcId[i];
    if (0xFFFF == id) {
      break;
    }
    if (DTCID_DTC1 == id) {
      dtc1Count++;
    } else if (DTCID_DTC2 == id) {
      dtc2Count++;
    } else if (DTCID_DTC3 == id) {
      dtc3Count++;
    }
  }
  EXPECT_EQ(2, dtc1Count);
  EXPECT_EQ(1, dtc2Count);
  EXPECT_EQ(1, dtc3Count);

  /* the first failed answer is stable: DTC1 */
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
  /* the most recent failed answer is the last TF edge: DTC1 */
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_MOST_RECENT_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_ConfirmedOrderQueueAppend
 * Line: 216-232 | Branch: CDTC 0->1 edge appending
 * Purpose: CDTC is set when TestFailedCounter reaches the confirmation
 *          threshold (2): fail, recover, fail again. The confirmed order
 *          queue serves 0x19 0x0C/0x0E
 * ======================================================================== */
TEST_F(DemTest, ConfirmedOrderQueue) {
  uint32_t dtc = 0;

  /* fail DTC1 twice (with recovery, the event debounce counter must be
   * reset by passing) and DTC2 twice */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));

  /* confirmed in order: DTC1 first, DTC2 most recent */
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DTCID_DTC2, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_DET_CONFIRMED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_MOST_REC_DET_CONFIRMED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC2, dtc);

  /* a third TF of DTC1 does not append a second confirmed entry: the CDTC
   * bit is already set so no CDTC 0->1 edge happens */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DTCID_DTC2, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[2]);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DtcOrderQueueRemove on aging completion
 * Line: 421-426 | Branch: @SWS_Dem_00498 queue removal
 * Purpose: when the first failed DTC ages out, the next-in-order becomes
 *          the new first failed DTC automatically
 * ======================================================================== */
TEST_F(DemTest, OccurrenceQueueAgingRemoval) {
  uint32_t dtc = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));

  /* confirm DTC1 so that it can age */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  /* age DTC1 out: AgingCycleCounterThreshold is 5 */
  for (int i = 0; i < 6; i++) {
    AgeOneCycle(DEM_EVENT_ID_DTC1);
  }

  /* DTC1 is aged: CDTC cleared, its entries removed from both queues */
  Dem_UdsStatusByteType status = 0;
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_DTC1, &status));
  EXPECT_EQ(0, (status & DEM_UDS_STATUS_CDTC));

  EXPECT_EQ(DTCID_DTC2, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC2, dtc);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DtcOrderQueueRemove on Dem_ClearDTC (0x14)
 * Line: 1848-1852 | Branch: clear removes all queue entries
 * Purpose: clearing all DTCs empties both occurrence-order queues
 * ======================================================================== */
TEST_F(DemTest, OccurrenceQueueClearRemoval) {
  uint32_t dtc = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SelectDTC(0, 0xFFFFFF, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_ClearDTC(0));

  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DEM_NO_SUCH_ELEMENT,
            Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DtcOrderQueueInit - valid queue restored and
 * corrupt queue reset
 * Line: 251-271 | Branch: Dem_Init queue validation
 * Purpose: a valid persisted queue survives re-initialization; corrupted
 *          content (out-of-range id or duplicated entries) resets to empty
 * ======================================================================== */
TEST_F(DemTest, QueueInitValidation) {
  uint32_t dtc = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  /* re-init: the valid queue is restored unchanged */
  Dem_Init(NULL);
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC1, dtc);

  /* corrupt: an out-of-range DtcId */
  Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0] = TEST_DEM_CONFIG->NumOfDtcs;
  Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1] = 0xFFFF;
  Dem_Init(NULL);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);

  /* corrupt: the same DtcId appearing twice (more than the invariant) */
  Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0] = DTCID_DTC1;
  Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1] = DTCID_DTC1;
  Dem_NvmDtcFailedOrderQueue_Ram.DtcId[2] = DTCID_DTC1;
  Dem_NvmDtcFailedOrderQueue_Ram.DtcId[3] = 0xFFFF;
  Dem_Init(NULL);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);

  /* corrupt the confirmed queue as well */
  Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[0] = TEST_DEM_CONFIG->NumOfDtcs;
  Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[1] = 0xFFFF;
  Dem_Init(NULL);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcConfirmedOrderQueue_Ram.DtcId[0]);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_SetFreezeFrameRecordFilter / Dem_GetNumberOfFreezeFrameRecords /
 * Dem_GetNextFilteredRecord
 * Line: 2124-2196 | Branch: 0x19 0x03-0x05 style FF record readout
 * Purpose: verify the freeze frame record filter readout and exhaustion
 * ======================================================================== */
TEST_F(DemTest, FreezeFrameRecordFilter) {
  uint32_t dtc;
  uint8_t recordNumber;
  uint16_t num = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleError2, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(2, num);

  EXPECT_EQ(E_OK, Dem_GetNextFilteredRecord(0, &dtc, &recordNumber));
  EXPECT_EQ(DTC_NUMBER_EXAMPLE_DTC, dtc);
  EXPECT_EQ(0x10, recordNumber);
  EXPECT_EQ(E_OK, Dem_GetNextFilteredRecord(0, &dtc, &recordNumber));
  EXPECT_EQ(DTC_NUMBER_EXAMPLE_ERROR2, dtc);
  EXPECT_EQ(0x10, recordNumber);
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredRecord(0, &dtc, &recordNumber));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetNumberOfFreezeFrameRecords with a wrong origin
 * Line: 2155-2157 | Branch: Dem_LookupMemory fails
 * ======================================================================== */
TEST_F(DemTest, FreezeFrameRecordFilterWrongOrigin) {
  uint16_t num = 0;
  EXPECT_EQ(E_OK, Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                                DEM_DTC_ORIGIN_OBD_RELEVANT_MEMORY));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_GetNumberOfFreezeFrameRecords(0, &num));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetNextFreezeFrameData
 * Line: 2225-2305 | Branch: record number validation, buffer size check
 * Purpose: verify the 0x19 0x04 snapshot readout: DTC header, record
 *          number, too-small buffer, unknown record, wrong DTC/origin
 * ======================================================================== */
TEST_F(DemTest, GetFreezeFrameData) {
  uint8_t buffer[128];
  uint16_t size;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_SelectFreezeFrameData(0, 0x10));

  size = sizeof(buffer);
  EXPECT_EQ(E_OK, Dem_GetNextFreezeFrameData(0, buffer, &size));
  /* header(4) + record number(1) + NumOfFreezeFrameData(1) + snapshot(20):
   * 4 environments (2+2+2+6) plus the 2-byte id of each of the 4 entries */
  EXPECT_EQ(26, size);
  EXPECT_EQ(0x00, buffer[0]); /* DTC 0x000001 */
  EXPECT_EQ(0x01, buffer[2]);
  EXPECT_EQ(0x10, buffer[4]); /* record number */

  /* record 0xFF means any record */
  EXPECT_EQ(E_OK, Dem_SelectFreezeFrameData(0, 0xFF));
  size = sizeof(buffer);
  EXPECT_EQ(E_OK, Dem_GetNextFreezeFrameData(0, buffer, &size));

  /* buffer too small */
  size = 8;
  EXPECT_EQ(E_OK, Dem_SelectFreezeFrameData(0, 0x10));
  EXPECT_EQ(DEM_BUFFER_TOO_SMALL, Dem_GetNextFreezeFrameData(0, buffer, &size));

  /* unknown record number */
  EXPECT_EQ(E_OK, Dem_SelectFreezeFrameData(0, 0x11));
  size = sizeof(buffer);
  EXPECT_EQ(DEM_NO_SUCH_ELEMENT, Dem_GetNextFreezeFrameData(0, buffer, &size));

  /* unknown DTC */
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, 0x999999, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_SelectFreezeFrameData(0, 0x10));
  size = sizeof(buffer);
  EXPECT_EQ(DEM_WRONG_DTC, Dem_GetNextFreezeFrameData(0, buffer, &size));

  /* wrong origin */
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_OBD_RELEVANT_MEMORY));
  EXPECT_EQ(E_OK, Dem_SelectFreezeFrameData(0, 0x10));
  size = sizeof(buffer);
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_GetNextFreezeFrameData(0, buffer, &size));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetNextExtendedDataRecord
 * Line: 2307-2416 | Branch: captured and not-captured readout
 * Purpose: verify the 0x19 0x06 extended data readout. The configured
 *          extended data records are 1 (FaultOccurrenceCounter), 2
 *          (AgingCounter), 3 (AgedCounter), each 1 byte
 * ======================================================================== */
TEST_F(DemTest, GetExtendedDataRecord) {
  uint8_t buffer[64];
  uint16_t size;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_PRIMARY_MEMORY));

  /* all records: the configured extended data record class (number 1)
   * carries all 3 extended data elements, 1 byte each */
  EXPECT_EQ(E_OK, Dem_SelectExtendedDataRecord(0, 0xFF));
  size = sizeof(buffer);
  EXPECT_EQ(E_OK, Dem_GetNextExtendedDataRecord(0, buffer, &size));
  EXPECT_EQ(4 + 1 + 3, size);
  EXPECT_EQ(0x00, buffer[0]);
  EXPECT_EQ(0x01, buffer[2]);
  EXPECT_EQ(1, buffer[4]); /* record number 1 */
  EXPECT_EQ(1, buffer[5]); /* FaultOccurrenceCounter = 1 */

  /* the same record is selected by its number */
  EXPECT_EQ(E_OK, Dem_SelectExtendedDataRecord(0, 1));
  size = sizeof(buffer);
  EXPECT_EQ(E_OK, Dem_GetNextExtendedDataRecord(0, buffer, &size));
  EXPECT_EQ(4 + 1 + 3, size);

  /* a record number that was never captured returns an empty response */
  EXPECT_EQ(E_OK, Dem_SelectExtendedDataRecord(0, 2));
  size = sizeof(buffer);
  EXPECT_EQ(E_OK, Dem_GetNextExtendedDataRecord(0, buffer, &size));
  EXPECT_EQ(4, size);

  /* buffer too small */
  size = 5;
  EXPECT_EQ(E_OK, Dem_SelectExtendedDataRecord(0, 0xFF));
  EXPECT_EQ(DEM_BUFFER_TOO_SMALL, Dem_GetNextExtendedDataRecord(0, buffer, &size));

  /* unknown DTC */
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, 0x999999, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  size = sizeof(buffer);
  EXPECT_EQ(DEM_WRONG_DTC, Dem_GetNextExtendedDataRecord(0, buffer, &size));

  /* wrong origin */
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_OBD_RELEVANT_MEMORY));
  size = sizeof(buffer);
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_GetNextExtendedDataRecord(0, buffer, &size));

  /* a DTC without any captured extended data returns an empty response */
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_ERROR2, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_SelectExtendedDataRecord(0, 0xFF));
  size = sizeof(buffer);
  EXPECT_EQ(E_OK, Dem_GetNextExtendedDataRecord(0, buffer, &size));
  EXPECT_EQ(4, size);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_ClearDTC - specific DTC, group DTC and all DTCs
 * Line: 1763-1882 | Branch: Dem_IsDtcInGroup matching
 * Purpose: verify 0x14: clearing one DTC resets its status and frees its
 *          FF/EXTD records, clearing 0xFFFFFF clears everything
 * ======================================================================== */
TEST_F(DemTest, ClearDTC) {
  uint16_t num = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));

  /* clear only the ExampleDTC */
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_ClearDTC(0));

  ExpectDtcStatus(DTC_NUMBER_EXAMPLE_DTC, DEM_UDS_STATUS_TNCTOC | DEM_UDS_STATUS_TNCSLC);
  /* the other DTC is untouched */
  ExpectDtcStatus(DTC_NUMBER_DTC1, DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC |
                                     DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_TFSLC);

  /* the freeze frame of the cleared DTC is freed, DTC1 keeps its own one */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(1, num);

  /* clear everything: all freeze frames are freed */
  EXPECT_EQ(E_OK, Dem_SelectDTC(0, 0xFFFFFF, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_ClearDTC(0));
  ExpectDtcStatus(DTC_NUMBER_DTC1, DEM_UDS_STATUS_TNCTOC | DEM_UDS_STATUS_TNCSLC);
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(0, num);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_ClearDTC - wrong DTC number and wrong origin
 * Line: 1785-1794 | Branch: Dem_LookupDtcByDTCNumber / Dem_LookupMemory fail
 * ======================================================================== */
TEST_F(DemTest, ClearDTCWrongParameters) {
  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, 0x999999, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(DEM_WRONG_DTC, Dem_ClearDTC(0));

  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_EXAMPLE_DTC, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_OBD_RELEVANT_MEMORY));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_ClearDTC(0));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_ClearDTC - combined DTC (DTC group)
 * Line: 1855-1875 | Branch: clearing all events of a combined DTC
 * Purpose: clearing a combined DTC resets all its event references
 * ======================================================================== */
TEST_F(DemTest, ClearCombinedDTC) {
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT1, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK,
            Dem_SelectDTC(0, DTC_NUMBER_DTC_COMB0, DEM_DTC_FORMAT_UDS,
                          DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(E_OK, Dem_ClearDTC(0));

  Dem_UdsStatusByteType status = 0;
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TNCTOC | DEM_UDS_STATUS_TNCSLC, status);
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_DTC_COMB0_EVENT1, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TNCTOC | DEM_UDS_STATUS_TNCSLC, status);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DtcUpdateOnFailed - combined DTC shares one queue
 * entry and one status record
 * Line: 1089-1112 | Branch: Dem_UpdateDtcStatus OR of event statuses
 * Purpose: multiple events of one DTC: the DTC level TF edge happens only
 *          once so only one occurrence-order entry is appended
 * ======================================================================== */
TEST_F(DemTest, CombinedDTCStatusMerge) {
  uint32_t dtc = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT1, DEM_EVENT_STATUS_FAILED));

  ExpectDtcStatus(DTC_NUMBER_DTC_COMB0, DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC |
                                          DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_TFSLC);

  /* only one failed-order entry for the combined DTC */
  EXPECT_EQ(DTCID_DTC_COMB0, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC_COMB0, dtc);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DtcUpdateOnOperationCycleStart / Dem_StartOperationCycle
 * Line: 272-328 | Branch: TF cleared and TNCTOC set on cycle start
 * Purpose: a new operation cycle clears the TF/TFTOC bits and sets TNCTOC
 * ======================================================================== */
TEST_F(DemTest, CycleStartClearsTestFailed) {
  Dem_UdsStatusByteType status = 0;

  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF, (status & DEM_UDS_STATUS_TF));

  EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                             DEM_OPERATION_CYCLE_STOPPED));
  EXPECT_EQ(E_OK, Dem_SetOperationCycleState(DEM_OPERATION_CYCLE_IGNITION,
                                             DEM_OPERATION_CYCLE_STARTED));

  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(0, (status & (DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC)));
  EXPECT_EQ(DEM_UDS_STATUS_TNCTOC, (status & DEM_UDS_STATUS_TNCTOC));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_DtcUpdateOnOperationCycleStop / aging
 * Line: 330-398 | Branch: aging counter increment and @SWS_Dem_00498 completion
 * Purpose: an acknowledged (passed) DTC ages out after 5 operation cycles:
 *          CDTC/TFSLC cleared, counters reset, FF/EXTD freed, AgedCounter++
 * ======================================================================== */
TEST_F(DemTest, DtcAging) {
  uint16_t num = 0;

  /* confirm the DTC: fail, recover, fail again */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  ExpectDtcStatus(DTC_NUMBER_EXAMPLE_DTC, DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC |
                                            DEM_UDS_STATUS_CDTC | DEM_UDS_STATUS_TFSLC |
                                            DEM_UDS_STATUS_PDTC);

  /* age it out over 5 operation cycles */
  for (int i = 0; i < 6; i++) {
    AgeOneCycle(DEM_EVENT_ID_ExampleDTC);
  }

  /* aged: CDTC and TFSLC cleared */
  Dem_UdsStatusByteType status = 0;
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(0, (status & (DEM_UDS_STATUS_CDTC | DEM_UDS_STATUS_TFSLC | DEM_UDS_STATUS_PDTC)));

  /* the stored freeze frame is freed */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(0, num);

  /* further aging cycles keep it aged, no AgedCounter overflow */
  for (int i = 0; i < 2; i++) {
    AgeOneCycle(DEM_EVENT_ID_ExampleDTC);
  }
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(0, (status & DEM_UDS_STATUS_CDTC));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_TestStart (Dem_Test.c) - all commands and errors
 * Line: Dem_Test.c 33-78 | Branch: cmd 0/1/2 and error paths
 * Purpose: the Dcm test routine wrapper around Dem APIs
 * ======================================================================== */
TEST_F(DemTest, TestStartRoutine) {
  Std_ReturnType r;
  uint8_t dataOut[8];
  uint16_t len;
  Dcm_NegativeResponseCodeType nrc = 0;

  /* cmd 0: set operation cycle state */
  len = 3;
  uint8_t setCycle[] = {0, DEM_OPERATION_CYCLE_IGNITION, DEM_OPERATION_CYCLE_STARTED};
  r = Dem_TestStart(setCycle, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_OK, r);
  EXPECT_EQ(0, len);

  /* cmd 0: wrong length */
  len = 2;
  r = Dem_TestStart(setCycle, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_NOT_OK, r);
  EXPECT_EQ(DCM_E_INCORRECT_MESSAGE_LENGTH_OR_INVALID_FORMAT, nrc);

  /* cmd 1: set enable condition */
  len = 3;
  uint8_t setCond[] = {1, 0, 1};
  r = Dem_TestStart(setCond, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_OK, r);
  EXPECT_EQ(0, len);

  /* cmd 1: wrong length */
  len = 4;
  r = Dem_TestStart(setCond, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_NOT_OK, r);
  EXPECT_EQ(DCM_E_INCORRECT_MESSAGE_LENGTH_OR_INVALID_FORMAT, nrc);

  /* cmd 2: set event status */
  len = 4;
  uint8_t setEvent[] = {2, (uint8_t)(DEM_EVENT_ID_DTC1 >> 8), (uint8_t)DEM_EVENT_ID_DTC1,
                        DEM_EVENT_STATUS_FAILED};
  r = Dem_TestStart(setEvent, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_OK, r);
  EXPECT_EQ(0, len);

  /* cmd 2: wrong length */
  len = 5;
  r = Dem_TestStart(setEvent, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_NOT_OK, r);
  EXPECT_EQ(DCM_E_INCORRECT_MESSAGE_LENGTH_OR_INVALID_FORMAT, nrc);

  /* cmd 2: Dem_SetEventStatus rejects (invalid event id) */
  len = 4;
  uint8_t setBadEvent[] = {2, 0xFF, 0xFF, DEM_EVENT_STATUS_FAILED};
  r = Dem_TestStart(setBadEvent, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_NOT_OK, r);
  EXPECT_EQ(DCM_E_REQUEST_OUT_OF_RANGE, nrc);

  /* unknown command */
  len = 1;
  uint8_t badCmd[] = {3};
  r = Dem_TestStart(badCmd, DCM_PENDING, dataOut, &len, &nrc);
  EXPECT_EQ(E_NOT_OK, r);
  EXPECT_EQ(DCM_E_REQUEST_OUT_OF_RANGE, nrc);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_MainFunction
 * Line: 2448-2478 | Branch: pending capture flag processing loop
 * Purpose: the main function processes asynchronously captured records;
 *          with synchronous capture configured it simply iterates all events
 * ======================================================================== */
TEST_F(DemTest, MainFunction) {
  uint16_t num = 0;
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));
  Dem_MainFunction();
  /* the records are still there after the main function run */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(1, num);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_GetDTCStatusAvailabilityMask / Dem_PreInit
 * Line: 1460-1462, 1884-1893
 * Purpose: the availability mask reports every supported status bit except
 *          WIR; Dem_PreInit is a dummy (BSW events are not supported) and
 *          must be harmless to call
 * ======================================================================== */
TEST_F(DemTest, GetDTCStatusAvailabilityMask) {
  Dem_UdsStatusByteType mask = 0;

  Dem_PreInit();
  EXPECT_EQ(E_OK, Dem_GetDTCStatusAvailabilityMask(0, &mask, DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(TEST_DEM_CONFIG->StatusAvailabilityMask, mask);
  EXPECT_EQ(0x7F, mask); /* all bits except WIR are supported */
}

/* ========================================================================
 * COVERAGE TARGET: Dem_MallocFreezeFrameRecord displacement +
 * Dem_HandleDtcDisplacement (primary and mirror origin)
 * Line: 671-704 | Branch: priority displacement scan, replace, origin check
 * Purpose: with a full 2-slot pool a higher priority DTC displaces the
 *          lowest priority stored DTC: its FF is dropped on both memories,
 *          its PDTC/CDTC/TFSLC bits are cleared (@SWS_Dem_00443,
 *          @SWS_Dem_01186) and it leaves the occurrence-order queue
 *          (note: DEM_MAX_FREEZE_FRAME_RECORD is overridden to 2 for this
 *          test application, see test/unit_test/SConscript)
 * ======================================================================== */
TEST_F(DemTest, FreezeFrameDisplacement) {
  uint16_t num = 0;
  Dem_UdsStatusByteType status = 0;

  /* fill the 2-slot pool: DTC1 (priority 1) then DTC_COMB0 (priority 5) */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC | DEM_UDS_STATUS_PDTC |
              DEM_UDS_STATUS_TFSLC,
            status);
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DTCID_DTC_COMB0, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1]);

  /* DTC2 (priority 2) fails: both slots are occupied and DTC_COMB0 has a
   * lower priority (5 > 2), so it is displaced on both memories */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC2, DEM_EVENT_STATUS_FAILED));

  /* the displaced DTC keeps TF/TFTOC but loses PDTC and TFSLC */
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC, status);
  EXPECT_EQ(0, (status & (DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_CDTC | DEM_UDS_STATUS_TFSLC)));

  /* it is also removed from the failed-order queue */
  EXPECT_EQ(DTCID_DTC1, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
  EXPECT_EQ(DTCID_DTC2, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[1]);
  EXPECT_EQ(0xFFFF, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[2]);

  /* both memories keep exactly 2 records: DTC1 and DTC2 */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(2, num);

  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_MIRROR_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(2, num);

  /* the primary slot 1 now belongs to DTC2 */
  EXPECT_EQ(DTCID_DTC2, Dem_NvmPrimaryFreezeFrameRecord1_Ram.DtcId);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_MallocFreezeFrameRecord / Dem_MallocExtendedDataRecord
 * invalid record drop + pool-full-without-displacement,
 * Dem_TrigerStoreFreezeFrame / Dem_TrigerStoreExtendedData no-slot path
 * Line: 676-689, 756-774 | Branch: invalid DTC id drop, no candidate found
 * Purpose: a corrupted (out of range) record DTC id is dropped and its slot
 *          reused; a lower priority DTC finding a full pool with only higher
 *          priority records stores nothing
 * ======================================================================== */
TEST_F(DemTest, FreezeFrameInvalidRecordAndPoolFull) {
  uint16_t num = 0;

  /* corrupt the first slot of both pools with an out-of-range DTC id
   * (not DEM_INVALID_DTC_ID so it is not treated as a free slot) */
  Dem_NvmPrimaryFreezeFrameRecord0_Ram.DtcId = 0x9999;
  Dem_NvmPrimaryExtendedDataRecord0_Ram.DtcId = 0x9999;

  /* DTC_COMB0 still finds the free slot 1 (the invalid slot is skipped) */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(DTCID_DTC_COMB0, Dem_NvmPrimaryFreezeFrameRecord1_Ram.DtcId);
  EXPECT_EQ(DTCID_DTC_COMB0, Dem_NvmPrimaryExtendedDataRecord1_Ram.DtcId);

  /* with the pool now full, the invalid record is dropped and its slot is
   * reused for DTC1 */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC1, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(DTCID_DTC1, Dem_NvmPrimaryFreezeFrameRecord0_Ram.DtcId);
  EXPECT_EQ(DTCID_DTC1, Dem_NvmPrimaryExtendedDataRecord0_Ram.DtcId);

  /* ExampleDTC (priority 6) is lower priority than both stored DTCs: no
   * free slot and no displacement candidate, so nothing is stored */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleDTC, DEM_EVENT_STATUS_FAILED));

  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, 0, DEM_DTC_FORMAT_UDS, DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE,
                                   0, FALSE));
  EXPECT_EQ(E_OK, Dem_SetFreezeFrameRecordFilter(0, DEM_DTC_FORMAT_UDS));
  EXPECT_EQ(E_OK, Dem_GetNumberOfFreezeFrameRecords(0, &num));
  EXPECT_EQ(2, num);

  /* the ExampleDTC event status is still updated even though the records
   * could not be stored */
  Dem_UdsStatusByteType status = 0;
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC | DEM_UDS_STATUS_PDTC |
              DEM_UDS_STATUS_TFSLC,
            status);
}

/* ========================================================================
 * COVERAGE TARGET: DET_VALIDATE parameter guards of the Dem APIs and the
 * extended data getters
 * Line: 1542-1597, 1682-1729, 1973-2043, 2056-2068, 2480-2481
 * Purpose: wrong event ids, NULL pointers and wrong origins are rejected
 *          with E_NOT_OK / DEM_WRONG_DTCORIGIN instead of crashing
 * ======================================================================== */
TEST_F(DemTest, ApiNegativeParameters) {
  Dem_UdsStatusByteType status = 0;
  sint8_t fdc = 0;
  uint32_t dtc = 0;
  uint8_t data = 0;
  Dem_DTCSeverityType severity;
  uint8_t functionalUnit;

  /* the version info pointer is validated too */
  Dem_GetVersionInfo(NULL);

  /* GetEventUdsStatus: invalid event id and NULL status pointer */
  EXPECT_EQ(E_NOT_OK, Dem_GetEventUdsStatus(TEST_DEM_CONFIG->NumOfEvents, &status));
  EXPECT_EQ(E_NOT_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleDTC, NULL));

  /* GetFaultDetectionCounter: invalid event id and NULL counter pointer */
  EXPECT_EQ(E_NOT_OK, Dem_GetFaultDetectionCounter(TEST_DEM_CONFIG->NumOfEvents, &fdc));
  EXPECT_EQ(E_NOT_OK, Dem_GetFaultDetectionCounter(DEM_EVENT_ID_ExampleDTC, NULL));

  /* the filter readouts validate their out pointers, set up a valid filter
   * first so that the validation is the only reason to fail */
  EXPECT_EQ(E_OK, Dem_SetDTCFilter(0, DEM_UDS_STATUS_TF, DEM_DTC_FORMAT_UDS,
                                   DEM_DTC_ORIGIN_PRIMARY_MEMORY, FALSE, 0, FALSE));
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndFDC(0, NULL, &fdc));
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndFDC(0, &dtc, NULL));
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndSeverity(0, NULL, &status, &severity,
                                                        &functionalUnit));
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndSeverity(0, &dtc, NULL, &severity,
                                                        &functionalUnit));
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndSeverity(0, &dtc, &status, NULL, &functionalUnit));
  EXPECT_EQ(E_NOT_OK, Dem_GetNextFilteredDTCAndSeverity(0, &dtc, &status, &severity, NULL));

  /* occurrence time readout validates its out pointers */
  EXPECT_EQ(E_NOT_OK, Dem_GetDTCAndStatusByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, NULL, &status));
  EXPECT_EQ(E_NOT_OK, Dem_GetDTCAndStatusByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc, NULL));

  /* the extended data getters reject an out-of-range dtc id and a wrong
   * origin */
  EXPECT_EQ(E_NOT_OK, Dem_EXTD_GetFaultOccurrenceCounter(TEST_DEM_CONFIG->NumOfDtcs, &data,
                                                         DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_EXTD_GetFaultOccurrenceCounter(0, &data, 0x33u));
  EXPECT_EQ(E_NOT_OK, Dem_EXTD_GetAgingCounter(TEST_DEM_CONFIG->NumOfDtcs, &data,
                                               DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_EXTD_GetAgingCounter(0, &data, 0x33u));
  EXPECT_EQ(E_NOT_OK, Dem_EXTD_GetAgedCounter(TEST_DEM_CONFIG->NumOfDtcs, &data,
                                              DEM_DTC_ORIGIN_PRIMARY_MEMORY));
  EXPECT_EQ(DEM_WRONG_DTCORIGIN, Dem_EXTD_GetAgedCounter(0, &data, 0x33u));
}

/* ========================================================================
 * COVERAGE TARGET: Dem_EventUpdateOnFailed - TestFailedCounter saturation
 * Line: 1265-1268 | Branch: counter == UINT8_MAX no longer increments
 * Purpose: the occurrence counter of the event saturates at 255 instead of
 *          wrapping around (@SWS_Dem_00362 behaviour)
 * ======================================================================== */
TEST_F(DemTest, TestFailedCounterSaturation) {
  Dem_UdsStatusByteType status = 0;

  /* 256 failed operation cycles: the TestFailedCounter saturates at 255
   * after the 255th failure */
  for (int i = 0; i < 256; i++) {
    EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleError3, DEM_EVENT_STATUS_FAILED));
    EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleError3, DEM_EVENT_STATUS_PASSED));
  }

  /* the event is still functional after the saturation */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_ExampleError3, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_GetEventUdsStatus(DEM_EVENT_ID_ExampleError3, &status));
  EXPECT_EQ(DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC | DEM_UDS_STATUS_PDTC |
              DEM_UDS_STATUS_TFSLC | DEM_UDS_STATUS_CDTC,
            status);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_EventUpdateOnPass - combined DTC partial recovery
 * Line: 1320-1356 | Branch: bPass stays FALSE while one event still fails
 * Purpose: the DTC level status is only updated when ALL events of a
 *          combined DTC have passed (@SWS_Dem_00441 semantics)
 * ======================================================================== */
TEST_F(DemTest, CombinedDtcPartialPass) {
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT1, DEM_EVENT_STATUS_FAILED));
  ExpectDtcStatus(DTC_NUMBER_DTC_COMB0, DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC |
                                          DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_TFSLC);

  /* only the first event recovers: the DTC is still considered failed */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_PASSED));
  ExpectDtcStatus(DTC_NUMBER_DTC_COMB0, DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC |
                                          DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_TFSLC);

  /* the last reported event recovers: the DTC is still considered failed
   * because the third event was never reported as passed yet */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT1, DEM_EVENT_STATUS_PASSED));
  ExpectDtcStatus(DTC_NUMBER_DTC_COMB0, DEM_UDS_STATUS_TF | DEM_UDS_STATUS_TFTOC |
                                          DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_TFSLC);

  /* the last event recovery updates the DTC level status: the OR of the
   * event statuses leaves TFTOC|PDTC|TFSLC, TFTOC is cleared by the next
   * operation cycle start, PDTC/TFSLC by aging or clearing */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT2, DEM_EVENT_STATUS_PASSED));
  ExpectDtcStatus(DTC_NUMBER_DTC_COMB0,
                  DEM_UDS_STATUS_TFTOC | DEM_UDS_STATUS_PDTC | DEM_UDS_STATUS_TFSLC);

  /* the occurrence-order entry of the failed occurrence is kept */
  EXPECT_EQ(DTCID_DTC_COMB0, Dem_NvmDtcFailedOrderQueue_Ram.DtcId[0]);
}

/* ========================================================================
 * COVERAGE TARGET: Dem_OrderQueueAppend / Dem_OrderQueueFind /
 * Dem_OrderQueueIsValid / Dem_OrderQueueRemoveAt - a completely filled queue
 * Line: 115-232 | Branch: the loop guards with all 2*NumOfDtcs entries used
 * Purpose: every DTC failing twice fills the failed-order queue completely
 *          (9 DTCs x 2 entries = 18 slots), the queue invariants still hold
 *          (doc/EN/Dem.md 3.7)
 * ======================================================================== */
TEST_F(DemTest, OrderQueueFull) {
  uint32_t dtc = 0;
  int count = 0;
  const Dem_EventIdType events[] = {DEM_EVENT_ID_ExampleDTC,  DEM_EVENT_ID_ExampleError2,
                                    DEM_EVENT_ID_ExampleError3, DEM_EVENT_ID_DTC0,
                                    DEM_EVENT_ID_DTC1,        DEM_EVENT_ID_DTC2,
                                    DEM_EVENT_ID_DTC3,        DEM_EVENT_ID_DTC4};

  /* DTC0 references the enable condition BatteryNormal (id 0) */
  EXPECT_EQ(E_OK, Dem_SetEnableCondition(0, TRUE));

  /* two occurrences of every single-event DTC; the captured freeze frames
   * are released afterwards, otherwise the 2-slot FF pool would displace
   * low priority DTCs and remove their queue entries as a side effect */
  for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
    EXPECT_EQ(E_OK, Dem_SetEventStatus(events[i], DEM_EVENT_STATUS_FAILED));
    EXPECT_EQ(E_OK, Dem_SetEventStatus(events[i], DEM_EVENT_STATUS_PASSED));
    EXPECT_EQ(E_OK, Dem_SetEventStatus(events[i], DEM_EVENT_STATUS_FAILED));
    Dem_NvmPrimaryFreezeFrameRecord0_Ram.DtcId = 0xFFFF;
    Dem_NvmPrimaryFreezeFrameRecord1_Ram.DtcId = 0xFFFF;
  }

  /* the combined DTC: recover all three events for the DTC level pass edge,
   * then fail again for the second occurrence */
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT1, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT2, DEM_EVENT_STATUS_PASSED));
  EXPECT_EQ(E_OK, Dem_SetEventStatus(DEM_EVENT_ID_DTC_COMB0_EVENT0, DEM_EVENT_STATUS_FAILED));

  /* release the combined DTC freeze frame as well */
  Dem_NvmPrimaryFreezeFrameRecord0_Ram.DtcId = 0xFFFF;
  Dem_NvmPrimaryFreezeFrameRecord1_Ram.DtcId = 0xFFFF;

  /* the queue is completely filled: 9 DTCs x 2 entries */
  for (int i = 0; i < 18; i++) {
    if (0xFFFF != Dem_NvmDtcFailedOrderQueue_Ram.DtcId[i]) {
      count++;
    }
  }
  EXPECT_EQ(18, count);

  /* the first failed answer is the first reported DTC, the most recent is
   * the combined DTC of the last report */
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_FIRST_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_EXAMPLE_DTC, dtc);
  EXPECT_EQ(E_OK, Dem_GetDTCByOccurrenceTime(0, DEM_MOST_RECENT_FAILED_DTC, &dtc));
  EXPECT_EQ(DTC_NUMBER_DTC_COMB0, dtc);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

