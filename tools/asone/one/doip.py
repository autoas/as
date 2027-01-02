# SSAS - Simple Smart Automotive Software
# Copyright (C) 2015 Parai Wang <parai@foxmail.com>

__all__ = ['doip']

import socket
import struct
import time

# sudo route add -nv 224.244.224.245 dev tap0
# sudo route add -nv 224.244.224.245 dev enp0s3


class doip():
    # Generic doip header negative acknowledge codes
    __generalAck = {0x00: 'DOIP_INVALID_PROTOCOL_NACK', 0x01: 'DOIP_UNKNOW_PAYLOAD_TYPE_NACK',
                    0x02: 'DOIP_TOO_MUCH_PAYLOAD_NACK', 0x03: 'DOIP_NO_BUF_AVAIL_NACK',
                    0x04: 'DOIP_INVALID_PAYLOAD_LENGTH_NACK'}
    # Diagnostic message negative acknowledge codes
    __diagAck = {0x02: 'DOIP_E_DIAG_INVALID_SA',  0x03: 'DOIP_E_DIAG_UNKNOWN_TA',
                 0x04: 'DOIP_E_DIAG_MESSAGE_TO_LARGE', 0x05: 'DOIP_E_DIAG_OUT_OF_MEMORY',
                 0x06: 'DOIP_E_DIAG_TARGET_UNREACHABLE', 0x07: 'DOIP_E_DIAG_UNKNOWN_NETWORK',
                 0x08: 'DOIP_E_DIAG_TP_ERROR'
                 }
    __rapc = {0x00: 'Routing activation rejected due to unknown source address',
              0x02: 'Routing activation denied because an SA different from the table connection entry was received on the already activated TCP_DATA socket',
              0x04: 'Routing activation rejected due to missing authentication',
              0x06: 'Routing activation denied due to unsupported routing activation type',
              0x10: 'Routing successfully activated',
              0x11: 'Routing will be activated; confirmation required',
              0x7e: 'Vehicle manufacturer-specific', }

    def __init__(self, **kwargs):
        self.tcpIP = None
        self.udpIP = '224.244.224.245'
        self.port = kwargs.get('Port', 13400)
        ret = self.startup()
        if ret == False:
            raise Exception('DoIP startup failed')

    def requestVID(self):
        ret = self.transmit([], 0x0001, udp=True)
        if ret:
            data, ip = self.udp_sock.recvfrom(1400)
            self.tcpIP = ip[0]
            print('DoIP target TCP IP is %s:%s' % (self.tcpIP, self.port))
            return True
        return ret

    def startup(self):
        self.online = False
        self.tcp_sock = None
        # https://pymotw.com/2/socket/multicast.html
        self.udp_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp_sock.settimeout(5)
        ttl = struct.pack('b', 1)
        self.udp_sock.setsockopt(
            socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, ttl)
        res = self.requestVID()
        if False == res:
            self.udp_sock.close()
            self.udp_sock = None
            print('Failed to request VID')
            return res
        self.tcp_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.tcp_sock.settimeout(5)
        try:
            self.tcp_sock.connect((self.tcpIP, self.port))
        except Exception as e:
            self.udp_sock.close()
            self.tcp_sock.close()
            self.udp_sock = None
            self.tcp_sock = None
            print('DoIP connect: %s' % (e))
            return False
        # do Routing Activation request, sa=0xbeef, activationType=0xda, and padding 0x00 to payloadLength to 7
        res = self.transmit([0xbe, 0xef, 0xda, 0x00, 0x00, 0x00, 0x00], 0x0005)
        if(res == False):
            self.udp_sock.close()
            self.tcp_sock.close()
            self.udp_sock = None
            self.tcp_sock = None
            print('DoIP Routing Activation failed')
            return False
        res = self.read()
        ercd, data = self.checkResponse(res)
        if(ercd == False):
            self.udp_sock.close()
            self.tcp_sock.close()
            self.udp_sock = None
            self.tcp_sock = None
            print('DoIP: do Routing Activation request failed as %s!' % (
                self.__generalAck[data]))
            return False
        else:
            ackcode = data[0]
            data = data[1]
            assert(ackcode == 6)  # 0x0006->Routing Activation Response
            self.sa = (data[0] << 8)+data[1]
            #assert(self.sa == 0xbeef)
            self.ta = (data[2] << 8)+data[3]
            self.routingActivationResponseCode = data[4]
            if(self.routingActivationResponseCode != 0x10):
                print('DoIP: do Routing Activation request failed as %s!' % (
                    self.__rapc[self.routingActivationResponseCode]))
                return False
        print('DoIP online!')
        self.online = True

    def __delete__(self):
        try:
            self.udp_sock.close()
        except:
            pass
        try:
            self.tcp_sock.close()
        except:
            pass

    def checkResponse(self, res):
        ackcode = (res[2] << 8) + res[3]
        length = (res[4] << 24) + (res[5] << 16) + (res[6] << 8) + res[7]
        assert(length+8 == len(res))
        if((ackcode == 0) and (length == 1)):  # 0 : Negative Acknowledge
            nackCode = res[8]
            return False, nackCode
        return True, (ackcode, res[8:])

    def write(self, payloadType, payload, udp):
        s = [2, (~2) & 0xFF]  # version
        s += [(payloadType >> 8) & 0xFF, payloadType & 0xFF]
        length = len(payload)
        s += [(length >> 24) & 0xFF, (length >> 16) & 0xFF,
              (length >> 8) & 0xFF, (length >> 0) & 0xFF]
        for i in payload:
            try:
                s.append(ord(i) & 0xFF)
            except TypeError:
                s.append(i & 0xFF)
        if udp:
            return self.udp_sock.sendto(bytes(s), (self.udpIP, self.port))
        else:
            return self.tcp_sock.send(bytes(s))

    def read(self, udp=False):
        sock = self.udp_sock if udp else self.tcp_sock
        return sock.recv(4096)

    def receive(self):
        ''' for UDS only '''
        # DoIP protocal response
        try:
            res = self.tcp_sock.recv(4096)
        except Exception as e:
            print('DoIP receive: %s' % (e))
            return False, None
        ercd, data = self.checkResponse(res)
        if(ercd == False):
            raise Exception('  >> DoIP: do UDS request failed as %s!' %
                            (self.__generalAck[data]))
            return False, None
        else:
            ackcode = data[0]
            data = data[1]
            if(0x8003 == ackcode):  # 0x8003->Diagnostic Message Negative Acknowledge
                nackCode = data[4]
                raise Exception('  >> DoIP: do UDS request failed as %s!' % (
                    self.__diagAck[nackCode]))
        # Dcm protocol response
        res = self.tcp_sock.recv(4096)
        ercd, data = self.checkResponse(res)
        if(ercd == False):
            raise Exception('  >> DoIP: do UDS request failed as %s!' %
                            (self.__generalAck[data]))
            return False, None
        else:
            ackcode = data[0]
            data = data[1]
            assert(0x8001 == ackcode)  # // 0x8001->Diagnostic message
            sa = (data[0] << 8) + data[1]
            ta = (data[2] << 8) + data[3]
            assert(ta == self.sa and sa == self.ta)
            return True, data[4:]

    def transmit(self, payload, payloadType=0x8001, udp=False):
        ''' generally for UDS purpose '''
        if(payloadType == 0x8001):
            try:
                payload = [(self.sa >> 8) & 0xFF, self.sa & 0xFF,
                           (self.ta >> 8) & 0xFF, self.ta & 0xFF] + payload
            except TypeError:
                data = [(self.sa >> 8) & 0xFF, self.sa & 0xFF,
                        (self.ta >> 8) & 0xFF, self.ta & 0xFF]
                for i in payload:
                    data.append(i)
                payload = data
        len = self.write(payloadType, payload, udp=udp)
        if(len > 0):
            return True
        else:
            return False


if __name__ == '__main__':
    tp = doip()
    tp.transmit([0x10, 0x01])
    ercd,res = tp.receive()
    print(ercd, [hex(x) for x in res])
