/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2026 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Timer.h"

#include <gtest/gtest.h>
#include <cstdlib>
#include <ctime>
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
static std_time_t g_SimulatedTime = 0;
/* ================================ [ LOCALS    ] ============================================== */
/* ================================ [ FUNCTIONS ] ============================================== */

std_time_t Std_GetTime(void) {
  return g_SimulatedTime;
}

TEST(StdTimer, TimerSet_Avalanche_Issue) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;
  const std_time_t STD_TIMER_SET_MAX_VAL = STD_TIME_MAX / 2;

  g_SimulatedTime = STD_TIMER_SET_MAX_VAL - 5000;
  Std_TimerInit(&timer, timeout);

  ASSERT_EQ(timer.time, g_SimulatedTime + timeout);

  g_SimulatedTime = STD_TIMER_SET_MAX_VAL - 1;

  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_OverFlowBoundary) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;

  g_SimulatedTime = STD_TIME_MAX - 5000;
  Std_TimerInit(&timer, timeout);

  ASSERT_EQ(timer.time, g_SimulatedTime + timeout);

  g_SimulatedTime = 4990;
  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));

  g_SimulatedTime = 5001;
  ASSERT_EQ(true, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_NoOverFlowBoundary) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;

  g_SimulatedTime = STD_TIME_MAX - 11000;
  Std_TimerInit(&timer, timeout);

  ASSERT_EQ(timer.time, g_SimulatedTime + timeout);

  g_SimulatedTime = 1;
  ASSERT_EQ(true, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_NoOverflow_NoTimeout) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;

  g_SimulatedTime = 100000;
  Std_TimerInit(&timer, timeout);

  g_SimulatedTime = 105000;
  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_NoOverflow_ExactTimeout) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;

  g_SimulatedTime = 100000;
  Std_TimerInit(&timer, timeout);

  g_SimulatedTime = 110000;
  ASSERT_EQ(true, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_Overflow_NotTimeout_Low) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;

  g_SimulatedTime = STD_TIME_MAX - 5000;
  Std_TimerInit(&timer, timeout);

  g_SimulatedTime = 1;
  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_Overflow_HighZone) {
  Std_TimerType timer = {0};
  const std_time_t STD_TIMER_SET_MAX_VAL = STD_TIME_MAX / 2;
  std_time_t timeout = STD_TIMER_SET_MAX_VAL;

  g_SimulatedTime = STD_TIME_MAX - 1000;
  Std_TimerInit(&timer, timeout);

  ASSERT_EQ(timer.status, 3);

  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));

  g_SimulatedTime += 1;
  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));

  g_SimulatedTime = STD_TIME_MAX - 1000 + timeout;
  ASSERT_EQ(true, Std_IsTimerTimeout(&timer));

  g_SimulatedTime = STD_TIMER_SET_MAX_VAL + 1000;
  ASSERT_EQ(true, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_Overflow_HighZone_NotTimeout) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;

  g_SimulatedTime = STD_TIME_MAX - 5000;
  Std_TimerInit(&timer, timeout);

  g_SimulatedTime = (STD_TIME_MAX / 4 * 3) + 1000;
  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerNotStarted) {
  Std_TimerType timer = {0};

  g_SimulatedTime = 100000;
  ASSERT_EQ(false, Std_IsTimerTimeout(&timer));
}

TEST(StdTimer, TimerSet_RandomStressTest) {
  std::srand(std::time(nullptr));

  for (int i = 0; i < 1000000; ++i) {
    Std_TimerType timer = {0};
    std_time_t timeout = (std::rand() % (STD_TIME_MAX / 2)) + 1;
    std_time_t startTime = std::rand() % STD_TIME_MAX;
    g_SimulatedTime = startTime;

    Std_TimerInit(&timer, timeout);

    std_time_t totalInc = 0;
    bool timeoutOccurred = false;

    do {
      std_time_t inc = (std::rand() % (STD_TIME_MAX / 10)) + 1;
      g_SimulatedTime += inc;
      totalInc += inc;

      bool isTimeout = Std_IsTimerTimeout(&timer);

      if (totalInc >= timeout) {
        ASSERT_TRUE(isTimeout) << "[Iteration " << i << "] Expected timeout, but got not timeout. "
                               << "timeout=" << timeout << ", totalInc=" << totalInc
                               << ", startTime=" << startTime << ", currentTime=" << g_SimulatedTime
                               << ", timer.time=" << timer.time
                               << ", timer.status=" << (int)timer.status;
        timeoutOccurred = true;
      } else {
        ASSERT_FALSE(isTimeout) << "[Iteration " << i << "] Expected not timeout, but got timeout. "
                                << "timeout=" << timeout << ", totalInc=" << totalInc
                                << ", startTime=" << startTime
                                << ", currentTime=" << g_SimulatedTime
                                << ", timer.time=" << timer.time
                                << ", timer.status=" << (int)timer.status;
      }
    } while (!timeoutOccurred);
  }
}

TEST(StdTimer, TimerSet_ContinuousReTriggerStressTest) {
  Std_TimerType timer = {0};
  std_time_t timeout = 10000;
  std_time_t step = 100;
  g_SimulatedTime = 0;
  std_time_t totalInc = 0;

  Std_TimerInit(&timer, timeout);

  std_time_t timeoutCount = 0;

  for (size_t i = 0; i < 2 * (STD_TIME_MAX / step + 1); ++i) {
    g_SimulatedTime += step;
    totalInc += step;

    bool isTimeout = Std_IsTimerTimeout(&timer);

    if (totalInc >= timeout) {
      ASSERT_TRUE(isTimeout) << "[Iteration " << i << "] Expected timeout, but got not timeout. "
                             << "timeout=" << timeout << ", totalInc=" << totalInc
                             << ", currentTime=" << g_SimulatedTime << ", timer.time=" << timer.time
                             << ", timer.status=" << (int)timer.status;

      Std_TimerSet(&timer, timeout);

      totalInc = 0;
      timeoutCount++;
    } else {
      ASSERT_FALSE(isTimeout) << "[Iteration " << i << "] Expected not timeout, but got timeout. "
                              << "timeout=" << timeout << ", totalInc=" << totalInc
                              << ", currentTime=" << g_SimulatedTime
                              << ", timer.time=" << timer.time
                              << ", timer.status=" << (int)timer.status;
    }
  }

  ASSERT_EQ(timeoutCount, (uint64_t)STD_TIME_MAX / (timeout / 2))
    << "Expected " << (uint64_t)STD_TIME_MAX / (timeout / 2) << " timeout events, but got "
    << timeoutCount;
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
