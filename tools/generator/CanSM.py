# SSAS - Simple Smart Automotive Software
# Copyright (C) 2024 Parai Wang <parai@foxmail.com>

import pprint
import os
import json
from .helper import *

__all__ = ["Gen"]


def Gen_CanSM(cfg, dir):
    H = open("%s/CanSM_Cfg.h" % (dir), "w")
    GenHeader(H)
    H.write("#ifndef CANSM_CFG_H\n")
    H.write("#define CANSM_CFG_H\n")
    H.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    H.write("/* ================================ [ MACROS    ] ============================================== */\n")
    H.write("#ifndef CANSM_MAIN_FUNCTION_PERIOD\n")
    H.write("#define CANSM_MAIN_FUNCTION_PERIOD %su\n" % (cfg.get("MainFunctionPeriod", 10)))
    H.write("#endif\n")
    H.write("#define CANSM_CONVERT_MS_TO_MAIN_CYCLES(x) \\\n")
    H.write("  ((x + CANSM_MAIN_FUNCTION_PERIOD - 1u) / CANSM_MAIN_FUNCTION_PERIOD)\n\n")
    H.write("%s#define CANSM_USE_PB_CONFIG\n\n" % ("" if cfg.get("UsePostBuildConfig", False) else "// "))
    H.write("/* ================================ [ TYPES     ] ============================================== */\n")
    H.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    H.write("/* ================================ [ DATAS     ] ============================================== */\n")
    H.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    H.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    H.write("#endif /* CANSM_CFG_H */\n")
    H.close()

    C = open("%s/CanSM_Cfg.c" % (dir), "w")
    GenHeader(C)
    C.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    C.write('#include "CanSM.h"\n')
    C.write('#include "CanSM_Cfg.h"\n')
    C.write('#include "CanSM_Priv.h"\n')
    C.write("/* ================================ [ MACROS    ] ============================================== */\n")
    C.write("/* ================================ [ TYPES     ] ============================================== */\n")
    C.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    C.write("/* ================================ [ DATAS     ] ============================================== */\n")

    controller_id_map = []
    transceiver_id_map = []
    for idx, network in enumerate(cfg["Networks"]):
        controller_id = int(network.get("ControllerId", idx))
        transceiver_id = int(network.get("TransceiverId", idx))
        if controller_id > 0xFF:
            raise ValueError("CanSM ControllerId %d is larger than 0xFF" % (controller_id))
        if transceiver_id > 0xFF:
            raise ValueError("CanSM TransceiverId %d is larger than 0xFF" % (transceiver_id))
        if controller_id >= len(controller_id_map):
            controller_id_map.extend([0xFF] * (controller_id + 1 - len(controller_id_map)))
        if transceiver_id >= len(transceiver_id_map):
            transceiver_id_map.extend([0xFF] * (transceiver_id + 1 - len(transceiver_id_map)))
        if 0xFF != controller_id_map[controller_id]:
            raise ValueError("CanSM duplicated ControllerId %d" % (controller_id))
        if 0xFF != transceiver_id_map[transceiver_id]:
            raise ValueError("CanSM duplicated TransceiverId %d" % (transceiver_id))
        controller_id_map[controller_id] = idx
        transceiver_id_map[transceiver_id] = idx

    C.write("static const uint8_t CanSM_ControllerIdToNetworkIdMap[] = {\n")
    for controller_id, network_id in enumerate(controller_id_map):
        C.write("  %su, /* ControllerId %u */\n" % (network_id, controller_id))
    C.write("};\n\n")
    C.write("static const uint8_t CanSM_TransceiverIdToNetworkIdMap[] = {\n")
    for transceiver_id, network_id in enumerate(transceiver_id_map):
        C.write("  %su, /* TransceiverId %u */\n" % (network_id, transceiver_id))
    C.write("};\n\n")

    C.write("static const CanSM_NetworkConfigType CanSM_NetworkConfigs[] = {\n")
    for idx, network in enumerate(cfg["Networks"]):
        C.write("  {\n")
        C.write("    %s, /* UserGetBusOffDelayFnc */\n" % ("NULL"))
        C.write("    CANSM_CONVERT_MS_TO_MAIN_CYCLES(%su), /* BorTimeL1 */\n" % (network["BorTimeL1"]))
        C.write("    CANSM_CONVERT_MS_TO_MAIN_CYCLES(%su), /* BorTimeL2 */\n" % (network["BorTimeL2"]))
        C.write("    CANSM_CONVERT_MS_TO_MAIN_CYCLES(%su), /* BorTimeTxEnsured */\n" % (network["BorTimeTxEnsured"]))
        C.write("    CANSM_CONVERT_MS_TO_MAIN_CYCLES(%su), /* TxRecoveryTime */\n" % (network["TxRecoveryTime"]))
        C.write("    %su, /* BorCounterL1ToL2 */\n" % (network["BorCounterL1ToL2"]))
        C.write("#ifdef USE_DEM\n")
        C.write("    %su, /* BusOffEventId */\n" % (network.get("BusOffEventId", 0)))
        C.write("#endif\n")
        C.write(
            "    %su, /* ControllerId */\n" % (int(network.get("ControllerId", idx)))
        )
        C.write(
            "    %su, /* TransceiverId */\n" % (int(network.get("TransceiverId", idx)))
        )
        C.write("#if defined(USE_COMM) || defined(USE_BSWM)\n")
        C.write("    %su, /* ComMHandle */\n" % (idx))
        C.write("#endif\n")
        C.write(
            "    %s, /* BorTxConfirmationPolling */\n" % (str(network.get("BorTxConfirmationPolling", False)).upper())
        )
        C.write("    %s, /* CanTrcvPnEnabled */\n" % (str(network.get("CanTrcvPnEnabled", False)).upper()))
        C.write("  },\n")
    C.write("};\n\n")

    C.write("static CanSM_ChannelContextType CanSm_ChannelContexts[ARRAY_SIZE(CanSM_NetworkConfigs)];\n")

    C.write("const CanSM_ConfigType CanSM_Config = {\n")
    C.write("  CanSM_NetworkConfigs,\n")
    C.write("  CanSm_ChannelContexts,\n")
    C.write("  CanSM_ControllerIdToNetworkIdMap,\n")
    C.write("  CanSM_TransceiverIdToNetworkIdMap,\n")
    C.write("  ARRAY_SIZE(CanSM_NetworkConfigs),\n")
    C.write("  ARRAY_SIZE(CanSM_ControllerIdToNetworkIdMap),\n")
    C.write("  ARRAY_SIZE(CanSM_TransceiverIdToNetworkIdMap),\n")
    C.write("  %su, /* ModeRequestRepetitionMax */\n" % (cfg.get("ModeRequestRepetitionMax", 10)))
    C.write(
        "  CANSM_CONVERT_MS_TO_MAIN_CYCLES(%su), /* RequestRepetitionTime */\n"
        % (cfg.get("RequestRepetitionTime", 1000))
    )
    C.write("};\n")
    C.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    C.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    C.close()


def Gen(cfg):
    dir = os.path.join(os.path.dirname(cfg), "GEN")
    os.makedirs(dir, exist_ok=True)
    with open(cfg) as f:
        cfg = json.load(f)
    Gen_CanSM(cfg, dir)
    return ["%s/CanSM_Cfg.c" % (dir)]
