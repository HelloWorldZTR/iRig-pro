#!/usr/bin/env python3
"""Read the firmware's diagnostics without claiming the CoreAudio interfaces."""
import argparse
import json
import struct
import time
import usb.util
import usb.core

parser = argparse.ArgumentParser()
actions = parser.add_mutually_exclusive_group()
actions.add_argument('--reset', action='store_true', help='Restart the application normally.')
actions.add_argument('--iap', '--dfu', dest='dfu', action='store_true',
                     help='Reboot into ROM USB ISP/DFU and wait for enumeration.')
args = parser.parse_args()
if args.dfu and usb.core.find(idVendor=0x2e3c, idProduct=0xdf11) is not None:
    print('Already in ROM DFU (2e3c:df11).')
    raise SystemExit(0)
devices = list(usb.core.find(find_all=True, idVendor=0x2e3c, idProduct=0x5730))
if len(devices) > 1:
    raise SystemExit('Multiple audio devices found. Connect only the target board.')
device = devices[0] if devices else None
if device is None:
    raise SystemExit('iRig-Pro audio device is not connected')
if args.dfu:
    try:
        device.ctrl_transfer(0x41, 0x42, 0, 0, b'', timeout=2000)
    except usb.core.USBError as error:
        # A disconnected device can race the host's control-transfer completion.
        if error.errno != 19:
            raise SystemExit(f'Bootloader request failed: {error}. The installed firmware may need updating.')
    finally:
        usb.util.dispose_resources(device)
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if usb.core.find(idVendor=0x2e3c, idProduct=0xdf11) is not None:
            print('ROM DFU ready (2e3c:df11). Firmware can now be flashed.')
            break
        time.sleep(0.1)
    else:
        raise SystemExit('ROM DFU did not enumerate within 10 seconds. Check the connection and installed firmware.')
elif args.reset:
    device.ctrl_transfer(0x41, 0x41, 0, 0, b'')
elif device.bcdDevice >= 0x0208:
    from debug import read_words, decode
    print(json.dumps(decode(read_words(device)), indent=2))
else:
    names = ['codec_stage', 'i2c_failed_address_register', 'codec_ready',
             'usb_playback_packets', 'usb_capture_packets', 'dma_tx_half_blocks',
             'dma_rx_half_blocks', 'playback_overflow', 'capture_underflow',
             'playback_underflow', 'capture_overflow', 'last_i2c_address_acked',
             'i2c_scan_00_1f', 'i2c_scan_20_3f', 'gpioa_inputs', 'gpiob_inputs']
    values = struct.unpack('<16I', device.ctrl_transfer(0xc1, 0x40, 0, 0, 64))
    status = dict(zip(names, values))
    status['audio_power_enable_pb0'] = bool(values[15] & (1 << 0))
    status['headphone_1v8_enable_pb2'] = bool(values[15] & (1 << 2))
    status['adc_enable_pa7'] = bool(values[14] & (1 << 7))
    status['startup_led_pa5'] = bool(values[14] & (1 << 5))
    print(json.dumps(status, indent=2))
