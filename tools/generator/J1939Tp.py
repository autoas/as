# SSAS - Simple Smart Automotive Software
# Copyright (C) 2024 Parai Wang <parai@foxmail.com>

import os
import json
from .helper import *

__all__ = ["Gen"]


def Gen_J1939Tp(cfg, dir):
    H = open("%s/J1939Tp_Cfg.h" % (dir), "w")
    GenHeader(H)
    H.write("#ifndef J1939TP_CFG_H\n")
    H.write("#define J1939TP_CFG_H\n")
    H.write("/* ================================ [ MACROS    ] ============================================== */\n")
    H.write("/*\n")
    H.write(" * ID namespaces below are independent; identical numeric values are normal.\n")
    H.write(" * Do not use a macro from one namespace where another one is required.\n")
    H.write(" *   J1939TP_CHL_<name>_TX/RX : channel index, for J1939Tp_Init*Channel() and\n")
    H.write(" *     J1939Tp_MainFunction_*Channel().\n")
    H.write(" *   J1939TP_<NSdu>_TX : TP N-SDU id (index of J1939Tp_TxNSdus[]), pass to\n")
    H.write(" *     J1939Tp_Transmit() / PduR_J1939TpTransmit(). This is the only family\n")
    H.write(" *     for the transmit API.\n")
    H.write(" *   J1939TP_<NSdu>_RX : TP N-SDU id for PduR J1939Tp -> upper layer routing\n")
    H.write(" *     (PduR_J1939TpRxIndication()); it is NOT a CanIf PDU id.\n")
    H.write(" *   J1939TP_<name>_CM_TX/_DT_TX and J1939TP_<PG>_DIRECT_TX : CanIf Tx N-PDU\n")
    H.write(" *     id; CanIf passes it to J1939Tp_TxConfirmation().\n")
    H.write(" *   J1939TP_<name>_CM_RX/_DT_RX and J1939TP_<PG>_DIRECT_RX : CanIf Rx N-PDU\n")
    H.write(" *     id; CanIf passes it to J1939Tp_RxIndication().\n")
    H.write(" */\n")
    definedMacros = {}

    def WriteDefine(name, value, comment=None):
        if name in definedMacros:
            if definedMacros[name] != value:
                raise ValueError("J1939Tp: conflicting macro %s (%s != %s)" %
                                 (name, definedMacros[name], value))
        else:
            definedMacros[name] = value
            if comment is not None:
                H.write("/* %s */\n" % (comment))
            H.write("#define %s %s\n" % (name, value))

    TxId = 0
    TxPdusInfo = []
    TxPgInfos = []
    TxNSdus = []
    txNSduId = 0
    RxId = 0
    RxPdusInfo = []
    RxPgInfos = []
    rxNSduId = 0

    for i, chl in enumerate(cfg.get("TxChannels", [])):
        name = chl["Name"]
        pgs = chl.get("TxPgs")
        if not pgs:
            pgs = [{"Name": name, "PgPGN": chl.get("PgPGN", 0), "NSdu": name}]
        chl["_TxPgs"] = pgs
        chl["_FirstPgIndex"] = len(TxPgInfos)
        WriteDefine("J1939TP_CHL_%s_TX" % (name), "%su" % (i),
                    "TX channel index: J1939Tp_InitTxChannel()/J1939Tp_MainFunction_TxChannel()")
        H.write("\n")
        baseDirectTxId = TxId + 2
        for pgIndex, pg in enumerate(pgs):
            nsdu = pg.get("NSdu", pg["Name"])
            directName = pg["Name"]
            directId = baseDirectTxId if pgIndex == 0 else None
            WriteDefine("J1939TP_%s_TX" % (nsdu), "%su" % (txNSduId),
                        "TX TP N-SDU id (J1939Tp_TxNSdus[] index): pass to J1939Tp_Transmit()")
            TxPgInfos.append({
                "Channel": i,
                "Name": pg["Name"],
                "PgPGN": pg.get("PgPGN", 0),
                "NSdu": nsdu,
                "NSduIndex": txNSduId,
                "PgIndex": pgIndex,
                "DirectName": directName,
                "DirectPduId": directId,
            })
            TxNSdus.append({"Name": nsdu, "Channel": i, "PgIndex": pgIndex})
            txNSduId += 1
        H.write("\n")
        WriteDefine("J1939TP_%s_CM_TX" % (name), "%su" % (TxId),
                    "CanIf Tx N-PDU id: TP.CM of this TX channel; CanIf -> J1939Tp_TxConfirmation()")
        WriteDefine("J1939TP_%s_DT_TX" % (name), "%su" % (TxId + 1),
                    "CanIf Tx N-PDU id: TP.DT of this TX channel; CanIf -> J1939Tp_TxConfirmation()")
        TxPdusInfo.append({
            "PduId": TxId,
            "chl": chl,
            "Type": "CM",
            "ctype": "TX",
            "MacroName": name,
            "NSduIndex": 0,
        })
        TxPdusInfo.append({
            "PduId": TxId + 1,
            "chl": chl,
            "Type": "DT",
            "ctype": "TX",
            "MacroName": name,
            "NSduIndex": 0,
        })
        firstPg = TxPgInfos[chl["_FirstPgIndex"]]
        TxPdusInfo.append({
            "PduId": baseDirectTxId,
            "chl": chl,
            "Type": "DIRECT",
            "ctype": "TX",
            "MacroName": firstPg["DirectName"],
            "NSduIndex": firstPg["NSduIndex"],
        })
        TxId = TxId + 3
        protocol = chl["Protocol"]
        if protocol == "CMDT":
            # CM packets received for this TX channel (CTS/EOMA/ABORT from the
            # responder): routed as a TX channel entry, named "<name>_CM_RX"
            WriteDefine("J1939TP_%s_CM_RX" % (name), "%su" % (RxId),
                        "CanIf Rx N-PDU id: CTS/EOMA/ABORT for this TX channel; CanIf -> J1939Tp_RxIndication()")
            RxPdusInfo.append({
                "PduId": RxId,
                "chl": chl,
                "Type": "CM",
                "ctype": "TX",
                "Suffix": "RX",
                "MacroName": name,
                "PgIndex": 0,
            })
            RxId = RxId + 1
        H.write("\n")

    for i, chl in enumerate(cfg.get("RxChannels", [])):
        name = chl["Name"]
        pgs = chl.get("RxPgs")
        hasPgs = bool(pgs)
        if not hasPgs:
            pgs = [{
                "Name": name,
                "PgPGN": chl.get("PgPGN", 0),
                "NSdu": name,
            }]
        chl["_RxPgs"] = pgs
        chl["_FirstRxPgIndex"] = len(RxPgInfos)
        H.write("\n")
        WriteDefine("J1939TP_CHL_%s_RX" % (name), "%su" % (i),
                    "RX channel index: J1939Tp_InitRxChannel()/J1939Tp_MainFunction_RxChannel()")
        H.write("\n")
        baseDirectRxId = RxId + 2
        for pgIndex, pg in enumerate(pgs):
            nsdu = pg.get("NSdu", pg["Name"])
            directName = pg["Name"]
            directId = baseDirectRxId if pgIndex == 0 else None
            WriteDefine("J1939TP_%s_RX" % (nsdu), "%su" % (rxNSduId),
                        "PduR RX N-SDU id: J1939Tp -> upper layer; not a CanIf PDU id")
            RxPgInfos.append({
                "Channel": i,
                "Name": pg["Name"],
                "PgPGN": pg.get("PgPGN", 0),
                "NSdu": nsdu,
                "PgIndex": pgIndex,
                "DirectName": directName,
                "DirectPduId": directId,
            })
            rxNSduId += 1
        WriteDefine("J1939TP_%s_CM_RX" % (name), "%su" % (RxId),
                    "CanIf Rx N-PDU id: TP.CM of this RX channel; CanIf -> J1939Tp_RxIndication()")
        WriteDefine("J1939TP_%s_DT_RX" % (name), "%su" % (RxId + 1),
                    "CanIf Rx N-PDU id: TP.DT of this RX channel; CanIf -> J1939Tp_RxIndication()")
        RxPdusInfo.append({
            "PduId": RxId,
            "chl": chl,
            "Type": "CM",
            "ctype": "RX",
            "MacroName": name,
            "PgIndex": 0,
        })
        RxPdusInfo.append({
            "PduId": RxId + 1,
            "chl": chl,
            "Type": "DT",
            "ctype": "RX",
            "MacroName": name,
            "PgIndex": 0,
        })
        firstRxPg = RxPgInfos[chl["_FirstRxPgIndex"]]
        RxPdusInfo.append({
            "PduId": baseDirectRxId,
            "chl": chl,
            "Type": "DIRECT",
            "ctype": "RX",
            "MacroName": firstRxPg["DirectName"],
            "PgIndex": firstRxPg["PgIndex"],
        })
        RxId = RxId + 3
        protocol = chl["Protocol"]
        if protocol == "CMDT":
            # CM packets transmitted by this RX channel (CTS/EOMA/ABORT to the
            # originator): routed as an RX channel entry, named "<name>_CM_TX"
            WriteDefine("J1939TP_%s_CM_TX" % (name), "%su" % (TxId),
                        "CanIf Tx N-PDU id: CTS/EOMA/ABORT for this RX channel; CanIf -> J1939Tp_TxConfirmation()")
            TxPdusInfo.append({
                "PduId": TxId,
                "chl": chl,
                "Type": "CM",
                "ctype": "RX",
                "Suffix": "TX",
                "MacroName": name,
                "PgIndex": 0,
            })
            TxId = TxId + 1
        H.write("\n")

    # Additional DIRECT N-PDUs are appended after the channel-level tables so
    # that the PDU ids of existing configurations stay unchanged.
    extraTxId = TxId
    for pg in TxPgInfos:
        if pg["DirectPduId"] is None:
            pg["DirectPduId"] = extraTxId
            TxPdusInfo.append({
                "PduId": extraTxId,
                "chl": cfg["TxChannels"][pg["Channel"]],
                "Type": "DIRECT",
                "ctype": "TX",
                "MacroName": pg["DirectName"],
                "NSduIndex": pg["NSduIndex"],
            })
            extraTxId = extraTxId + 1
        WriteDefine("J1939TP_%s_DIRECT_TX" % (pg["DirectName"]),
                    "%su" % (pg["DirectPduId"]),
                    "CanIf Tx N-PDU id: DIRECT frame of this PG (no TP header); CanIf -> J1939Tp_TxConfirmation()")

    extraRxId = RxId
    for pg in RxPgInfos:
        if pg["DirectPduId"] is None:
            pg["DirectPduId"] = extraRxId
            RxPdusInfo.append({
                "PduId": extraRxId,
                "chl": cfg["RxChannels"][pg["Channel"]],
                "Type": "DIRECT",
                "ctype": "RX",
                "MacroName": pg["DirectName"],
                "PgIndex": pg["PgIndex"],
            })
            extraRxId = extraRxId + 1
        WriteDefine("J1939TP_%s_DIRECT_RX" % (pg["DirectName"]),
                    "%su" % (pg["DirectPduId"]),
                    "CanIf Rx N-PDU id: DIRECT frame of this PG (no TP header); CanIf -> J1939Tp_RxIndication()")

    H.write("\n")
    H.write("#ifndef J1939TP_MAIN_FUNCTION_PERIOD\n")
    H.write("#define J1939TP_MAIN_FUNCTION_PERIOD %su\n" % (cfg.get("MainFunctionPeriod", 10)))
    H.write("#endif\n")
    H.write("#define J1939TP_CONVERT_MS_TO_MAIN_CYCLES(x)  \\\n")
    H.write("  ((x + J1939TP_MAIN_FUNCTION_PERIOD - 1u) / J1939TP_MAIN_FUNCTION_PERIOD)\n")
    H.write("%s#define J1939TP_USE_PB_CONFIG\n\n" %
            ("" if cfg.get("UsePostBuildConfig", False) else "// "))
    H.write("/* ================================ [ TYPES     ] ============================================== */\n")
    H.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    H.write("/* ================================ [ DATAS     ] ============================================== */\n")
    H.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    H.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    H.write("#endif /* J1939TP_CFG_H */\n")
    H.close()

    C = open("%s/J1939Tp_Cfg.c" % (dir), "w")
    GenHeader(C)
    C.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    C.write('#include "CanIf_Cfg.h"\n')
    C.write('#include "PduR_Cfg.h"\n')
    C.write('#include "J1939Tp_Cfg.h"\n')
    C.write('#include "J1939Tp.h"\n')
    C.write('#include "J1939Tp_Priv.h"\n')
    C.write("/* ================================ [ MACROS    ] ============================================== */\n")
    C.write("#ifndef J1939TP_LINK_LAYER_DATA_LENGTH\n")
    C.write("#define J1939TP_LINK_LAYER_DATA_LENGTH 8\n")
    C.write("#endif\n\n")
    C.write("/* ================================ [ TYPES     ] ============================================== */\n")
    C.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    C.write("/* ================================ [ DATAS     ] ============================================== */\n")
    numRxChls = len(cfg.get("RxChannels", []))
    numTxChls = len(cfg.get("TxChannels", []))
    if numRxChls > 0:
        C.write("static J1939Tp_RxChannelContextType J1939Tp_RxChannelContexts[%s];\n" %
                (numRxChls))
        for chl in cfg["RxChannels"]:
            C.write("static uint8_t u8Rx%sData[%s];\n" %
                    (chl["Name"], chl.get("LinkLayerDataLength",
                                          chl.get("LL_DL", "J1939TP_LINK_LAYER_DATA_LENGTH"))))
        if len(RxPgInfos) > 0:
            C.write("static J1939Tp_RxPgType J1939Tp_RxPgs[%s] = {\n" % (len(RxPgInfos)))
            for pg in RxPgInfos:
                C.write("  { /* %s */ %su, PDUR_%s_RX },\n" %
                        (pg["Name"], pg["PgPGN"], pg["NSdu"]))
            C.write("};\n\n")
        C.write("static const J1939Tp_RxChannelType J1939Tp_RxChannels[] = {\n")
        for i, chl in enumerate(cfg["RxChannels"]):
            name = chl["Name"]
            C.write("  { /* %s */\n" % (name))
            C.write("    &J1939Tp_RxChannelContexts[%s],\n" % (i))
            C.write("    u8Rx%sData,\n" % (chl["Name"]))
            if len(chl["_RxPgs"]) > 0:
                C.write("    &J1939Tp_RxPgs[%s],\n" % (chl["_FirstRxPgIndex"]))
                C.write("    /* NumOfRxPgs */ %su,\n" % (len(chl["_RxPgs"])))
            else:
                C.write("    NULL,\n")
                C.write("    /* NumOfRxPgs */ 0u,\n")
            protocol = chl["Protocol"]
            if protocol == "CMDT":
                C.write("    /* CanIf_TxCmNPdu */ CANIF_%s_CM_TX,\n" % (name))
            else:
                C.write("    /* CanIf_TxCmNPdu */ (PduIdType)-1,\n")
            C.write("    /* Tr */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("Tr", 200)))
            C.write("    /* T1 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T1", 750)))
            C.write("    /* T2 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T2", 1250)))
            C.write("    /* T3 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T3", 1250)))
            C.write("    /* T4 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T4", 1050)))
            C.write("    /* RxProtocol */ J1939TP_PROTOCOL_%s,\n" % (protocol))
            C.write("    /* RxPacketsPerBlock */ %su,\n" % (chl.get("PacketsPerBlock", 8)))
            C.write("    /* LinkLayerDataLength */ sizeof(u8Rx%sData),\n" % (chl["Name"]))
            C.write("    /* S */ %su,\n" % (chl.get("S", 0)))
            C.write("    /* ADType */ 0u,\n")
            C.write("    %su, /* Padding */\n" % (chl.get("Padding", 0x55)))
            C.write("  },\n")
        C.write("};\n\n")
    if numTxChls > 0:
        C.write("static J1939Tp_TxChannelContextType J1939Tp_TxChannelContexts[%s];\n" %
                (numTxChls))
        for chl in cfg["TxChannels"]:
            C.write("static uint8_t u8Tx%sData[%s];\n" %
                    (chl["Name"], chl.get("LinkLayerDataLength",
                                          chl.get("LL_DL", "J1939TP_LINK_LAYER_DATA_LENGTH"))))
        C.write("static J1939Tp_TxPgType J1939Tp_TxPgs[%s] = {\n" % (len(TxPgInfos)))
        for pg in TxPgInfos:
            C.write("  { /* %s */ %su, PDUR_%s_TX, CANIF_%s_DIRECT_TX },\n" %
                    (pg["Name"], pg["PgPGN"], pg["NSdu"], pg["DirectName"]))
        C.write("};\n\n")
        C.write("static const J1939Tp_TxNSduType J1939Tp_TxNSdus[] = {\n")
        for nsdu in TxNSdus:
            C.write("  { /* %s */ %su, %su },\n" %
                    (nsdu["Name"], nsdu["Channel"], nsdu["PgIndex"]))
        C.write("};\n\n")
        C.write("static const J1939Tp_TxChannelType J1939Tp_TxChannels[] = {\n")
        for i, chl in enumerate(cfg["TxChannels"]):
            name = chl["Name"]
            C.write("  { /* %s */\n" % (name))
            C.write("    &J1939Tp_TxChannelContexts[%s],\n" % (i))
            C.write("    u8Tx%sData,\n" % (chl["Name"]))
            C.write("    &J1939Tp_TxPgs[%s],\n" % (chl["_FirstPgIndex"]))
            C.write("    /* NumOfTxPgs */ %su,\n" % (len(chl["_TxPgs"])))
            C.write("    /* CanIf_TxCmNPdu */ CANIF_%s_CM_TX,\n" % (name))
            C.write("    /* CanIf_TxDtNPdu */ CANIF_%s_DT_TX,\n" % (name))
            C.write("    /* STMin */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("STMin", 10)))
            C.write("    /* Tr */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("Tr", 200)))
            C.write("    /* T1 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T1", 750)))
            C.write("    /* T2 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T2", 1250)))
            C.write("    /* T3 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T3", 1250)))
            C.write("    /* T4 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T4", 1050)))
            C.write("    /* T5 */ J1939TP_CONVERT_MS_TO_MAIN_CYCLES(%su),\n" %
                    (chl.get("T5", 3000)))
            C.write("    /* TxProtocol */ J1939TP_PROTOCOL_%s,\n" % (chl["Protocol"]))
            C.write("    /* TxPacketsPerBlock */ %su,\n" % (chl.get("PacketsPerBlock", 8)))
            C.write("    /* LinkLayerDataLength */ sizeof(u8Tx%sData),\n" % (chl["Name"]))
            C.write("    /* S */ %su,\n" % (chl.get("S", 0)))
            C.write("    /* ADType */ 0u,\n")
            C.write("    %su, /* Padding */\n" % (chl.get("Padding", 0x55)))
            C.write("  },\n")
        C.write("};\n\n")
    for pdu in TxPdusInfo + RxPdusInfo:
        suffix = pdu.get("Suffix", pdu["ctype"])
        macroName = pdu["MacroName"]
        if pdu["ctype"] == "TX":
            C.write(
                "static const J1939Tp_TxPduInfoType J1939Tp_PduInfo_%s_%s_%s = {\n"
                % (macroName, pdu["Type"], suffix))
            C.write("  /* TxChannel */ J1939TP_CHL_%s_TX,\n" % (pdu["chl"]["Name"]))
            C.write("  /* NSduIndex */ %su,\n" % (pdu.get("NSduIndex", 0)))
            C.write("  /* PacketType */ J1939TP_PACKET_%s,\n" % (pdu["Type"]))
            C.write("};\n\n")
        else:
            C.write(
                "static const J1939Tp_RxPduInfoType J1939Tp_PduInfo_%s_%s_%s = {\n"
                % (macroName, pdu["Type"], suffix))
            C.write("    /* RxChannel */ J1939TP_CHL_%s_RX,\n" % (pdu["chl"]["Name"]))
            C.write("    /* PgIndex */ %su,\n" % (pdu.get("PgIndex", 0)))
            C.write("    /* PacketType */ J1939TP_PACKET_%s,\n" % (pdu["Type"]))
            C.write("};\n\n")
    if len(TxPdusInfo) > 0:
        C.write("static const J1939Tp_PduInfoType J1939Tp_TxPduInfos[] = {\n")
        for pdu in TxPdusInfo:
            suffix = pdu.get("Suffix", pdu["ctype"])
            C.write("  {\n")
            C.write("    { &J1939Tp_PduInfo_%s_%s_%s },\n" %
                    (pdu["MacroName"], pdu["Type"], suffix))
            C.write("    J1939TP_%s_CHANNEL,\n" % (pdu["ctype"]))
            C.write("  },\n")
        C.write("};\n\n")
    if len(RxPdusInfo) > 0:
        C.write("static J1939Tp_PduInfoType J1939Tp_RxPduInfos[] = {\n")
        for pdu in RxPdusInfo:
            suffix = pdu.get("Suffix", pdu["ctype"])
            C.write("  {\n")
            C.write("    { &J1939Tp_PduInfo_%s_%s_%s },\n" %
                    (pdu["MacroName"], pdu["Type"], suffix))
            C.write("    J1939TP_%s_CHANNEL,\n" % (pdu["ctype"]))
            C.write("  },\n")
        C.write("};\n\n")
    C.write("const J1939Tp_ConfigType J1939Tp_Config = {\n")
    if numRxChls > 0:
        C.write("  J1939Tp_RxChannels,\n")
    else:
        C.write("  NULL,\n")
    if numTxChls > 0:
        C.write("  J1939Tp_TxChannels,\n")
    else:
        C.write("  NULL,\n")
    if len(TxNSdus) > 0:
        C.write("  J1939Tp_TxNSdus,\n")
    else:
        C.write("  NULL,\n")
    if len(RxPdusInfo) > 0:
        C.write("  J1939Tp_RxPduInfos,\n")
    else:
        C.write("  NULL,\n")
    if len(TxPdusInfo) > 0:
        C.write("  J1939Tp_TxPduInfos,\n")
    else:
        C.write("  NULL,\n")
    C.write("  %s,\n" % (numRxChls))
    C.write("  %s,\n" % (numTxChls))
    C.write("  %s,\n" % (len(TxNSdus)))
    C.write("  %s,\n" % (len(RxPdusInfo)))
    C.write("  %s,\n" % (len(TxPdusInfo)))
    C.write("};\n\n")
    C.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    C.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    C.close()


def Gen(cfg):
    dir = os.path.join(os.path.dirname(cfg), "GEN")
    os.makedirs(dir, exist_ok=True)
    with open(cfg) as f:
        cfg = json.load(f)
    Gen_J1939Tp(cfg, dir)
    return ["%s/J1939Tp_Cfg.c" % (dir)]
