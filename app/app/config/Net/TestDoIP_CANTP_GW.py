import os
import sys
import time

import threading

CWD = os.path.dirname(__file__)
if "" == CWD:
    CWD = "."
ROOT = os.path.abspath(CWD + "/../../../..")
sys.path.append(f"{ROOT}/tools/asone")

from one.AsPy import isotp

n0 = isotp(Protocol="CAN", Device="simulator_v2", RxId=0x7E0, TxId=0x7D0, LinkLayerDataLength=8)
n1 = isotp(Protocol="CAN", Device="simulator_v2", RxId=0x7E1, TxId=0x7D1, LinkLayerDataLength=8)

bStop = False

def worker(node, name):
    while False == bStop:
        req = node.receive()
        if req:
            print(f"request on {name}:", ["%02X" % (x) for x in req])
            res = [0x40 | req[0]] + [x for x in req[1:]]
            if req[0] == 0x10:
                res += [0x00, 0x32, 0x01, 0xF4]
            node.transmit(bytes(res))

thread0 = threading.Thread(target=worker, args=(n0,"n0"))
thread0.start()

thread1 = threading.Thread(target=worker, args=(n1,"n1"))
thread1.start()

# time.sleep(20)

# bStop = True

thread0.join()
thread1.join()