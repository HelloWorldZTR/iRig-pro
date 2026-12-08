#!/usr/bin/env python3
"""Record from this board and retain USB/DMA counters alongside sample statistics."""
import argparse
import json
from pathlib import Path
import struct
import time
import wave
import numpy as np
import sounddevice as sd
import usb.core

REGS = [0,1,2,3,4,5,6,7,8,18,20,26,27,29,30,31,41,42,43,50,51,52,53,64,224,225,231,232,237,238,239,240]
NAMES = ['version','adc_ready','dac_ready','raw_rx_nonzero_words','raw_rx_or',
         'raw_rx_0','raw_rx_1','raw_rx_2','raw_rx_3','capture_queue_words',
         'playback_queue_words','i2sf_status','usb_capture_nonzero_words',
         'usb_capture_bytes','usb_incomplete_in','usb_incomplete_out',
         'adc_read_valid_mask','usb_feedback_packets','adc_read_errors','usb_out_stop_timeouts']
parser=argparse.ArgumentParser()
parser.add_argument('--seconds',type=float,default=3)
parser.add_argument('--output',type=Path,default=Path('firmware/build/capture-check'))
parser.add_argument('--duplex',action='store_true',help='Also stream silence to playback.')
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--status',action='store_true',help='Only read extended firmware diagnostics.')
mode.add_argument('--trace',action='store_true',help='Read the startup GPIO snapshot; this is not a live logic analyzer.')
args=parser.parse_args()
dev=usb.core.find(idVendor=0x2e3c,idProduct=0x5730)
if dev is None: raise SystemExit('iRig-Pro is not connected')
def status():
    base=list(struct.unpack('<16I',dev.ctrl_transfer(0xc1,0x40,0,0,64)))
    ext=list(struct.unpack('<64I',dev.ctrl_transfer(0xc1,0x43,0,0,256)))
    return {'base':base, 'debug':dict(zip(NAMES,ext[:20])),
            'usb_state':dict(zip(['mic_alt','spk_alt','out_ctl','mic_ctl','feedback_ctl','frame','speed','sof_count','raw_rx_peak24_left','raw_rx_peak24_right','trace_cpu_cycles','trace_samples'],ext[52:64])),
            'adc_registers':{str(reg):ext[20+i] if ext[16] & (1<<i) else None for i,reg in enumerate(REGS)}}
if args.status:
    print(json.dumps(status(),indent=2));raise SystemExit(0)
if args.trace:
    state = status()
    count = state['usb_state']['trace_samples']
    if not 0 < count <= 4096:
        raise SystemExit('Firmware has no valid startup GPIO trace')
    raw = b''.join(bytes(dev.ctrl_transfer(0xc1,0x44,offset,0,min(64,count*2-offset)))
                   for offset in range(0,count*2,64))
    values = struct.unpack(f'<{count}H', raw)
    report = {'samples':count, 'cpu_cycles':state['usb_state']['trace_cpu_cycles'],
              'pb8_pb6_mismatch':sum(bool(v & 256) != bool(v & 64) for v in values),
              'edge_counts':{str(bit):sum(bool(a & (1 << bit)) != bool(b & (1 << bit))
                                        for a,b in zip(values,values[1:])) for bit in [6,7,8]}}
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.with_suffix('.bin').write_bytes(raw)
    args.output.with_suffix('.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
    raise SystemExit(0)
if not 0 < args.seconds <= 120: raise SystemExit('Use 0 < seconds <= 120')
indices=[i for i,d in enumerate(sd.query_devices()) if d['name']=='iRig-Pro HS Audio']
if len(indices)!=1: raise SystemExit('Connect exactly one iRig-Pro audio device')
before=status();start=time.monotonic()
if args.duplex:
    data=sd.playrec(np.zeros((int(48000*args.seconds),2),dtype=np.int16),samplerate=48000,channels=2,dtype='int16',device=indices[0],blocking=True)
else:
    data=sd.rec(int(48000*args.seconds),samplerate=48000,channels=2,dtype='int16',device=indices[0],blocking=True)
after=status()
report={'seconds':args.seconds,'elapsed':time.monotonic()-start,'duplex':args.duplex,
        'before':before,'after':after,'delta':[(b-a)&0xffffffff for a,b in zip(before['base'],after['base'])],
        'peak':np.max(np.abs(data.astype(np.int32)),axis=0).tolist(),
        'rms':np.sqrt(np.mean(data.astype(np.float64)**2,axis=0)).tolist(),
        'nonzero':np.count_nonzero(data,axis=0).tolist(),'coreaudio_status':str(sd.get_status())}
args.output.parent.mkdir(parents=True,exist_ok=True)
args.output.with_suffix('.json').write_text(json.dumps(report,indent=2)+'\n')
with wave.open(str(args.output.with_suffix('.wav')),'wb') as wav:
    wav.setnchannels(2);wav.setsampwidth(2);wav.setframerate(48000);wav.writeframes(data.astype('<i2').tobytes())
print(json.dumps(report,indent=2))
