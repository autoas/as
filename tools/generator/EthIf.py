# SSAS - Simple Smart Automotive Software
# Copyright (C) 2026 Parai Wang <parai@foxmail.com>

import os
import json
from .helper import *

__all__ = ["Gen"]


def Gen_EthIf(cfg, dir):
    controllers = cfg["Controllers"]

    H = open("%s/EthIf_Cfg.h" % (dir), "w")
    GenHeader(H)
    H.write("#ifndef ETHIF_CFG_H\n")
    H.write("#define ETHIF_CFG_H\n")
    H.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    H.write('#include "EthIf.h"\n')
    H.write("/* ================================ [ MACROS    ] ============================================== */\n")
    H.write("#define ETHIF_NUM_OF_CONTROLLERS %su\n" % (len(controllers)))
    H.write("/* ================================ [ TYPES     ] ============================================== */\n")
    H.write("typedef struct {\n")
    H.write("  Eth_ModeType CtrlMode;\n")
    H.write("  boolean LinkUp;\n")
    H.write("} EthIf_CtrlContextType;\n\n")
    H.write("typedef struct EthIf_CtrlConfig_s {\n")
    H.write("  EthIf_CtrlContextType *Context;\n")
    H.write("  const Eth_FrameType *FrameTypes;\n")
    H.write("  uint16 MainFunctionPeriod;\n")
    H.write("  uint8 EthIfCtrlIdx;\n")
    H.write("  uint8 EthCtrlIdx;\n")
    H.write("  uint8 PhysControllerIdx;\n")
    H.write("  uint8 RxQueueIdx;\n")
    H.write("  uint8 NumOfFrameTypes;\n")
    H.write("} EthIf_CtrlConfigType;\n\n")
    H.write("struct EthIf_Config_s {\n")
    H.write("  uint8 NumOfControllers;\n")
    H.write("  const EthIf_CtrlConfigType *CtrlConfigs;\n")
    H.write("};\n")
    H.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    H.write("/* ================================ [ DATAS     ] ============================================== */\n")
    H.write("extern const EthIf_ConfigType EthIf_Config;\n")
    H.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    H.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    H.write("#endif /* ETHIF_CFG_H */\n")
    H.close()

    C = open("%s/EthIf_Cfg.c" % (dir), "w")
    GenHeader(C)
    C.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    C.write('#include "EthIf_Cfg.h"\n')
    C.write("/* ================================ [ MACROS    ] ============================================== */\n")
    C.write("/* ================================ [ TYPES     ] ============================================== */\n")
    C.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    C.write("/* ================================ [ DATAS     ] ============================================== */\n")
    defaultFrameTypes = ["ETH_FRAME_TYPE_IPV4", "ETH_FRAME_TYPE_ARP",
                         "ETH_FRAME_TYPE_IPV6", "ETH_FRAME_TYPE_VLAN"]
    for i, ctl in enumerate(controllers):
        C.write("static EthIf_CtrlContextType ethIfContext%s;\n" % (i))
    for i, ctl in enumerate(controllers):
        types = ctl.get("FrameTypes", defaultFrameTypes)
        C.write("static const Eth_FrameType ethIfFrameTypes%s[] = {\n" % (i))
        C.write("  %s\n" % (", ".join(types)))
        C.write("};\n")
    C.write("static const EthIf_CtrlConfigType ethIfCtrlConfigs[] = {\n")
    for i, ctl in enumerate(controllers):
        types = ctl.get("FrameTypes", defaultFrameTypes)
        C.write("  { /* %s */\n" % (ctl["Name"]))
        C.write("    &ethIfContext%s, ethIfFrameTypes%s,\n" % (i, i))
        C.write("    %su, %su, %su, %su, %su, %su\n" % (
            ctl.get("MainFunctionPeriod", 1), ctl["EthIfCtrlIdx"], ctl["EthCtrlIdx"],
            ctl.get("PhysControllerIdx", ctl["EthCtrlIdx"]), ctl.get("RxQueueIdx", 0),
            len(types)))
        C.write("  },\n")
    C.write("};\n")
    C.write("const EthIf_ConfigType EthIf_Config = {\n")
    C.write("  %su, ethIfCtrlConfigs\n" % (len(controllers)))
    C.write("};\n")
    C.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    C.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    C.close()
    return {"EthIf": ["%s/EthIf_Cfg.c" % (dir)]}


def Gen(cfg):
    dir = os.path.join(os.path.dirname(cfg), "GEN")
    os.makedirs(dir, exist_ok=True)
    with open(cfg) as f:
        cfg = json.load(f)
    return Gen_EthIf(cfg, dir)
