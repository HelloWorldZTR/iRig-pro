#!/usr/bin/env python3
"""Inspect playback gain; optionally change UAC1 master volume/mute or ADC polling."""
import argparse
import array
import json
import struct
import time
import usb.core

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--volume-db', type=int, choices=range(-60, 1), metavar='-60..0')
parser.add_argument('--mute', choices=['on', 'off'])
parser.add_argument('--adc-poll', choices=['once', 'continuous'],
                    help='once also stops continuous ADC register polling (normal quiet mode).')
args = parser.parse_args()
devices = list(usb.core.find(find_all=True, idVendor=0x2e3c, idProduct=0x5730))
if len(devices) != 1:
    raise SystemExit(f'Expected exactly one iRig-Pro; found {len(devices)}')
dev = devices[0]

def set_control(selector, payload):
    # CoreAudio owns interface 0. Use the backend EP0 transfer without PyUSB's
    # automatic exclusive claim; do not detach the system audio driver.
    dev._ctx.managed_open()
    data = array.array('B', payload)
    dev._ctx.backend.ctrl_transfer(dev._ctx.handle, 0x21, 1, selector << 8,
                                  0x0500, data, 2000)

if args.volume_db is not None:
    set_control(2, struct.pack('<h', args.volume_db * 256))
if args.mute is not None:
    set_control(1, bytes([args.mute == 'on']))
if args.adc_poll is not None:
    dev.ctrl_transfer(0x41, 0x46, int(args.adc_poll == 'continuous'), 0, b'')
if args.volume_db is not None or args.mute is not None:
    time.sleep(.15)
x = struct.unpack('<24I', dev.ctrl_transfer(0xc1, 0x45, 0, 0, 96))
def signed(value):
    return struct.unpack('<i', struct.pack('<I', value))[0]
print(json.dumps({
    'version': x[0], 'volume_db': signed(x[1]) / 256, 'muted': bool(x[2]),
    'applied_volume_db': signed(x[3]) / 256, 'applied_mute': bool(x[4]),
    'write_errors': x[8], 'minus_events': x[9], 'plus_events': x[10],
    'adc_poll_continuous': bool(x[11]),
    'nau_readback': {hex(reg): hex(x[12+i]) for i, reg in enumerate([0x32,0x33,0x34,0x31,0x03,0x1c])},
    'tx_nonzero_frames': x[18], 'key_inputs_pa2_pa3': x[19],
    'readback_errors': x[20], 'gain_updates': x[21], 'dac_osr_register': hex(x[22]),
    'headphone_fault': x[23],
    'headphone_fault_name': {0: 'none', 1: 'i2c', 2: 'clock_reset_or_changed',
                            3: 'dac_rate_changed', 4: 'pump_off',
                            5: 'pump_emergency_shutdown'}.get(x[23], 'unknown'),
}, indent=2))
