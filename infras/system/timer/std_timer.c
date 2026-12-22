/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include "Std_Timer.h"
#include "Std_Debug.h"
#if defined(linux) || defined(_WIN32)
#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
#include <synchapi.h>
#endif

#if !defined(_MSC_VER)
#include <sys/time.h>
#include <unistd.h>
#endif
#include <time.h>
#include <stdlib.h>
#include <stdio.h>
#endif

#include "StbM.h"
/* ================================ [ MACROS    ] ============================================== */
#define STD_TIMER_STARTED 1
#define STD_TIMER_SET_NO_OVERFLOW 2
#define STD_TIMER_SET_OVERFLOW 3

#define STD_TIMER_SET_MAX (STD_TIME_MAX / 2)

#if (defined(_WIN32) || defined(linux)) && !defined(STD_TIMER_UNIT_TEST)
#define USE_STBM_DFT
#endif
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
/* ================================ [ DATAS     ] ============================================== */
#ifdef USE_STBM_DFT
static std_time_t lTimeBase0 = 0;
static std_time_t lGTP = 0;
#endif
/* ================================ [ LOCALS    ] ============================================== */
#if defined(_WIN32)
static void Std_TimerDeinit(void) {
  TIMECAPS xTimeCaps;

  if (timeGetDevCaps(&xTimeCaps, sizeof(xTimeCaps)) == MMSYSERR_NOERROR) {
    /* Match the call to timeBeginPeriod( xTimeCaps.wPeriodMin ) made when
    the process started with a timeEndPeriod() as the process exits. */
    timeEndPeriod(xTimeCaps.wPeriodMin);
  }
}

INITIALIZER(Std_TimerCtor) {
  TIMECAPS xTimeCaps;
  if (timeGetDevCaps(&xTimeCaps, sizeof(xTimeCaps)) == MMSYSERR_NOERROR) {
    timeBeginPeriod(xTimeCaps.wPeriodMin);
    atexit(Std_TimerDeinit);
  }

#ifdef USE_STBM_DFT
  lTimeBase0 = Std_GetTime();
  lGTP = lTimeBase0 - 1000000; /* simulate time that is 1 second slower */
#endif

#ifdef USE_CANTSYN
  ASLOG(INFO, ("GTP diff = %d\n", (int)(lTimeBase0 - lGTP)));
#endif
}
#endif
/* ================================ [ FUNCTIONS ] ============================================== */
#if !defined(STD_TIMER_UNIT_TEST)
#if defined(linux) || defined(_WIN32)
#if defined(_MSC_VER)
std_time_t Std_GetTime(void) {
  std_time_t tm;
  tm = timeGetTime();
  tm = tm * 1000;
  return tm;
}
#else
std_time_t Std_GetTime(void) {
  struct timeval now;
  std_time_t tm;

  (void)gettimeofday(&now, NULL);
  tm = (std_time_t)now.tv_sec * 1000000 + now.tv_usec;

  return tm;
}
#endif
#endif
#endif

#ifdef USE_STBM_DFT
Std_ReturnType StbM_GetCurrentVirtualLocalTime(StbM_SynchronizedTimeBaseType timeBaseId,
                                               StbM_VirtualLocalTimeType *localTimePtr) {
  Std_ReturnType ret = E_OK;
  std_time_t tm;
  if (0 == timeBaseId) {
    /* a simulation of local time for CanSyn development */
    tm = Std_GetTime() - lTimeBase0 + lGTP;
    tm = tm * 1000;
    localTimePtr->nanosecondsHi = (uint32_t)(tm >> 32);
    localTimePtr->nanosecondsLo = (uint32_t)(tm & 0xFFFFFFFFul);
  } else {
    ret = E_NOT_OK;
  }

  return ret;
}

Std_ReturnType StbM_BusSetGlobalTime(StbM_SynchronizedTimeBaseType timeBaseId,
                                     const StbM_TimeStampType *globalTimePtr,
                                     const StbM_UserDataType *userDataPtr,
                                     const StbM_MeasurementType *measureDataPtr,
                                     const StbM_VirtualLocalTimeType *localTimePtr) {
  Std_ReturnType ret = E_OK;
  std_time_t tm;
  if (0 == timeBaseId) {
    lTimeBase0 = Std_GetTime();
    tm = (((uint64_t)globalTimePtr->secondsHi << 32) + globalTimePtr->seconds) * 1000000 +
         (globalTimePtr->nanoseconds / 1000);
    lGTP = tm;
    ASLOG(INFO, ("GTP diff = %d us\n", (int)(lTimeBase0 - lGTP)));
  } else {
    ret = E_NOT_OK;
  }
  return ret;
}

uint8_t StbM_GetTimeBaseUpdateCounter(StbM_SynchronizedTimeBaseType timeBaseId) {
  return 0;
}

Std_ReturnType StbM_GetCurrentTime(StbM_SynchronizedTimeBaseType timeBaseId,
                                   StbM_TimeTupleType *timeTuple, StbM_UserDataType *userData) {
  Std_ReturnType ret = E_OK;
  std_time_t tm;
  std_time_t vlt;
  if (0 == timeBaseId) {
    tm = Std_GetTime();
    vlt = tm - lTimeBase0 + lGTP;
    vlt = vlt * 1000;
    timeTuple->globalTime.secondsHi = (tm / 1000000) >> 32;
    timeTuple->globalTime.seconds = (tm / 1000000) & 0xFFFFFFFFul;
    timeTuple->globalTime.nanoseconds = (tm % 1000000) * 1000;
    timeTuple->globalTime.timeBaseStatus = STBM_STATUS_GLOBAL_TIME_BASE;
    timeTuple->virtualLocalTime.nanosecondsHi = (uint32_t)(vlt >> 32);
    timeTuple->virtualLocalTime.nanosecondsLo = (uint32_t)(vlt & 0xFFFFFFFFul);
    timeTuple->timeBaseStatus = STBM_STATUS_GLOBAL_TIME_BASE;
    if (NULL != userData) {
      userData->userDataLength = 3u;
      userData->userByte0 = 0u;
      userData->userByte1 = 0u;
      userData->userByte2 = 0u;
    }
  } else {
    ret = E_NOT_OK;
  }
  return ret;
}
#endif /* USE_STBM_DFT */

#if defined(linux) || defined(_WIN32)
void Std_GetDateTime(char *ts, size_t sz) {
  uint32_t year;
  uint8_t month;
  uint8_t day;
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  uint32_t miniseconds = 0;

#if defined(_WIN32)
  SYSTEMTIME st = {0};
  GetLocalTime(&st);
  year = st.wYear;
  month = st.wMonth;
  day = st.wDay;
  hour = st.wHour;
  minute = st.wMinute;
  second = st.wSecond;
  miniseconds = st.wMilliseconds;
#else
  time_t t = time(0);
  struct tm *lt = localtime(&t);
  year = (1900 + lt->tm_year);
  month = lt->tm_mon + 1;
  day = lt->tm_mday;
  hour = lt->tm_hour;
  minute = lt->tm_min;
  second = lt->tm_sec;
#endif

  snprintf(ts, sz, "%d-%02d-%02d %02d:%02d:%02d:%03d", year, month, day, hour, minute, second,
           miniseconds);
}
#endif

#if defined(linux) || defined(_WIN32)
void Std_Sleep(std_time_t time) {
#if defined(_WIN32)
  Sleep(time / 1000);
#else
  usleep(time);
#endif
}
#endif

void Std_TimerStart(Std_TimerType *timer) {
  timer->status = STD_TIMER_STARTED;
  timer->time = Std_GetTime();
}

void Std_TimerStop(Std_TimerType *timer) {
  timer->status = 0;
  /* timer->time = 0; */
}

bool Std_IsTimerStarted(Std_TimerType *timer) {
  return (timer->status != 0);
}

std_time_t Std_GetTimerElapsedTime(Std_TimerType *timer) {
  std_time_t curTime;
  std_time_t elapsed = 0;

  if (timer->status) {
    curTime = Std_GetTime();
    if (curTime > timer->time) {
      elapsed = curTime - timer->time;
    } else {
      elapsed = (STD_TIME_MAX - timer->time) + 1 + curTime;
    }
  }

  return elapsed;
}

void Std_TimerSet(Std_TimerType *timer, std_time_t timeout) {
  std_time_t curTime;

  asAssert(timeout <= STD_TIMER_SET_MAX);

  if (0 == timer->status) {
    curTime = Std_GetTime();
  } else {
    curTime = timer->time;
  }

  if (timeout <= (STD_TIME_MAX - curTime)) {
    timer->time = curTime + timeout;
    timer->status = STD_TIMER_SET_NO_OVERFLOW;
  } else {
    timer->time = timeout - 1 - (STD_TIME_MAX - curTime);
    timer->status = STD_TIMER_SET_OVERFLOW;
  }
}

void Std_TimerInit(Std_TimerType *timer, std_time_t timeout) {
  Std_TimerStop(timer);
  Std_TimerSet(timer, timeout);
}

bool Std_IsTimerTimeout(Std_TimerType *timer) {
  bool r = false;
  std_time_t curTime = Std_GetTime();
  /* 0 -------- 1/4 -------- 1/2 -------- 3/4 -------- MAX */
  switch (timer->status) {
  case STD_TIMER_SET_NO_OVERFLOW:
    if (curTime >= timer->time) {
      r = true;
    } else if ((timer->time - curTime) > STD_TIMER_SET_MAX) {
      r = true;
    } else {
      /* not expired */
    }
    break;
  case STD_TIMER_SET_OVERFLOW:
    if (curTime >= timer->time) {
      if ((curTime - timer->time) <= STD_TIMER_SET_MAX) {
        r = true;
      }
    } else {
      /* not expired */
    }
    break;
  }

  return r;
}
