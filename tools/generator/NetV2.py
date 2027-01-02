# SSAS - Simple Smart Automotive Software
# Copyright (C) 2026 Parai Wang <parai@foxmail.com>

import os
import re
import json
from .SoAdV2 import Gen_SoAdV2
from .TcpIpV2 import Gen_TcpIpV2
from .EthIf import Gen_EthIf

__all__ = ["Gen_NetV2"]

UPPER_CALLBACKS = {
    "DoIP": {
        "IfRxIndication": "DoIP_RxIndication",
        "IfTxConfirmation": "DoIP_SoAdIfTxConfirmation",
        "TpStartOfReception": "DoIP_SoAdTpStartOfReception",
        "TpCopyRxData": "DoIP_SoAdTpCopyRxData",
        "TpRxIndication": "DoIP_SoAdTpRxIndication",
        "TpCopyTxData": "DoIP_SoAdTpCopyTxData",
        "TpTxConfirmation": "DoIP_SoAdTpTxConfirmation",
        "SoConModeChg": "DoIP_SoConModeChg",
    },
    "SD": {
        "IfRxIndication": "Sd_RxIndication",
        "TpStartOfReception": "Sd_SoAdTpStartOfReception",
        "TpCopyRxData": "Sd_SoAdTpCopyRxData",
        "TpRxIndication": "Sd_SoAdTpRxIndication",
        "SoConModeChg": "Sd_SoConModeChg",
    },
    "SOMEIP": {
        "IfRxIndication": "SomeIp_RxIndication",
        "TpStartOfReception": "SomeIp_SoAdTpStartOfReception",
        "TpCopyRxData": "SomeIp_SoAdTpCopyRxData",
        "TpRxIndication": "SomeIp_SoAdTpRxIndication",
        "SoConModeChg": "SomeIp_SoConModeChg",
    },
    "UdpNm": {
        "IfRxIndication": "UdpNm_SoAdIfRxIndication",
        "IfTxConfirmation": "UdpNm_SoAdIfTxConfirmation",
    },
    "Mirror": {},
    "TLS": {
        "IfRxIndication": "TLS_SoAdIfRxIndication",
        "IfTxConfirmation": "TLS_SoAdIfTxConfirmation",
        "SoConModeChg": "TLS_SoConModeChg",
    },
}

# TCP upper layers whose lower layer holds HeaderLen and owns message framing.
# TLS consumes raw ciphertext via IF RxIndication and frames plaintext itself.
TCP_HEADER_LAYERS = ("DoIP", "SD", "SOMEIP")

UPPER_MODULE = {
    "DoIP": "DoIP",
    "SD": "Sd",
    "SOMEIP": "SomeIp",
    "UdpNm": "UdpNm",
    "Mirror": "Mirror",
    "TLS": "TLS",
}


def parseMacros(dir):
    macros = {}
    for d in (dir, os.path.dirname(dir)):
        for fn in os.listdir(d):
            if fn.endswith(".h"):
                with open(os.path.join(d, fn)) as f:
                    for line in f:
                        m = re.match(r"\s*#define\s+([A-Z0-9_]+)\s+(\d+)u?\b", line)
                        if m:
                            macros[m.group(1)] = int(m.group(2))
    return macros


def resolvePduId(value, macros):
    if isinstance(value, int) or str(value).isdigit():
        return int(value)
    name = str(value)
    if name not in macros:
        raise Exception("unknown RxPduId macro %s" % (name))
    return macros[name]


def socketsToSoAdV2(cfg, macros):
    soCons = []
    groups = []
    pduRoutes = []
    socketRoutes = []
    # TcpIp_SoAdGetSocket() hands out the lowest free SoAd-owned socket at
    # runtime; reserve one slot per group plus one per accepted TCP SoCon.
    numGroups = len(cfg["Sockets"])
    maxSockets = numGroups
    txPduId = 0
    upperLayers = {}

    for sock in cfg["Sockets"]:
        name = sock["Name"]
        protocol = sock.get("Protocol", "UDP")
        up = sock.get("Up", "")
        if up not in UPPER_CALLBACKS:
            raise Exception("unknown upper layer %s" % (up))
        module = UPPER_MODULE[up]
        cbs = dict(UPPER_CALLBACKS[up])
        if "ModeChg" in sock:
            cbs["SoConModeChg"] = "%s_SoConModeChg" % (sock["ModeChg"])
        upperLayers[module] = cbs

        ep = sock.get("Server") if "Server" in sock else sock.get("Client")
        if ep is None:
            raise Exception("socket %s has no Server/Client endpoint" % (name))
        ipAddr, portStr = ep.split(":")
        port = int(portStr)
        if ipAddr.count(".") != 3:
            ipAddr = "0.0.0.0"

        isTcpServer = (protocol == "TCP") and ("Server" in sock)
        # Lower-layer HeaderLen framing: SoAdV2 stages the first HeaderLen bytes
        # of the upper-layer protocol header (DoIP/SOME-IP/SD) and owns message
        # begin/end via standard TP CopyRxData()/TpRxIndication(). Independent
        # from the AUTOSAR PDU Header option below (mutually exclusive).
        headerLen = 8 if (protocol == "TCP" and up in TCP_HEADER_LAYERS) else 0
        numOfAccept = int(sock.get("Listen", 0)) if isTcpServer else 0
        groupIdx = len(groups)
        if isTcpServer or sock.get("Multicast", False) or ("Server" in sock and ipAddr != "0.0.0.0"):
            localPort = port
        else:
            # Wildcard server / client sockets keep a deterministic ephemeral
            # local port so request/response works without SO_REUSEADDR.
            localPort = 60000 + groupIdx
        group = {
            "Name": name,
            "Protocol": protocol,
            "Domain": "TCPIP_AF_INET",
            "LocalAddrId": 255,
            "LocalPort": localPort,
            "RemoteAddr": ipAddr if sock.get("Multicast", False) else "0.0.0.0",
            "RemotePort": port if sock.get("Multicast", False) else 0,
            "HeaderLen": headerLen,
            "RxUpperLayerType": "TP" if ((protocol == "TCP") and (up in TCP_HEADER_LAYERS)) else "IF",
            "PduHeaderEnable": False,
            "MsgAcceptanceFilterEnabled": False,
            "RoutingGroupIdx": 0,
            "TcpInitiate": ("Client" in sock) and (protocol == "TCP"),
            "TcpImmediateTpTxConfirmation": bool(sock.get("TcpImmediateTpTxConfirmation", False)),
            # Passive TCP servers and UDP SOME/IP services have no upper-layer
            # OpenSoCon caller; their group sockets must be auto-established.
            # A TCP SOME/IP client must stay OFFLINE until SD sets its remote
            # address on offer, otherwise auto-setup connects to 0.0.0.0:0.
            "AutomaticSoConSetup": bool(sock.get("AutomaticSoConSetup", False) or isTcpServer
                                        or ((module == "SomeIp") and (protocol == "UDP"))),
            "UpperLayer": module,
            "SocketConnections": [],
        }

        def addSoCon(conName, rxPduId, txPduId):
            idx = len(soCons)
            soCon = {
                "Name": conName,
                "Protocol": protocol,
                "RxPduId": rxPduId,
                "TxPduId": txPduId,
                "GroupIdx": groupIdx,
            }
            if sock.get("Multicast", False) and (ipAddr != "0.0.0.0"):
                soCon["RemoteAddr"] = ipAddr
                soCon["RemotePort"] = port
            soCons.append(soCon)
            group["SocketConnections"].append(soCon)
            if txPduId != 0xFFFF:
                pduRoutes.append({
                    "TxPduId": txPduId,
                    "GroupIdx": groupIdx,
                    "DestSoConId": idx,
                    "RoutingGroupIdx": 0,
                })
            if rxPduId != 0xFFFF:
                socketRoutes.append({
                    "RxPduId": rxPduId,
                    "SoConId": idx,
                    "GroupIdx": groupIdx,
                })
            return idx

        if isTcpServer:
            addSoCon("%s_SERVER" % (name), 0xFFFF, 0xFFFF)
            for i in range(numOfAccept):
                rxId = resolvePduId("%s%s" % (sock["RxPduId"], i), macros)
                addSoCon("%s_APT%s" % (name, i), rxId, txPduId)
                txPduId += 1
            maxSockets += numOfAccept
        else:
            rxId = resolvePduId(sock["RxPduId"], macros)
            addSoCon(name, rxId, txPduId)
            txPduId += 1
        groups.append(group)

    v2 = {
        "Class": "SoAdV2",
        "UpperLayers": upperLayers,
        "RoutingGroups": [{"Id": 0, "Enabled": True}],
        "SocketConnectionGroups": groups,
        "PduRoutes": pduRoutes,
        "SocketRoutes": socketRoutes,
        "SocketCount": maxSockets,
    }
    return v2, maxSockets


def socketPoolsFromNetwork(soAdCfg):
    """Count static private contexts required by the TcpIpV2 typed pools."""
    udp = 0
    tcpListen = 0
    tcpConn = 0
    for sock in soAdCfg["Sockets"]:
        protocol = sock.get("Protocol", "UDP")
        if protocol == "UDP":
            udp += 1
        elif "Server" in sock:
            tcpListen += 1
            tcpConn += int(sock.get("Listen", 0))
        else:
            tcpConn += 1
    return {"Udp": udp, "TcpListen": tcpListen, "TcpConn": tcpConn}


def Gen_NetV2(cfg, dir):
    v2dir = os.path.join(dir, "TCPIPV2")
    os.makedirs(v2dir, exist_ok=True)
    macros = parseMacros(dir)

    soAdMod = next(m for m in cfg["Modules"] if m["Class"] == "SoAd")
    soAdV2Cfg, socketCount = socketsToSoAdV2(soAdMod, macros)
    socketPools = socketPoolsFromNetwork(soAdMod)
    if sum(socketPools.values()) != socketCount:
        raise Exception("TcpIpV2 SocketPools %s does not match SocketCount %d" %
                        (socketPools, socketCount))
    tcpIpCfg = cfg.get("TcpIp", {})
    tcpIpV2Cfg = {
        "Class": "TcpIpV2",
        "Interfaces": [
            {
                "Name": "ETH_IF_0",
                "CtrlIdx": 0,
                "LocalAddrId": 0,
                "IpAddr": tcpIpCfg.get("IpAddr", "172.18.0.200"),
                "Netmask": tcpIpCfg.get("Netmask", "255.255.255.0"),
                "DefaultRouter": tcpIpCfg.get("DefaultRouter", "172.18.0.1"),
                "PhysAddr": tcpIpCfg.get("PhysAddr", "DE:AD:BE:EF:FE:ED"),
                "Mtu": tcpIpCfg.get("Mtu", 1500),
            }
        ],
        "UpperLayers": {
            "SoAd": {
                "RxIndication": "SoAd_RxIndication",
                "CopyTxData": "SoAd_CopyTxData",
                "TxConfirmation": "SoAd_TxConfirmation",
                "TcpAccepted": "SoAd_TcpAccepted",
                "TcpConnected": "SoAd_TcpConnected",
                "TcpIpEvent": "SoAd_TcpIpEvent",
                "LocalIpAddrAssignmentChg": "SoAd_LocalIpAddrAssignmentChg",
            }
        },
        "SocketOwnerCounts": {"SoAd": socketCount},
        "SocketCount": socketCount,
        "SocketPools": socketPools,
        "ArpCacheSize": 8,
        "MulticastGroupSize": 4,
        "Tcp": {
            "TxBufferSize": 1536,
            "Mss": 536,
            "ReassemblySlots": 4,
            "ReassemblySlotSize": 536,
            "RtoMs": 200,
        },
        "Udp": {"RxBufferSize": 2048},
    }
    ethIfCfg = {
        "Class": "EthIf",
        "Controllers": [
            {"Name": "ETHIF_CTRL_0", "EthIfCtrlIdx": 0, "EthCtrlIdx": 0,
             "PhysControllerIdx": 0, "MainFunctionPeriod": 1}
        ],
    }

    source = {}
    for name, cfgData, gen in (
        ("SoAdV2.json", soAdV2Cfg, Gen_SoAdV2),
        ("TcpIpV2.json", tcpIpV2Cfg, Gen_TcpIpV2),
        ("EthIf.json", ethIfCfg, Gen_EthIf),
    ):
        cfgJson = os.path.join(v2dir, name)
        with open(cfgJson, "w") as f:
            json.dump(cfgData, f, indent=2)
        with open(cfgJson) as f:
            source.update(gen(json.load(f), v2dir))
    return source
