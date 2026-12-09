#!/usr/bin/env python3
"""Read NAU88L25B cached diagnostics; --refresh requests one main-loop I2C pass."""
import argparse
import json
import struct
import time
import usb.core

REGISTERS = (0x01, 0x02, 0x03, 0x0c, 0x1c, 0x1d, 0x1e, 0x2c,
             0x31, 0x32, 0x33, 0x34, 0x50, 0x58, 0x66, 0x68,
             0x6a, 0x72, 0x73, 0x74, 0x76, 0x7f, 0x80, 0x81)


def read_snapshot(dev):
    data = bytes(dev.ctrl_transfer(0xc1, 0x47, 0, 0, 128))
    if len(data) != 128:
        raise RuntimeError(f'Incomplete headphone snapshot: {len(data)} bytes')
    words = struct.unpack('<32I', data)
    if words[0] != 2 or words[6] != len(REGISTERS):
        raise RuntimeError('Unsupported or not yet initialized headphone snapshot')
    return words


def decode(words):
    regs = {reg: words[8+i] if words[2] & (1 << i) else None
            for i, reg in enumerate(REGISTERS)}
    pump = regs[0x81]
    return {
        'schema': words[0], 'generation': words[1],
        'all_reads_valid': words[2] == (1 << len(REGISTERS)) - 1,
        'read_errors_total': words[3], 'dac_initialized': bool(words[4]),
        'codec_stage': words[5],
        'runtime_fault_latched': words[5] == 3,
        'last_i2c_failure': f'0x{words[7]:08x}',
        'registers': {f'0x{r:02x}': f'0x{v:04x}' if v is not None else None
                      for r, v in regs.items()},
        'software_id': None if regs[0x58] is None else regs[0x58] & 3,
        'pump_status': None if pump is None else {
            'emergency_shutdown': bool(pump & 0x40),
            'mode1': bool(pump & 0x20),
            'not_drawing_dc': bool(pump & 0x10),
            'enabled': bool(pump & 0x08),
            'vpos_ok': bool(pump & 0x04),
            'low_voltage_current': bool(pump & 0x02),
            'max_frequency': bool(pump & 0x01),
        },
        'note': 'Cached digital status; not a measurement of C40/C41 voltages.',
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--refresh', action='store_true')
    args = parser.parse_args()
    devices = list(usb.core.find(find_all=True, idVendor=0x2e3c, idProduct=0x5730))
    if len(devices) != 1:
        raise SystemExit(f'Expected exactly one iRig-Pro; found {len(devices)}')
    dev = devices[0]
    try:
        words = read_snapshot(dev)
        if args.refresh:
            generation = words[1]
            dev.ctrl_transfer(0x41, 0x48, 0, 0, b'')
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                time.sleep(.05)
                words = read_snapshot(dev)
                if words[1] != generation:
                    break
            else:
                raise RuntimeError('Headphone snapshot refresh timed out')
        result = decode(words)
        print(json.dumps(result, indent=2))
        pump = result['pump_status']
        return 0 if (result['all_reads_valid'] and result['dac_initialized']
                     and pump['enabled']
                     and not pump['emergency_shutdown']) else 1
    except usb.core.USBError as exc:
        raise SystemExit(f'Headphone diagnostic USB request failed (requires firmware 2.05+): {exc}')
    except RuntimeError as exc:
        raise SystemExit(str(exc))


if __name__ == '__main__':
    raise SystemExit(main())
