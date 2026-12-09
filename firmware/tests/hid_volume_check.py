#!/usr/bin/env python3
"""Read descriptors and exercise HID control requests; does not generate keypresses."""
import array
import json
from pathlib import Path
import sys
import usb.core
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from debug import find_device,read_words

dev=find_device()
assert dev.bcdDevice>=0x0209

def control(bm,request,value,data,index=3):
    dev._ctx.managed_open()
    buf=array.array('B',[0]*data if isinstance(data,int) else data)
    count=dev._ctx.backend.ctrl_transfer(dev._ctx.handle,bm,request,value,index,buf,2000)
    return bytes(buf[:count])

configuration=dev.get_active_configuration()
assert configuration.bNumInterfaces==4
hid=configuration[(3,0)]
assert (hid.bInterfaceClass,hid.bInterfaceSubClass,hid.bInterfaceProtocol)==(3,0,0)
assert hid.bNumEndpoints==1
assert (hid[0].bEndpointAddress,hid[0].bmAttributes,hid[0].wMaxPacketSize)==(0x84,3,1)
assert hid[0].bInterval==4  # This on-board test expects HS enumeration.
expected=bytes.fromhex('050c0901a1011500250109e909ea750195028102750695018103c0')
assert control(0x81,6,0x2200,255)==expected
assert control(0x81,6,0x2100,9)==bytes.fromhex('092111010001221b00')
assert control(0x81,6,0x2200,5)==expected[:5]
assert control(0x81,10,0,1)==b'\0'
control(0x01,11,0,b'')
original_idle=control(0xa1,2,0,1)[0]
try:
    for idle in [0,1,125,255]:
        control(0x21,10,idle<<8,b'')
        assert control(0xa1,2,0,1)==bytes([idle])
    assert control(0xa1,1,0x0100,1)[0] in [0,1,2]
    for args in [(0x21,9,0x0200,b'\1'),(0xa1,1,0x0200,1),
                 (0xa1,1,0x0101,1),(0xa1,1,0x0100,2),
                 (0x21,10,1,b''),(0xa1,3,0,1),(0x01,11,1,b''),
                 (0x81,6,0x2201,27),(0xc1,0x49,0,64)]:
        try: control(*args)
        except usb.core.USBError as e:
            # Darwin can reject a nonexistent alternate setting in the host
            # stack with EIO; do not claim that case reached device STALL.
            host_alt_rejection = args[:3] == (0x01,11,1) and e.errno == 5
            if e.errno != 32 and not host_alt_rejection: raise
        else: raise AssertionError(f'Expected STALL: {args}')
finally:
    control(0x21,10,original_idle<<8,b'')
assert control(0x81,10,0,1)==b'\0'
state=read_words(dev)
assert state[14]&4 and state[7] and state[8] and state[119]==0
result={'passed':True,'firmware':hex(dev.bcdDevice),'interface':3,'endpoint':'0x84',
        'report_descriptor':expected.hex(),'restored_idle':original_idle}
path=Path(__file__).resolve().parents[1]/'build/hid-209-protocol.json'
path.write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))
