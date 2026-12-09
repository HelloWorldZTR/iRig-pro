#!/usr/bin/env python3
"""Unified read-only USB diagnostics; --dac explicitly controls headphone power.

ADC shutdown is deliberately unavailable: ES9821Q supplies the shared I2S clock.
No interface claim/detach, register writes, or refresh requests when reading.
"""
import argparse
import json
from pathlib import Path
import struct
import time
import usb.core
import usb.util

DEBUG_BYTES = 608
ADC_REGS = [0,1,2,3,4,5,6,7,8,18,20,26,27,29,30,31,41,42,43,50,51,52,53,64,224,225,231,232,237,238,239,240]
HP_REGS = [0x01,0x02,0x03,0x0c,0x1c,0x1d,0x1e,0x2c,0x31,0x32,0x33,0x34,0x50,0x58,0x66,0x68,0x6a,0x72,0x73,0x74,0x76,0x7f,0x80,0x81]
BASE_NAMES = ['codec_stage','last_i2c_failure','codec_ready','usb_playback_packets','usb_capture_packets','dma_tx_half_blocks','dma_rx_half_blocks','playback_overflow','capture_underflow','playback_underflow','capture_overflow','last_i2c_address_acked','startup_i2c_scan_00_1f','startup_i2c_scan_20_3f','gpioa_inputs','gpiob_inputs']
AUDIO_NAMES = ['version','adc_ready','dac_ready','raw_rx_nonzero_words','raw_rx_or','raw_rx_0','raw_rx_1','raw_rx_2','raw_rx_3','capture_queue_words','playback_queue_words','i2sf_status','usb_capture_nonzero_words','usb_capture_bytes','usb_incomplete_in','usb_incomplete_out','adc_read_valid_mask','usb_feedback_packets','adc_read_errors','usb_out_stop_timeouts']
USB_NAMES = ['mic_alt','spk_alt','out_ctl','mic_ctl','feedback_ctl','frame','speed','sof_count','raw_rx_peak24_left','raw_rx_peak24_right','trace_cpu_cycles','trace_samples']
PLAY_NAMES = ['version','volume_q8','muted','applied_volume_q8','applied_mute','hp_gain_written','dac_left_written','dac_right_written','write_errors','hid_volume_down_presses','hid_volume_up_presses','legacy_adc_poll_continuous','hp_gain_read','dac_left_read','dac_right_read','mute_read','clock_read','i2s_read','tx_nonzero_frames','key_inputs_pa2_pa3','readback_errors','gain_updates','dac_osr_read','headphone_fault']
FAULTS = {0:'none',1:'i2c',2:'clock_reset_or_changed',3:'dac_rate_changed',4:'pump_off',5:'pump_emergency_shutdown'}


def find_device():
    devices = list(usb.core.find(find_all=True, idVendor=0x2e3c, idProduct=0x5730))
    if len(devices) != 1:
        raise RuntimeError(f'Expected exactly one iRig-Pro; found {len(devices)}')
    if devices[0].bcdDevice < 0x0208:
        raise RuntimeError('Unified diagnostics require firmware 2.08 or newer')
    return devices[0]


def read_words(dev):
    raw = bytes(dev.ctrl_transfer(0xc1, 0x49, 0, 0, DEBUG_BYTES, timeout=2000))
    if len(raw) != DEBUG_BYTES:
        raise RuntimeError(f'Short diagnostic response: {len(raw)} bytes')
    words = struct.unpack('<152I', raw)
    if words[:3] != (0x47445249, 1, DEBUG_BYTES):
        raise RuntimeError('Unsupported diagnostic schema')
    return words


def signed(value):
    return struct.unpack('<i', struct.pack('<I', value))[0]


def decode(words, raw=False):
    h, b, a, p, n = words[:16], words[16:32], words[32:96], words[96:120], words[120:152]
    playback = dict(zip(PLAY_NAMES, p))
    playback.update(volume_db=signed(p[1])/256, applied_volume_db=signed(p[3])/256,
                    fault_name=FAULTS.get(p[23], 'unknown'))
    result = {
        'schema': h[1], 'firmware_bcd': f'0x{h[3]:04x}',
        'control': {'dac_requested': bool(h[6]), 'adc_ready': bool(h[7]), 'dac_ready': bool(h[8]),
                    'command': h[9], 'completed': h[10], 'result': {0:'ok',1:'busy',2:'failed'}.get(h[11], 'unknown'),
                    'host_only_volume': bool(h[14]&1), 'hid_volume_keys': bool(h[14]&4), 'adc_shutdown_allowed': not bool(h[14]&2)},
        'gpio': {'analog_3v3_enable_pb0': bool(b[15]&1), 'headphone_1v8_enable_pb2': bool(b[15]&4),
                 'adc_enable_pa7': bool(b[14]&128), 'startup_led_pa5': bool(b[14]&32)},
        'counters': dict(zip(BASE_NAMES, b)),
        'audio': dict(zip(AUDIO_NAMES, a[:20])), 'usb': dict(zip(USB_NAMES, a[52:])),
        'playback': playback,
        'adc': {'last_sweep_age_ms': ((h[4]-h[12])&0xffffffff)*1000/h[5] if h[12] else None,
                'valid_mask': f'0x{a[16]:08x}',
                'registers': {f'0x{r:02x}': a[20+i] if a[16]&(1<<i) else None for i,r in enumerate(ADC_REGS)}},
        'headphone': {'generation': n[1], 'valid_mask': f'0x{n[2]:06x}', 'read_errors': n[3],
                      'snapshot_dac_ready': bool(n[4]), 'snapshot_codec_stage': n[5], 'last_i2c_failure': n[7],
                      'sample_age_ms': ((h[4]-h[13])&0xffffffff)*1000/h[5] if h[13] else None,
                      'registers': {f'0x{r:02x}': f'0x{n[8+i]:04x}' if n[2]&(1<<i) else None for i,r in enumerate(HP_REGS)}},
        'startup_trace_bytes': h[15],
    }
    if raw: result['raw_words'] = list(words)
    return result


def set_dac(dev, enabled):
    before = read_words(dev)
    if before[11] == 1:
        raise RuntimeError('DAC command is already running; retry after it completes')
    dev.ctrl_transfer(0x41, 0x4a, int(enabled), 0, b'', timeout=2000)
    expected = (before[9]+1)&0xffffffff
    deadline = time.monotonic()+5
    while time.monotonic() < deadline:
        state = read_words(dev)
        if state[9] != expected:
            raise RuntimeError('Another client changed the DAC command; inspect current status')
        if state[10] == expected and state[11] != 1:
            if state[11] or bool(state[8]) != enabled:
                raise RuntimeError(f'DAC command failed: result={state[11]}, fault={state[119]}')
            return
        time.sleep(.025)
    raise RuntimeError('DAC command did not complete within 5 seconds')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dac', choices=['on','off'], help='Explicitly enable/disable headphone rail; ADC stays on.')
    parser.add_argument('--trace', type=Path, help='Save the read-only startup GPIO trace (not a live capture).')
    parser.add_argument('--raw', action='store_true', help='Include all 152 protocol words in JSON.')
    args = parser.parse_args()
    dev = find_device()
    try:
        if args.dac is not None: set_dac(dev, args.dac == 'on')
        words = read_words(dev)
        if args.trace:
            data = b''.join(bytes(dev.ctrl_transfer(0xc1, 0x49, DEBUG_BYTES+offset, 0,
                                                   min(64, words[15]-offset)))
                            for offset in range(0, words[15], 64))
            if len(data) != words[15]: raise RuntimeError('Incomplete startup trace')
            args.trace.parent.mkdir(parents=True, exist_ok=True)
            args.trace.write_bytes(data)
        print(json.dumps(decode(words, args.raw), indent=2))
    finally:
        usb.util.dispose_resources(dev)


if __name__ == '__main__':
    try: main()
    except (RuntimeError, usb.core.USBError) as error: raise SystemExit(str(error))
