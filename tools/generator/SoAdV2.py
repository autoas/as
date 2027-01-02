# SSAS - Simple Smart Automotive Software
# Copyright (C) 2026 Parai Wang <parai@foxmail.com>

import os
import json
from .helper import *

__all__ = ["Gen"]


def ipv4Macro(addr):
    parts = [int(x) for x in addr.split(".")]
    return "TCPIP_IPV4_ADDR(%d,%d,%d,%d)" % tuple(parts)


SOAD_INVALID_STR = "SOAD_IDX_INVALID"


def writeFields(C, fields, indent="  "):
    for val, member in fields:
        C.write("%s%s, /* %s */\n" % (indent, val, member))


def mapSize(ids, name, maxSize=4096):
    valid = [int(x) for x in ids if 0 <= int(x) < 0xFF00]
    size = max(valid) + 1 if valid else 1
    if size > maxSize:
        raise Exception("%s is too sparse (%d), aborting dense map generation" % (name, size))
    return size


UPPER_CALLBACKS = [
    ("IfRxIndication", "void (*IfRxIndication)(PduIdType, const PduInfoType*)"),
    ("IfTriggerTransmit", "Std_ReturnType (*IfTriggerTransmit)(PduIdType, PduInfoType*)"),
    ("IfTxConfirmation", "void (*IfTxConfirmation)(PduIdType, Std_ReturnType)"),
    ("TpStartOfReception", "BufReq_ReturnType (*TpStartOfReception)(PduIdType, const PduInfoType*, PduLengthType, PduLengthType*)"),
    ("TpCopyRxData", "BufReq_ReturnType (*TpCopyRxData)(PduIdType, const PduInfoType*, PduLengthType*)"),
    ("TpRxIndication", "void (*TpRxIndication)(PduIdType, Std_ReturnType)"),
    ("TpCopyTxData", "BufReq_ReturnType (*TpCopyTxData)(PduIdType, const PduInfoType*, const RetryInfoType*, PduLengthType*)"),
    ("TpTxConfirmation", "void (*TpTxConfirmation)(PduIdType, Std_ReturnType)"),
    ("SoConModeChg", "void (*SoConModeChg)(SoAd_SoConIdType, SoAd_SoConModeType)"),
]


def Gen_SoAdV2(cfg, dir):
    groups = cfg["SocketConnectionGroups"]
    socons = []
    for gi, g in enumerate(groups):
        for si, sc in enumerate(g["SocketConnections"]):
            s = dict(sc)
            s["GroupIdx"] = gi
            socons.append(s)
    routes = cfg.get("PduRoutes", [])
    socketRoutes = cfg.get("SocketRoutes", [])
    routingGroups = cfg.get("RoutingGroups", [])
    upperLayers = cfg.get("UpperLayers", {})

    # SocketIds are allocated at runtime by the standard TcpIp_SoAdGetSocket()
    # service (lowest free SoAd-owned socket). SoAdV2 finds the owning SoCon /
    # Group by scanning Contexts[].SocketId (the shared UDP socket or TCP
    # listen socket itself is owned by GroupContexts[gi].SocketId).
    pduMapSize = mapSize([r["TxPduId"] for r in routes] +
                         [sc.get("TxPduId", 0xFFFF) for sc in socons], "PduIdToRouteIdxMap")
    rxPduMapSize = mapSize([r["RxPduId"] for r in socketRoutes] +
                           [sc.get("RxPduId", 0xFFFF) for sc in socons], "RxPduIdToSocketRouteIdxMap")

    groupNames = {i: g["Name"].upper() for i, g in enumerate(groups)}
    soconNames = {i: sc["Name"].upper() for i, sc in enumerate(socons)}

    def groupMacro(idx):
        idx = int(idx)
        return "SOAD_GROUP_%s" % groupNames[idx] if idx in groupNames else SOAD_INVALID_STR

    def soconMacro(idx):
        idx = int(idx)
        if idx in soconNames:
            return "SOAD_SOCON_%s" % soconNames[idx]
        return SOAD_INVALID_STR if idx == 0xFFFF else "%su" % idx

    H = open("%s/SoAdV2_Cfg.h" % (dir), "w")
    GenHeader(H)
    H.write("#ifndef SOADV2_CFG_H\n")
    H.write("#define SOADV2_CFG_H\n")
    H.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    H.write('#include "SoAd.h"\n')
    H.write("/* ================================ [ MACROS    ] ============================================== */\n")
    H.write("/* Config capacities (used by SoAd_Config and generated tables). */\n")
    H.write("#define SOAD_NUM_OF_SOCONS %su\n" % (len(socons)))
    H.write("#define SOAD_NUM_OF_GROUPS %su\n" % (len(groups)))
    H.write("#define SOAD_NUM_OF_PDU_ROUTES %su\n" % (len(routes)))
    H.write("#define SOAD_NUM_OF_SOCKET_ROUTES %su\n" % (len(socketRoutes)))
    H.write("#define SOAD_NUM_OF_ROUTING_GROUPS %su\n" % (len(routingGroups)))
    H.write("#define SOAD_HEADER_MAX_LEN 8u\n")
    H.write("#define SOAD_ERROR_COUNTER_LIMIT 3u\n")
    H.write("/* Sentinel for absent entries in generated const lookup maps. */\n")
    H.write("#define SOAD_IDX_INVALID 0xFFFFu\n")
    H.write("/* SOAD_GROUP_<NAME>: index into SoAd_Config.Groups[], used as GroupIdx in\n")
    H.write(" * generated SoAdV2_Cfg.c (not a direct public API argument). */\n")
    for gi, g in enumerate(groups):
        H.write("#define SOAD_GROUP_%s %su\n" % (g["Name"].upper(), gi))
    H.write("/* SOAD_SOCON_<NAME>: SoAd_SoConIdType, 1st argument of SoAd_OpenSoCon(),\n")
    H.write(" * SoAd_CloseSoCon(), SoAd_GetSoConMode(), SoAd_RequestIpAddrAssignment(),\n")
    H.write(" * SoAd_SetRemoteAddr(), SoAd_GetRemoteAddr(), SoAd_EnableSpecificRouting(),\n")
    H.write(" * etc.; also returned via SoAd_GetSoConId(), delivered to SoConModeChg(),\n")
    H.write(" * and used as SoConBase for the first SoCon of a group in SoAdV2_Cfg.c. */\n")
    H.write("/* SOAD_SOCKID_<NAME>: legacy alias of SOAD_SOCON_<NAME> (SoAd_Cfg.h semantics),\n")
    H.write(" * used as 1st argument of SoAd_OpenSoCon()/SoAd_CloseSoCon() and as SoConId\n")
    H.write(" * in generated upper-layer configs (DoIP_Cfg.c, Sd_Cfg.c, SomeIp_Cfg.c). */\n")
    H.write("/* SOAD_TX_PID_<NAME>: PduIdType, 1st argument of SoAd_IfTransmit(),\n")
    H.write(" * SoAd_TpTransmit(), SoAd_TpCancelTransmit(), SoAd_GetSoConId(); also the\n")
    H.write(" * TxPduId passed to IfTxConfirmation()/TpTxConfirmation(). */\n")
    for si, sc in enumerate(socons):
        H.write("#define SOAD_SOCON_%s %su\n" % (sc["Name"].upper(), si))
        H.write("#define SOAD_SOCKID_%s %su\n" % (sc["Name"].upper(), si))
        if sc.get("TxPduId", 0xFFFF) != 0xFFFF:
            H.write("#define SOAD_TX_PID_%s %su\n" % (sc["Name"].upper(), sc["TxPduId"]))
    H.write("/* ================================ [ TYPES     ] ============================================== */\n")
    H.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    H.write("/* ================================ [ DATAS     ] ============================================== */\n")
    H.write("extern const SoAd_ConfigType SoAd_Config;\n")
    H.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    H.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    H.write("#endif /* SOADV2_CFG_H */\n")
    H.close()

    # Legacy upper-layer generated configs include "SoAd_Cfg.h" for the
    # SOAD_SOCKID_* / SOAD_TX_PID_* macros; keep one shared header name.
    shim = open("%s/SoAd_Cfg.h" % (dir), "w")
    GenHeader(shim)
    shim.write("#ifndef SOAD_CFG_H\n")
    shim.write("#define SOAD_CFG_H\n")
    shim.write('#include "SoAdV2_Cfg.h"\n')
    shim.write("#endif /* SOAD_CFG_H */\n")
    shim.close()

    C = open("%s/SoAdV2_Cfg.c" % (dir), "w")
    GenHeader(C)
    C.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    C.write('#include "SoAd_Priv.h"\n')
    for layer in upperLayers:
        C.write('#include "%s.h"\n' % (layer))
    C.write("/* ================================ [ MACROS    ] ============================================== */\n")
    C.write("/* ================================ [ TYPES     ] ============================================== */\n")
    C.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    C.write("/* ================================ [ DATAS     ] ============================================== */\n")
    for layer, cbs in upperLayers.items():
        C.write("static const SoAd_UpperLayerCallbacksType SoAd_Upper_%s = {\n" % (layer))
        writeFields(C, [(cbs.get(name, "NULL"), name) for name, decl in UPPER_CALLBACKS])
        C.write("};\n")
    C.write("static SoAd_SocketContextType soAdContexts[SOAD_NUM_OF_SOCONS];\n")
    C.write("static SoAd_GroupContextType soAdGroupContexts[SOAD_NUM_OF_GROUPS];\n")
    C.write("static boolean soAdRoutingGroupStates[SOAD_NUM_OF_ROUTING_GROUPS];\n")
    C.write("static const SoAd_SocketConnectionConfigType soAdSoCons[] = {\n")
    for sc in socons:
        remote = sc.get("RemoteAddr", "0.0.0.0")
        C.write("  { /* %s */\n" % (sc["Name"]))
        writeFields(C, [
            (ipv4Macro(remote) if isinstance(remote, str) else remote, "RemoteAddr"),
            ("%su" % sc.get("RemotePort", 0), "RemotePort"),
            ("%su" % sc.get("RxPduId", 0xFFFF), "RxPduId"),
            ("%su" % sc.get("TxPduId", 0xFFFF), "TxPduId"),
            (groupMacro(sc["GroupIdx"]), "GroupIdx"),
            ("TRUE" if sc.get("FilterRemoteAddr", False) else "FALSE", "RemoteAddrSet"),
            ("TRUE" if sc.get("FilterRemotePort", False) else "FALSE", "RemotePortSet"),
        ], "    ")
        C.write("  },\n")
    C.write("};\n")
    C.write("static const SoAd_SocketConnectionGroupConfigType soAdGroups[] = {\n")
    for gi, g in enumerate(groups):
        start = sum(len(groups[x]["SocketConnections"]) for x in range(gi))
        remote = g.get("RemoteAddr", "0.0.0.0")
        C.write("  { /* %s */\n" % (g["Name"]))
        writeFields(C, [
            ("&SoAd_Upper_%s" % g.get("UpperLayer", ""), "UpperLayer"),
            (ipv4Macro(remote) if isinstance(remote, str) else remote, "RemoteAddr"),
            ("%su" % g.get("LocalPort", 0), "LocalPort"),
            (g.get("Domain", "TCPIP_AF_INET"), "Domain"),
            ("%su" % g.get("RoutingGroupIdx", 0), "RoutingGroupIdx"),
            (soconMacro(start), "SoConBase"),
            ("%su" % len(g["SocketConnections"]), "NumOfSoCons"),
            ("%su" % g.get("LocalAddrId", 0), "LocalAddrId"),
            ("%su" % g.get("HeaderLen", 0), "HeaderLen"),
            ("TCPIP_IPPROTO_%s" % g.get("Protocol", "UDP").upper(), "Protocol"),
            ("TRUE" if g.get("TcpInitiate", False) else "FALSE", "TcpInitiate"),
            ("TRUE" if g.get("AutomaticSoConSetup", True) else "FALSE", "AutomaticSoConSetup"),
            ("TRUE" if g.get("MsgAcceptanceFilterEnabled", False) else "FALSE", "MsgAcceptanceFilterEnabled"),
            ("TRUE" if g.get("PduHeaderEnable", False) else "FALSE", "PduHeaderEnable"),
            ("TRUE" if g.get("TcpImmediateTpTxConfirmation", False) else "FALSE",
             "TcpImmediateTpTxConfirmation"),
            ("TRUE" if g.get("RxUpperLayerType", "IF") == "TP" else "FALSE", "TpRxEnable"),
        ], "    ")
        C.write("  },\n")
    C.write("};\n")
    C.write("static const SoAd_PduRouteConfigType soAdPduRoutes[] = {\n")
    for r in routes:
        C.write("  {\n")
        writeFields(C, [
            ("%su" % r.get("TxPduHeaderId", 0), "HeaderId"),
            ("%su" % r["TxPduId"], "TxPduId"),
            (groupMacro(r["GroupIdx"]), "GroupIdx"),
            (soconMacro(r.get("DestSoConId", 0xFFFF)), "DestSoConId"),
            ("%su" % r.get("RoutingGroupIdx", 0), "RoutingGroupIdx"),
        ], "    ")
        C.write("  },\n")
    C.write("};\n")
    C.write("static const SoAd_SocketRouteConfigType soAdSocketRoutes[] = {\n")
    for r in socketRoutes:
        C.write("  {\n")
        writeFields(C, [
            ("%su" % r["RxPduId"], "RxPduId"),
            (soconMacro(r["SoConId"]), "SoConId"),
            (groupMacro(r["GroupIdx"]), "GroupIdx"),
        ], "    ")
        C.write("  },\n")
    C.write("};\n")
    C.write("static const SoAd_RoutingGroupConfigType soAdRoutingGroups[] = {\n")
    for i, r in enumerate(routingGroups):
        C.write("  {\n")
        writeFields(C, [
            ("%su" % r.get("Id", i), "Id"),
            ("TRUE" if r.get("Enabled", True) else "FALSE", "Enabled"),
        ], "    ")
        C.write("  },\n")
    C.write("};\n")
    INVALID = 0xFFFF
    pduMap = [INVALID] * pduMapSize
    for i, r in enumerate(routes):
        pid = int(r["TxPduId"])
        if pid < pduMapSize and pduMap[pid] == INVALID:
            pduMap[pid] = i
    rxPduMap = [INVALID] * rxPduMapSize
    rxRouteNext = [INVALID] * len(socketRoutes)
    rxRouteLast = [INVALID] * rxPduMapSize
    for i, r in enumerate(socketRoutes):
        pid = int(r["RxPduId"])
        if pid < rxPduMapSize:
            if rxPduMap[pid] == INVALID:
                rxPduMap[pid] = i
            else:
                rxRouteNext[rxRouteLast[pid]] = i
            rxRouteLast[pid] = i
    rgHas = [0] * len(routingGroups)
    for r in routes:
        rg = int(r.get("RoutingGroupIdx", 0))
        if rg < len(rgHas):
            rgHas[rg] = 1

    txPduSoConMap = [INVALID] * pduMapSize
    for i, sc in enumerate(socons):
        pid = int(sc.get("TxPduId", 0xFFFF))
        if pid < pduMapSize and txPduSoConMap[pid] == INVALID:
            txPduSoConMap[pid] = i

    def writeWordArray(name, values, const=True):
        qual = "static const" if const else "static"
        C.write("%s uint16_t %s[%su] = {\n" % (qual, name, len(values)))
        for off in range(0, len(values), 8):
            C.write("  %s,\n" % (", ".join("0x%04X" % (v) for v in values[off:off + 8])))
        C.write("};\n")

    def writeByteArray(name, values, const=True):
        qual = "static const" if const else "static"
        C.write("%s uint8_t %s[%su] = {\n" % (qual, name, len(values)))
        for off in range(0, len(values), 16):
            C.write("  %s,\n" % (", ".join("0x%02X" % (v) for v in values[off:off + 16])))
        C.write("};\n")

    writeWordArray("soAdPduIdToRouteIdxMap", pduMap)
    writeWordArray("soAdRxPduIdToSocketRouteIdxMap", rxPduMap)
    writeByteArray("soAdRoutingGroupHasPduRoute", rgHas)
    writeWordArray("soAdTxPduIdToSoConIdxMap", txPduSoConMap)
    writeWordArray("soAdSocketRouteNextOnRxPduId", rxRouteNext)
    C.write("const SoAd_ConfigType SoAd_Config = {\n")
    writeFields(C, [
        ("soAdSoCons", "SoCons"),
        ("soAdContexts", "Contexts"),
        ("soAdGroups", "Groups"),
        ("soAdGroupContexts", "GroupContexts"),
        ("soAdPduRoutes", "PduRoutes"),
        ("soAdSocketRoutes", "SocketRoutes"),
        ("soAdRoutingGroups", "RoutingGroups"),
        ("soAdRoutingGroupStates", "RoutingGroupStates"),
        ("soAdPduIdToRouteIdxMap", "PduIdToRouteIdxMap"),
        ("soAdRxPduIdToSocketRouteIdxMap", "RxPduIdToSocketRouteIdxMap"),
        ("soAdRoutingGroupHasPduRoute", "RoutingGroupHasPduRoute"),
        ("soAdTxPduIdToSoConIdxMap", "TxPduIdToSoConIdxMap"),
        ("soAdSocketRouteNextOnRxPduId", "SocketRouteNextOnRxPduId"),
        ("SOAD_NUM_OF_SOCONS", "NumOfSoCons"),
        ("SOAD_NUM_OF_GROUPS", "NumOfGroups"),
        ("SOAD_NUM_OF_PDU_ROUTES", "NumOfPduRoutes"),
        ("SOAD_NUM_OF_SOCKET_ROUTES", "NumOfSocketRoutes"),
        ("SOAD_NUM_OF_ROUTING_GROUPS", "NumOfRoutingGroups"),
        ("%su" % pduMapSize, "PduIdMapSize"),
        ("%su" % rxPduMapSize, "RxPduIdMapSize"),
    ])
    C.write("};\n")
    C.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    C.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    C.close()
    return {"SoAdV2": ["%s/SoAdV2_Cfg.c" % (dir)]}


def Gen(cfg):
    dir = os.path.join(os.path.dirname(cfg), "GEN")
    os.makedirs(dir, exist_ok=True)
    with open(cfg) as f:
        cfg = json.load(f)
    return Gen_SoAdV2(cfg, dir)
