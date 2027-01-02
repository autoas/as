/**
 * SSAS - Simple Smart Automotive Software
 * Copyright (C) 2021-2023 Parai Wang <parai@foxmail.com>
 */
/* ================================ [ INCLUDES  ] ============================================== */
#include <stdio.h>
#include <unistd.h>
#include <stdarg.h>
#include <string.h>
#include <string>
#include <signal.h>
#include "isotp.h"
#include "srec.h"
#include "loader.h"
/* ================================ [ MACROS    ] ============================================== */
/* ================================ [ TYPES     ] ============================================== */
/* ================================ [ DECLARES  ] ============================================== */
extern "C" {
void std_set_log_name(const char *path);
void std_set_log_level(int level);
}
/* ================================ [ DATAS     ] ============================================== */
static volatile int loaderExitFlag = 0;
/* ================================ [ LOCALS    ] ============================================== */
static void Loader_SigintHandler(int sig) {
  (void)sig;
  loaderExitFlag = 1;
}

static void Loader_Usage(char *prog) {
  printf("Loader_Usage: %s -a app_srecord_file [-f flash_driver_srecord_file] [-l 8|64 ] [-s range]"
         "[-S crc16|crc32] [-c choice] [-F funcAddr] [-n N_TA] [-s delayUs]\n"
         "[-d device] [-p port] [-r rxid] [-t txid] [-b baudrate] [-V version] [-C ca_pem]\n",
         prog);
}
static uint32_t Loader_ToU32(const char *strV) {
  uint32_t u32V = 0;

  if ((0 == strncmp("0x", strV, 2)) || (0 == strncmp("0X", strV, 2))) {
    u32V = strtoul(strV, NULL, 16);
  } else {
    u32V = strtoul(strV, NULL, 10);
  }

  return u32V;
}
/* ================================ [ FUNCTIONS ] ============================================== */
int main(int argc, char *argv[]) {
  int ch;
  const char *device = "CAN.simulator_v2";
  int port = 0;
  int baudrate = 500000;
  boolean bPortSet = FALSE;
  uint32_t rxid = 0x732, txid = 0x731;
  boolean bRxIdSet = FALSE, bTxIdSet = FALSE;
  uint16_t N_TA = 0xFFFF;
  uint32_t delayUs = 0;
  uint32_t funcAddr = 0x7DF;
  int linkLayerDataLength = 8;
  char *appSRecPath = NULL;
  char *flsSRecPath = NULL;
  Srec_FileType *appSRec = NULL;
  Srec_FileType *flsSRec = NULL;
  size_t total = 0; /* for sign */
  Srec_SignType signType = SREC_SIGN_CRC16;
  uint32_t timeout = 100; /* ms */
  int r = 0;
  int verbose = 0;
  const char *choice = "FBL";
  IsoTp_CanVersionType version = ISOTP_CAN_V2;
  Loader_ArgsType args;

  signal(SIGINT, Loader_SigintHandler);
  signal(SIGTERM, Loader_SigintHandler);

  int progress = 0;
  int lastProgress = 0;
  char *log = NULL;

  IsoTp_Type *isotp = NULL;
  Loader_Type *loader = NULL;

  IsoTp_ParameterType params;
  const char *caPem = NULL;

  memset(&params, 0, sizeof(params));
  opterr = 0;
  while ((ch = getopt(argc, argv, "a:b:c:C:d:D:f:F:l:n:p:r:s:S:t:T:vV:")) != -1) {
    switch (ch) {
    case 'a':
      appSRecPath = optarg;
      break;
    case 'b':
      baudrate = atoi(optarg);
      break;
    case 'c':
      choice = optarg;
      break;
    case 'C':
      caPem = optarg;
      break;
    case 'd':
      device = optarg;
      break;
    case 'D':
      delayUs = (uint32_t)atoi(optarg);
      break;
    case 'f':
      flsSRecPath = optarg;
      break;
    case 'F':
      funcAddr = Loader_ToU32(optarg);
      break;
    case 'l':
      linkLayerDataLength = atoi(optarg);
      break;
    case 'n':
      N_TA = Loader_ToU32(optarg);
      break;
    case 'p':
      port = atoi(optarg);
      bPortSet = TRUE;
      break;
    case 'r':
      rxid = Loader_ToU32(optarg);
      bRxIdSet = TRUE;
      break;
    case 's':
      total = Loader_ToU32(optarg);
      break;
    case 'S':
      if (0 == strcmp("crc32", optarg)) {
        signType = SREC_SIGN_CRC32;
      } else if (0 == strcmp("crc16", optarg)) {
        signType = SREC_SIGN_CRC16;
      } else if (0 == strcmp("crc32-v2", optarg)) {
        signType = SREC_SIGN_CRC32_V2;
      } else if (0 == strcmp("crc16-v2", optarg)) {
        signType = SREC_SIGN_CRC16_V2;
      } else if (0 == strcmp("crc32-v3", optarg)) {
        signType = SREC_SIGN_CRC32_V3;
      } else if (0 == strcmp("crc16-v3", optarg)) {
        signType = SREC_SIGN_CRC16_V3;
      } else {
        Loader_Usage(argv[0]);
        return -1;
      }
      break;
    case 't':
      txid = Loader_ToU32(optarg);
      bTxIdSet = TRUE;
      break;
    case 'T':
      timeout = Loader_ToU32(optarg);
      break;
    case 'v':
      verbose = 1;
      break;
    case 'V':
      version = (IsoTp_CanVersionType)Loader_ToU32(optarg);
      break;
    default:
      break;
    }
  }

  if (total > 0) {
    if ((NULL != appSRecPath) && (NULL != flsSRecPath)) {
      printf("only can sign one srecord, but 2 specified\n");
      r = -1;
    } else {
      if (NULL != appSRecPath) {
        r = Srec_Sign(appSRecPath, total, signType);
      } else {
        r = Srec_Sign(flsSRecPath, total, signType);
      }
      return r;
    }
  }

  if ((NULL == device) || (port < 0) || (baudrate < 0) || (opterr != 0)) {
    Loader_Usage(argv[0]);
    return -1;
  }

  if (NULL == appSRecPath) {
    Loader_Usage(argv[0]);
    r = -2;
  }

  if (0 == r) {
    appSRec = Srec_Open(appSRecPath);
    if (NULL == appSRec) {
      r = -3;
      printf("failed to load srecord file %s\n", appSRecPath);
    } else {
      printf("block information of %s:\n", appSRecPath);
      Srec_Print(appSRec);
    }
  }

  if ((0 == r) && (NULL != flsSRecPath)) {
    flsSRec = Srec_Open(flsSRecPath);
    if (NULL == flsSRecPath) {
      r = -4;
      printf("failed to load srecord file %s\n", flsSRecPath);
    } else {
      printf("block information of %s:\n", flsSRecPath);
      Srec_Print(flsSRec);
    }
  }

  params.Baudrate = (uint32_t)baudrate;
  params.Port = port;
  params.LinkLayerDataLength = linkLayerDataLength;
  params.N_TA = N_TA;
  if (0 == strncmp("CAN", device, 3)) {
    strcpy(params.Device, &device[4]);
    params.Protocol = ISOTP_OVER_CAN;
    params.U.CAN.RxCanId = (uint32_t)rxid;
    params.U.CAN.TxCanId = (uint32_t)txid;
    params.U.CAN.BlockSize = 8;
    params.U.CAN.STmin = delayUs;
    params.U.CAN.Version = version;
  } else if (0 == strncmp("LIN", device, 3)) {
    if (0x731 == txid) {
      txid = 0x3c;
    }
    if (0x732 == rxid) {
      rxid = 0x3d;
    }
    strcpy(params.Device, &device[4]);
    params.Protocol = ISOTP_OVER_LIN;
    params.U.LIN.RxId = (uint32_t)rxid;
    params.U.LIN.TxId = (uint32_t)txid;
    params.U.LIN.Timeout = timeout;
    funcAddr = 0; /* This is not avaiable for LIN */
    params.U.LIN.DelayUs = delayUs;
  } else if (0 == strncmp("DOIP", device, 4)) {
    /* device: "DOIP.224.244.224.245" for example */
    size_t length = strlen(device);
    if (length > 5) {
      strcpy(params.Device, &device[5]);
    } else {
      strcpy(params.Device, "224.244.224.245");
    }
    params.Protocol = ISOTP_OVER_DOIP;
    if (FALSE == bRxIdSet) {
      rxid = 0xbeef;
    }
    if (FALSE == bTxIdSet) {
      txid = 0xdead;
    }
    if (FALSE == bPortSet) {
      params.Port = 13400;
    }
    params.U.DoIP.SourceAddress = (uint32_t)rxid;
    params.U.DoIP.TargetAddress = (uint32_t)txid;
    params.U.DoIP.ActivationType = 0;
    if (NULL != caPem) {
      strncpy(params.U.DoIP.CAsPem, caPem, sizeof(params.U.DoIP.CAsPem) - 1);
    }
  } else {
    printf("%s not supported\n", device);
    Loader_Usage(argv[0]);
    r = -5;
  }

  if (0 == r) {
    std_set_log_name("Loader");
  }

  if (0 == r) {
    isotp = IsoTp_Create(&params);
    if (NULL == isotp) {
      printf("failed to create isotp\n");
      r = -6;
    } else {
      if (ISOTP_OVER_CAN == params.Protocol) {
        if (timeout > 1000) {
          IsoTp_IoCtl(isotp, ISOTP_IOCTL_SET_TIMEOUT, &timeout, sizeof(timeout));
        }
      }
    }
  }

  if (0 == r) {
    args.Isotp = isotp;
    args.AppSRec = appSRec;
    args.FlsSRec = flsSRec;
    args.Choice = choice;
    args.SignType = signType;
    args.FuncAddr = (uint32_t)funcAddr;
    loader = Loader_Create(&args);
    if (NULL == loader) {
      printf("failed to create loader\n");
      r = -7;
    } else {
      if (verbose) {
        Loader_SetLogLevel(loader, L_LOG_DEBUG);
        std_set_log_level(0);
      }
    }
  }

  while ((0 == r) && (progress < 10000) && (0 == loaderExitFlag)) {
    r = Loader_Poll(loader, &progress, &log);
    if (NULL != log) {
      printf(log);
      free(log);
    }
    if (lastProgress != progress) {
      printf("\r\t\t\t\tprogress %2d.%02d%% ", (int)progress / 100, (int)progress % 100);
      fflush(stdout);
      lastProgress = progress;
    }
  }

  if (NULL != loader) {
    Loader_Destroy(loader);
  }

  if (NULL != isotp) {
    IsoTp_Destroy(isotp);
  }

  return r;
}
