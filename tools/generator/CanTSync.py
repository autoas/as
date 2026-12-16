# SSAS - Simple Smart Automotive Software
# Copyright (C) 2021 Parai Wang <parai@foxmail.com>

import os
import json
from .helper import GenHeader as GenFileHeader
from .helper import *

__all__ = ["Gen"]

DEFAULT_SYNC_DATA_ID_LIST = list(range(0, 16))
DEFAULT_FUP_DATA_ID_LIST = list(range(16, 32))

ROLE_MAP = {
    "MASTER": "Master",
    "CANTSYN_MASTER": "Master",
    "SLAVE": "Slave",
    "CANTSYN_SLAVE": "Slave",
}

CRC_MAP = {
    "IGNORED": "CANTSYN_CRC_IGNORED",
    "CANTSYN_CRC_IGNORED": "CANTSYN_CRC_IGNORED",
    "NOT_VALIDATED": "CANTSYN_CRC_NOT_VALIDATED",
    "CANTSYN_CRC_NOT_VALIDATED": "CANTSYN_CRC_NOT_VALIDATED",
    "OPTIONAL": "CANTSYN_CRC_OPTIONAL",
    "CANTSYN_CRC_OPTIONAL": "CANTSYN_CRC_OPTIONAL",
    "VALIDATED": "CANTSYN_CRC_VALIDATED",
    "CANTSYN_CRC_VALIDATED": "CANTSYN_CRC_VALIDATED",
    "MANDATORY": "CANTSYN_CRC_VALIDATED",
    "CANTSYN_CRC_MANDATORY": "CANTSYN_CRC_VALIDATED",
}


def Bool(value, default=False):
    if value is None:
        return "TRUE" if default else "FALSE"
    if isinstance(value, bool):
        return "TRUE" if value else "FALSE"
    if isinstance(value, str):
        s = value.strip().upper()
        if s in ("TRUE", "YES", "ON", "1"):
            return "TRUE"
        if s in ("FALSE", "NO", "OFF", "0"):
            return "FALSE"
        raise Exception("invalid boolean value: %s" % (value))
    return "TRUE" if toNum(value) else "FALSE"


def Num(value, default):
    if value is None:
        return default
    if isinstance(value, str):
        return value
    return "%su" % (value)


def ToInt(value):
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, int):
        return value
    s = str(value).strip()
    while 0 < len(s) and s[-1] in "uUlL":
        s = s[:-1]
    try:
        return int(s, 0)
    except Exception:
        return 0


def Ms(value, default=0):
    if value is None:
        return "%su" % (default)
    if isinstance(value, str):
        return value
    return "%su" % (value)


def CName(name):
    s = str(name).strip()
    s = "".join([c if (c.isalnum() or "_" == c) else "_" for c in s])
    if 0 == len(s):
        raise Exception("empty domain Name")
    if s[0].isdigit():
        s = "_" + s
    return s


def RoleOf(domain):
    value = domain.get("Role", domain.get("Type", domain.get("DomainType", None)))
    if value is None:
        raise Exception("global time domain requires Role: Master or Slave")
    key = str(value).strip().upper().replace("-", "_")
    if key not in ROLE_MAP:
        raise Exception("unsupported CanTSyn domain Role: %s" % (value))
    return ROLE_MAP[key]


def CrcValidated(value):
    if value is None:
        return CRC_MAP["IGNORED"]
    if isinstance(value, int):
        return "0x%02Xu" % (value)
    key = str(value).strip().upper().replace("-", "_")
    if key in CRC_MAP:
        return CRC_MAP[key]
    raise Exception("unsupported RxCrcValidated value: %s" % (value))


def DataIdList(value, default):
    data = list(default if value is None else value)
    if len(data) > 16:
        raise Exception("DataIdList has more than 16 entries")
    while len(data) < 16:
        data.append(0)
    for x in data:
        if (not isinstance(x, int)) or (x < 0) or (x > 255):
            raise Exception("invalid DataIdList entry: %s" % (x))
    return data


def TxPduIdOf(domain):
    if "TxPduId" in domain:
        return Num(domain["TxPduId"], "CANIF_CANTSYN_TX")
    if "TxPdu" in domain:
        return "CANIF_%s" % (toMacro(domain["TxPdu"]))
    return "CANIF_CANTSYN_TX"


def ControllerIdOf(domain, index):
    # ControllerId is optional; by default the domain index is used.
    return ToInt(domain.get("ControllerId", index))


def NumOfControllerIds(cfg, domains):
    if "NumOfControllerIds" in cfg:
        return Num(cfg["NumOfControllerIds"], "1u")
    maxId = 0
    for index, domain in enumerate(domains):
        ctrlId = ControllerIdOf(domain, index)
        if ctrlId > maxId:
            maxId = ctrlId
    return "%su" % (maxId + 1)


def ControllerIdToDomainIdMap(items):
    mapping = []
    for index, (src, role, name) in enumerate(items):
        if "Master" != role:
            continue
        ctrlId = ControllerIdOf(src, index)
        if ctrlId > 0xFF:
            raise Exception("CanTSyn ControllerId %d is larger than 0xFF" % (ctrlId))
        if ctrlId >= len(mapping):
            mapping.extend([0xFF] * (ctrlId + 1 - len(mapping)))
        if 0xFF != mapping[ctrlId]:
            raise Exception("CanTSyn duplicated master ControllerId %d" % (ctrlId))
        mapping[ctrlId] = index
    if 0 == len(mapping):
        mapping.append(0xFF)  # keep the array non-empty for slave-only configurations
    return mapping


def GenCfgHeader(H, cfg):
    GenFileHeader(H)
    H.write("#ifndef CANTSYN_CFG_H\n")
    H.write("#define CANTSYN_CFG_H\n")
    H.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    H.write("/* ================================ [ MACROS    ] ============================================== */\n")
    H.write("#ifndef CANTSYN_MAIN_FUNCTION_PERIOD\n")
    H.write("#define CANTSYN_MAIN_FUNCTION_PERIOD %su\n" % (ToInt(cfg.get("MainFunctionPeriod", 10))))
    H.write("#endif\n\n")
    H.write("#define CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(x) \\\n")
    H.write("  ((x + CANTSYN_MAIN_FUNCTION_PERIOD - 1u) / CANTSYN_MAIN_FUNCTION_PERIOD)\n\n")
    H.write("/* ================================ [ TYPES     ] ============================================== */\n")
    H.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    H.write("/* ================================ [ DATAS     ] ============================================== */\n")
    H.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    H.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    H.write("#endif /* CANTSYN_CFG_H */\n")


def Gen_CanTSync(cfg, dir):
    domains = cfg.get("Domains", cfg.get("GlobalTimeDomains", []))
    if 0 == len(domains):
        raise Exception("CanTSyn configuration requires at least one global time domain")

    names = []
    items = []
    for index, src in enumerate(domains):
        role = RoleOf(src)
        name = CName(src.get("Name", "%s%d" % (role, index)))
        if name in names:
            raise Exception("duplicated CanTSyn domain Name: %s" % (name))
        names.append(name)
        items.append((src, role, name))

    H = open("%s/CanTSyn_Cfg.h" % (dir), "w")
    GenCfgHeader(H, cfg)
    H.close()

    C = open("%s/CanTSyn_Cfg.c" % (dir), "w")
    GenFileHeader(C)
    C.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    C.write("#ifdef USE_CANIF\n")
    C.write('#include "CanIf_Cfg.h"\n')
    C.write("#endif\n")
    C.write('#include "CanTSyn_Cfg.h"\n')
    C.write('#include "CanTSyn_Priv.h"\n')
    C.write('#include "CanTSyn.h"\n')
    C.write("/* ================================ [ MACROS    ] ============================================== */\n")
    C.write("/* ================================ [ TYPES     ] ============================================== */\n")
    C.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    C.write("/* ================================ [ DATAS     ] ============================================== */\n")

    for src, role, name in items:
        if "Master" == role:
            C.write("static CanTSyn_MasterContextType CanTSyn_%sContext;\n" % (name))
        else:
            C.write("static CanTSyn_SlaveContextType CanTSyn_%sContext;\n" % (name))

    C.write("\n")
    controllerIdMap = ControllerIdToDomainIdMap(items)
    if ("NumOfControllerIds" in cfg) and (ToInt(cfg["NumOfControllerIds"]) < len(controllerIdMap)):
        raise Exception("CanTSyn NumOfControllerIds is smaller than the master ControllerId map")

    C.write("static const uint8_t CanTSyn_ControllerIdToDomainIdMap[] = {\n")
    for controllerId, domainId in enumerate(controllerIdMap):
        C.write("  %su, /* ControllerId %u */\n" % (domainId, controllerId))
    C.write("};\n\n")

    for src, role, name in items:
        syncIds = DataIdList(src.get("SyncDataIdList", None), DEFAULT_SYNC_DATA_ID_LIST)
        fupIds = DataIdList(src.get("FupDataIdList", None), DEFAULT_FUP_DATA_ID_LIST)
        C.write("static const uint8_t CanTSyn_%sSyncDataIdList[%su] = {" % (name, 16))
        C.write(", ".join(["%su" % (x) for x in syncIds]))
        C.write("};\n")
        C.write("static const uint8_t CanTSyn_%sFupDataIdList[%su] = {" % (name, 16))
        C.write(", ".join(["%su" % (x) for x in fupIds]))
        C.write("};\n\n")

    for src, role, name in items:
        if "Master" == role:
            C.write("static const CanTSyn_GlobalTimeMasterType CanTSyn_%s = {\n" % (name))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* CyclicMsgResumeTime */\n" %
                    (Ms(src.get("CyclicMsgResumeTime"), 2000)))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* GlobalTimeDebounceTime */\n" %
                    (Ms(src.get("GlobalTimeDebounceTime"), 100)))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* GlobalTimeTxPeriod */\n" %
                    (Ms(src.get("GlobalTimeTxPeriod"), 5000)))
            C.write("  %s, /* TxPduId */\n" % (TxPduIdOf(src)))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* TxConfirmationTimeout */\n" %
                    (Ms(src.get("TxConfirmationTimeout"), 2000)))
            C.write("  %s, /* SyncTransmissionsPerCycle */\n" %
                    (Num(src.get("SyncTransmissionsPerCycle", 0), "0u")))
            C.write("  CanTSyn_%sSyncDataIdList, /* SyncDataIdList */\n" % (name))
            C.write("  CanTSyn_%sFupDataIdList, /* FupDataIdList */\n" % (name))
            C.write("  %s, /* GlobalTimeTxCrcSecured */\n" % (Bool(src.get("GlobalTimeTxCrcSecured"), True)))
            C.write("  %s, /* ImmediateTimeSync */\n" % (Bool(src.get("ImmediateTimeSync"), True)))
            C.write("  %s, /* TxTmacCalculated */\n" % (Bool(src.get("TxTmacCalculated"), True)))
            C.write("};\n\n")
        else:
            C.write("static const CanTSyn_GlobalTimeSlaveType CanTSyn_%s = {\n" % (name))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* GlobalTimeFollowUpTimeout */\n" %
                    (Ms(src.get("GlobalTimeFollowUpTimeout"), 100)))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* GlobalTimeMinMsgGap */\n" %
                    (Ms(src.get("GlobalTimeMinMsgGap"), 10)))
            C.write("  %s, /* GlobalTimeSequenceCounterJumpWidth */\n" %
                    (Num(src.get("GlobalTimeSequenceCounterJumpWidth", 3), "3u")))
            C.write("  %s, /* GlobalTimeSequenceCounterHysteresis */\n" %
                    (Num(src.get("GlobalTimeSequenceCounterHysteresis", 0), "0u")))
            C.write("  CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(%s), /* GlobalTimeRxDebounceTime */\n" %
                    (Ms(src.get("GlobalTimeRxDebounceTime"), 0)))
            C.write("  %s, /* RxCrcValidated */\n" % (CrcValidated(src.get("RxCrcValidated", None))))
            C.write("  %s, /* RxTmacValidated */\n" % (Bool(src.get("RxTmacValidated"), False)))
            C.write("  CanTSyn_%sSyncDataIdList, /* SyncDataIdList */\n" % (name))
            C.write("  CanTSyn_%sFupDataIdList, /* FupDataIdList */\n" % (name))
            C.write("};\n\n")

    C.write("static const CanTSyn_GlobalTimeDomainType CanTSyn_GlobalTimeDomains[] = {\n")
    for src, role, name in items:
        C.write("  {\n")
        C.write("    {{&CanTSyn_%sContext, &CanTSyn_%s}},\n" % (name, name))
        C.write("    %s, /* EnableTimeValidation */\n" % (Bool(src.get("EnableTimeValidation"), False)))
        C.write("    %s, /* GlobalTimeDomainId */\n" % (Num(src.get("GlobalTimeDomainId", 0), "0u")))
        C.write("    %s, /* GlobalTimeNetworkSegmentId */\n" %
                (Num(src.get("GlobalTimeNetworkSegmentId", 0), "0u")))
        C.write("    %s, /* GlobalTimeSecureTmacLength */\n" %
                (Num(src.get("GlobalTimeSecureTmacLength", 0), "0u")))
        C.write("    %s, /* UseExtendedMsgFormat */\n" % (Bool(src.get("UseExtendedMsgFormat"), False)))
        C.write("    %s, /* SynchronizedTimeBaseRef */\n" %
                (Num(src.get("SynchronizedTimeBaseRef", 0), "0u")))
        C.write("    CANTSYN_%s,\n" % (role.upper()))
        C.write("  },\n")
    C.write("};\n\n")

    C.write("const CanTSyn_ConfigType CanTSyn_Config = {\n")
    C.write("  CanTSyn_GlobalTimeDomains,\n")
    C.write("  CanTSyn_ControllerIdToDomainIdMap,\n")
    C.write("  ARRAY_SIZE(CanTSyn_GlobalTimeDomains),\n")
    C.write("  %s, /* NumOfControllerIds */\n" % (NumOfControllerIds(cfg, domains)))
    C.write("};\n")
    C.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    C.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    C.close()


def Gen(cfg):
    dir = os.path.join(os.path.dirname(cfg), "GEN")
    os.makedirs(dir, exist_ok=True)
    with open(cfg) as f:
        cfg = json.load(f)
    Gen_CanTSync(cfg, dir)
    return ["%s/CanTSyn_Cfg.c" % (dir)]
