# SSAS - Simple Smart Automotive Software
# Copyright (C) 2026 Parai Wang <parai@foxmail.com>

import os
import json
from .helper import *

__all__ = ["Gen"]


def ipv4Macro(addr):
    parts = [int(x) for x in addr.split(".")]
    return "TCPIP_IPV4_ADDR(%d,%d,%d,%d)" % tuple(parts)


def macArray(addr):
    return "{" + ",".join("0x%02Xu" % int(x, 16) for x in addr.replace("-", ":").split(":")) + "}"


CALLBACKS = [
    ("RxIndication", "void (*RxIndication)(TcpIp_SocketIdType, const TcpIp_SockAddrType*, const uint8_t*, uint16_t)"),
    ("CopyTxData", "BufReq_ReturnType (*CopyTxData)(TcpIp_SocketIdType, uint8_t*, uint16_t*)"),
    ("TxConfirmation", "void (*TxConfirmation)(TcpIp_SocketIdType, uint16_t)"),
    ("TcpAccepted", "Std_ReturnType (*TcpAccepted)(TcpIp_SocketIdType, TcpIp_SocketIdType, const TcpIp_SockAddrType*)"),
    ("TcpConnected", "void (*TcpConnected)(TcpIp_SocketIdType)"),
    ("TcpIpEvent", "void (*TcpIpEvent)(TcpIp_SocketIdType, TcpIp_EventType)"),
    ("PhysAddrTableChg", "void (*PhysAddrTableChg)(uint8_t, const TcpIp_SockAddrType*, const uint8_t*, boolean)"),
    ("LocalIpAddrAssignmentChg", "void (*LocalIpAddrAssignmentChg)(TcpIp_LocalAddrIdType, TcpIp_IpAddrStateType)"),
]

ASSIGNMENTS = {
    "STATIC": "TCPIP_IPADDR_ASSIGNMENT_STATIC",
    "LINKLOCAL_DOIP": "TCPIP_IPADDR_ASSIGNMENT_LINKLOCAL_DOIP",
    "DHCP": "TCPIP_IPADDR_ASSIGNMENT_DHCP",
    "LINKLOCAL": "TCPIP_IPADDR_ASSIGNMENT_LINKLOCAL",
    "IPV6_ROUTER": "TCPIP_IPADDR_ASSIGNMENT_IPV6_ROUTER",
}


def Gen_TcpIpV2(cfg, dir):
    interfaces = cfg["Interfaces"]
    socketCount = cfg.get("SocketCount", 4)
    arpCacheSize = cfg.get("ArpCacheSize", 4)
    tcp = cfg.get("Tcp", {})
    tcpTx = tcp.get("TxBufferSize", 560)
    oooSlots = tcp.get("ReassemblySlots", 4)
    oooSize = tcp.get("ReassemblySlotSize", 536)
    rtoMs = tcp.get("RtoMs", 200)
    multicastGroups = cfg.get("MulticastGroupSize", 4)
    pools = cfg.get("SocketPools", None)
    if pools is None:
        # Standalone configs (unit tests / legacy apps) use any socket role
        # dynamically, so size every private pool for the full generic table.
        udpCtx = socketCount
        tcpListenCtx = socketCount
        tcpConnCtx = socketCount
    else:
        udpCtx = int(pools.get("Udp", 0))
        tcpListenCtx = int(pools.get("TcpListen", 0))
        tcpConnCtx = int(pools.get("TcpConn", 0))
        if udpCtx + tcpListenCtx + tcpConnCtx < socketCount:
            raise Exception("TcpIpV2 SocketPools capacity %d < SocketCount %d" %
                            (udpCtx + tcpListenCtx + tcpConnCtx, socketCount))
    upperLayers = cfg.get("UpperLayers", None)
    if upperLayers is None:
        upperLayers = {"SoAd": cfg.get("UpperLayer", {})}
    ownerNames = list(upperLayers.keys())
    ownerCounts = cfg.get("SocketOwnerCounts", {})
    socketOwners = []
    for owner in ownerNames:
        socketOwners += [ownerNames.index(owner)] * int(ownerCounts.get(owner, 0))
    if len(socketOwners) < socketCount:
        socketOwners += [0] * (socketCount - len(socketOwners))
    socketOwners = socketOwners[:socketCount]

    H = open("%s/TcpIpV2_Cfg.h" % (dir), "w")
    GenHeader(H)
    H.write("#ifndef TCPIPV2_CFG_H\n")
    H.write("#define TCPIPV2_CFG_H\n")
    H.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    H.write('#include "TcpIp.h"\n')
    H.write("/* ================================ [ MACROS    ] ============================================== */\n")
    H.write("#define TCPIP_NUM_OF_INTERFACES %su\n" % (len(interfaces)))
    H.write("#define TCPIP_NUM_OF_SOCKETS %su\n" % (socketCount))
    H.write("#define TCPIP_ARP_CACHE_SIZE %su\n" % (arpCacheSize))
    H.write("#define TCPIP_TCP_TX_BUFFER_SIZE %su\n" % (tcpTx))
    H.write("#define TCPIP_TCP_REASSEMBLY_SLOTS %su\n" % (oooSlots))
    H.write("#define TCPIP_TCP_REASSEMBLY_SLOT_SIZE %su\n" % (oooSize))
    H.write("#define TCPIP_TCP_RTO_MS %su\n" % (rtoMs))
    H.write("#define TCPIP_MULTICAST_GROUP_SIZE %su\n" % (multicastGroups))
    H.write("#define TCPIP_NUM_OF_UDP_CTX %su\n" % (udpCtx))
    H.write("#define TCPIP_NUM_OF_TCP_LISTEN_CTX %su\n" % (tcpListenCtx))
    H.write("#define TCPIP_NUM_OF_TCP_CONN_CTX %su\n" % (tcpConnCtx))
    for idx, owner in enumerate(ownerNames):
        H.write("#define TCPIP_SOCKETOWNER_%s %su\n" % (owner.upper(), idx))
    H.write("#define TCPIP_NUM_OF_SOCKETOWNERS %su\n" % (len(ownerNames)))
    H.write("/* ================================ [ TYPES     ] ============================================== */\n")
    H.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    H.write("/* ================================ [ DATAS     ] ============================================== */\n")
    H.write("extern const TcpIp_ConfigType TcpIpV2_Config;\n")
    H.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    H.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    H.write("#endif /* TCPIPV2_CFG_H */\n")
    H.close()

    C = open("%s/TcpIpV2_Cfg.c" % (dir), "w")
    GenHeader(C)
    C.write("/* ================================ [ INCLUDES  ] ============================================== */\n")
    C.write('#include "TcpIpV2_Priv.h"\n')
    for owner, upper in upperLayers.items():
        for name, decl in CALLBACKS:
            fn = upper.get(name, "NULL")
            if fn.startswith("SoAd_"):
                C.write('#include "SoAd.h"\n')
                break
    C.write("/* ================================ [ MACROS    ] ============================================== */\n")
    C.write("/* ================================ [ TYPES     ] ============================================== */\n")
    C.write("/* ================================ [ DECLARES  ] ============================================== */\n")
    C.write("/* ================================ [ DATAS     ] ============================================== */\n")
    for i in range(len(interfaces)):
        C.write("static TcpIp_IpV4ContextType tcpIpIpV4Context%s;\n" % (i))
    C.write("static TcpIp_SocketContextType tcpIpSocketContext[%su];\n" % (socketCount))
    C.write("static TcpIpV2_UdpCtxType tcpIpUdpPool[TCPIP_NUM_OF_UDP_CTX];\n")
    C.write("static TcpIpV2_TcpListenCtxType tcpIpTcpListenPool[TCPIP_NUM_OF_TCP_LISTEN_CTX];\n")
    C.write("static TcpIpV2_TcpConnCtxType tcpIpTcpConnPool[TCPIP_NUM_OF_TCP_CONN_CTX];\n")
    C.write("static TcpIp_OooSlotType tcpIpOooPool[%su];\n" % (oooSlots))
    C.write("static const TcpIp_IpV4CtrlConfigType tcpIpIfConfigs[] = {\n")
    for i, itf in enumerate(interfaces):
        assign = ASSIGNMENTS.get(itf.get("IpAddrAssignment", "STATIC"), "TCPIP_IPADDR_ASSIGNMENT_STATIC")
        C.write("  { /* %s */\n" % (itf.get("Name", "IF%d" % i)))
        C.write("    &tcpIpIpV4Context%s, /* Context */\n" % (i))
        C.write("    %s, /* IpAddr */\n" % (ipv4Macro(itf["IpAddr"])))
        C.write("    %s, /* Netmask */\n" % (ipv4Macro(itf["Netmask"])))
        C.write("    %s, /* DefaultRouter */\n" % (ipv4Macro(itf["DefaultRouter"])))
        C.write("    %su, /* Mtu */\n" % (itf.get("Mtu", 1500)))
        C.write("    %su, /* CtrlIdx */\n" % (itf["CtrlIdx"]))
        C.write("    %su, /* LocalAddrId */\n" % (itf["LocalAddrId"]))
        C.write("    %s, /* IpAddrAssignmentType */\n" % (assign))
        C.write("    %s /* PhysAddr */\n" % (macArray(itf["PhysAddr"])))
        C.write("  },\n")
    C.write("};\n")
    C.write("static const TcpIp_SocketConfigType tcpIpSocketConfigs[] = {\n")
    for i in range(socketCount):
        C.write("  { &tcpIpSocketContext[%su], TCPIP_SOCKETOWNER_%s }, /* Context, Owner */\n" % (
            i, ownerNames[socketOwners[i]].upper()))
    C.write("};\n")
    C.write("static const TcpIp_UpperCallbacksType tcpIpCallbacks[] = {\n")
    for owner in ownerNames:
        upper = upperLayers[owner]
        C.write("  { /* %s */\n" % (owner))
        for name, decl in CALLBACKS:
            C.write("    %s, /* %s */\n" % (upper.get(name, "NULL"), name))
        C.write("  },\n")
    C.write("};\n")
    C.write("const TcpIp_ConfigType TcpIpV2_Config = {\n")
    C.write("  tcpIpIfConfigs, /* Interfaces */\n")
    C.write("  tcpIpSocketConfigs, /* Sockets */\n")
    C.write("  tcpIpOooPool, /* OooPool */\n")
    C.write("  tcpIpCallbacks, /* Callbacks */\n")
    C.write("  tcpIpUdpPool, /* UdpPool */\n")
    C.write("  tcpIpTcpListenPool, /* TcpListenPool */\n")
    C.write("  tcpIpTcpConnPool, /* TcpConnPool */\n")
    C.write("  %su, /* NumOfSockets */\n" % (socketCount))
    C.write("  %su, /* NumOfOooSlots */\n" % (oooSlots))
    C.write("  %su, /* NumOfInterfaces */\n" % (len(interfaces)))
    C.write("  %su, /* NumOfOwners */\n" % (len(ownerNames)))
    C.write("  TCPIP_NUM_OF_UDP_CTX, /* NumOfUdpCtx */\n")
    C.write("  TCPIP_NUM_OF_TCP_LISTEN_CTX, /* NumOfTcpListenCtx */\n")
    C.write("  TCPIP_NUM_OF_TCP_CONN_CTX /* NumOfTcpConnCtx */\n")
    C.write("};\n")
    C.write("/* ================================ [ LOCALS    ] ============================================== */\n")
    C.write("/* ================================ [ FUNCTIONS ] ============================================== */\n")
    C.close()
    return {"TcpIpV2": ["%s/TcpIpV2_Cfg.c" % (dir)]}


def Gen(cfg):
    dir = os.path.join(os.path.dirname(cfg), "GEN")
    os.makedirs(dir, exist_ok=True)
    with open(cfg) as f:
        cfg = json.load(f)
    return Gen_TcpIpV2(cfg, dir)
