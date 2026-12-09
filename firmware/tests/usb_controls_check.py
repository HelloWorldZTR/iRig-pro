#!/usr/bin/env python3
"""On-board 2.08+ regression: read-only diagnostics, DAC power and UAC1 controls.

Streams digital silence only. Restores initial host gain/mute and DAC request.
Requires the firmware venv (PyUSB, sounddevice, numpy), one board and no player.
"""
import array
import json
from pathlib import Path
import struct
import sys
import time
import numpy as np
import sounddevice as sd
import usb.core
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from debug import find_device, read_words, decode, set_dac

dev = find_device()
initial = read_words(dev)
report = {'initial': decode(initial), 'checks': [], 'stream_windows': []}


def check(condition, label):
    assert condition, label
    report['checks'].append(label)


def control(bm, req, value, index, data):
    # Keep CoreAudio attached: libusb EP0 without PyUSB's class-interface claim.
    dev._ctx.managed_open()
    buf = array.array('B', [0]*data if isinstance(data, int) else data)
    n = dev._ctx.backend.ctrl_transfer(dev._ctx.handle, bm, req, value, index, buf, 2000)
    return bytes(buf[:n])


def set_uac(selector, payload):
    control(0x21, 1, selector << 8, 0x0500, payload)


def get_uac(selector, request=0x81):
    return control(0xa1, request, selector << 8, 0x0500, 1 if selector == 1 else 2)


def wait_gain(volume, mute):
    end = time.monotonic()+2
    while time.monotonic() < end:
        w = read_words(dev)
        if w[99] == volume & 0xffffffff and w[100] == mute:
            return w
        time.sleep(.02)
    raise AssertionError('Gain did not reach codec')


def stall(bm, req, value, index, data):
    try: control(bm, req, value, index, data)
    except usb.core.USBError as error:
        if error.errno != 32: raise
    else: raise AssertionError(f'Expected STALL for {bm:x}/{req:x}/{value:x}/{index:x}')


try:
    set_uac(1, b'\1')
    wait_gain(struct.unpack('<i', struct.pack('<I', initial[97]))[0], 1)
    check(get_uac(1) == b'\1', 'UAC mute SET_CUR/GET_CUR')
    for req, expected in [(0x82,-60*256),(0x83,0),(0x84,256)]:
        check(struct.unpack('<h', get_uac(2,req))[0] == expected, f'UAC volume {req:02x}')
    for db in [-60,-54,-24,-23,0]:
        set_uac(2, struct.pack('<h',db*256))
        check(struct.unpack('<h',get_uac(2))[0] == db*256, f'UAC volume GET_CUR {db} dB')
        w = wait_gain(db*256,1)
        analog = min(-db,54)
        check(w[108] == (analog*65|0x3000) and w[109] == 0xcf-2*(-db-analog),
              f'Codec analog/digital attenuation readback {db} dB')
    # Invalid destinations/directions/lengths cannot alter the gain or DAC.
    stable = read_words(dev)
    for args in [(0xa1,0x81,0x0201,0x0500,2),(0xa1,0x81,0x0200,0x0400,2),
                 (0xa1,0x81,0x0200,0x0500,1),(0x21,1,0x0100,0x0500,b'\2'),
                 (0x41,0x49,0,0,b''),(0xc1,0x49,4,0,64),
                 (0xc1,0x49,0,1,64),(0xc1,0x49,8800,0,64),
                 (0x41,0x4a,2,0,b''),(0x41,0x4a,0,1,b''),
                 (0x41,0x4a,0,0,b'\0')]:
        stall(*args)
    w = read_words(dev)
    check(w[6:12] == stable[6:12] and w[97:99] == stable[97:99], 'Invalid requests STALL without changing controls')
    for size in [1,63,64,65,128,607,608,1024]:
        raw = bytes(dev.ctrl_transfer(0xc1,0x49,0,0,size))
        check(len(raw) == min(size,608) and raw[:min(size,4)] == b'IRDG'[:min(size,4)], f'Diagnostic length {size}')
    trace = b''.join(bytes(dev.ctrl_transfer(0xc1,0x49,608+i,0,64)) for i in range(0,8192,64))
    legacy_trace = b''.join(bytes(dev.ctrl_transfer(0xc1,0x44,i,0,64)) for i in range(0,8192,64))
    check(trace == legacy_trace, 'Unified startup trace matches original immutable capture')
    stable = read_words(dev)
    for _ in range(50):
        w = read_words(dev)
        check(w[6:12] == stable[6:12] and w[97:99] == stable[97:99] and w[117] == stable[117],
              'Read-only snapshot leaves commands/targets/gain writes unchanged')
    set_uac(2,struct.pack('<h',-31*256))
    wait_gain(-31*256,1)
    indices = [i for i,d in enumerate(sd.query_devices()) if d['name'] == 'iRig-Pro HS Audio']
    check(len(indices)==1,'Exactly one CoreAudio device')
    stream_errors=[]
    recorded=[0,0]
    def callback(indata,outdata,frames,timing,status):
        outdata.fill(0)
        recorded[0] += frames
        recorded[1] += int(np.count_nonzero(indata))
        if status: stream_errors.append(str(status))
    def window(label):
        time.sleep(.3)
        a=read_words(dev)
        time.sleep(1.5)
        b=read_words(dev)
        delta=[(y-x)&0xffffffff for x,y in zip(a[16:32],b[16:32])]
        report['stream_windows'].append({'label':label,'delta':delta,'control':decode(b)['control']})
        check(all(delta[i]>0 for i in [3,4,5,6]), label+' USB/DMA continues in both directions')
        check(delta[7:11]==[0]*4,label+' no ring overflow/underflow')
        check(bool(b[30]&128) and b[7]==1,label+' ADC stays enabled/ready')
    with sd.Stream(device=indices[0],samplerate=48000,channels=2,dtype='int16',callback=callback):
        window('DAC on')
        set_dac(dev,False)
        w=read_words(dev)
        check(not w[8] and not(w[31]&4),'DAC off clears ready and PB2')
        window('DAC off')
        set_uac(2,struct.pack('<h',-32*256))
        check(struct.unpack('<h',get_uac(2))[0]==-32*256,'UAC target can change while DAC is off')
        # Exercise asynchronous busy rejection during the long warm restart.
        dev.ctrl_transfer(0x41,0x4a,1,0,b'')
        time.sleep(.05)
        check(read_words(dev)[11]==1,'DAC warm start is asynchronous')
        stall(0x41,0x4a,0,0,b'')
        deadline=time.monotonic()+3
        while read_words(dev)[11]==1 and time.monotonic()<deadline: time.sleep(.025)
        w=wait_gain(-32*256,1)
        check(w[8]==1 and w[11]==0 and w[119]==0,'DAC warm restart/readback succeeds')
        check(w[108] == (32*65|0x3000),'DAC restart reapplies latest host gain')
        window('DAC restarted')
        # Same target across a second power cycle catches stale applied-gain caches.
        set_dac(dev,False)
        set_dac(dev,True)
        w=wait_gain(-32*256,1)
        check(w[108] == (32*65|0x3000),'Unchanged host gain reapplied after power cycle')
        window('DAC second restart')
    check(not stream_errors,'CoreAudio duplex has no callback errors')
    check(recorded[0]>48000 and recorded[1]>0,'ADC returns nonzero recorded samples during silence playback')
    report['capture']={'frames':recorded[0],'nonzero_samples':recorded[1]}
    # Exercise unmute at low gain after the silence stream has stopped.
    set_uac(2,struct.pack('<h',-32*256))
    set_uac(1,b'\0')
    w=wait_gain(-32*256,0)
    check(get_uac(1)==b'\0' and w[111]==0 and w[108]==32*65,'UAC unmute reaches digital and headphone registers')
    report['passed']=True
finally:
    sd.stop()
    set_uac(1,b'\1')
    set_uac(2,struct.pack('<I',initial[97])[:2])
    set_dac(dev,bool(initial[6]))
    set_uac(1,bytes([initial[98]]))
    time.sleep(.2)
    report['final']=decode(read_words(dev))
    out=Path(__file__).resolve().parents[1]/f'build/usb-controls-{initial[3]:04x}.json'
    out.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({'passed':report.get('passed',False),'checks':len(report['checks']),'report':str(out)},indent=2))
