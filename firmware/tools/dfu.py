#!/usr/bin/env python3
"""Reboot a running iRig-Pro into AT32 ROM USB DFU (2e3c:df11) or soft-reset."""
import argparse
import time
import usb.core
import usb.util

VID = 0x2E3C
APP_PID = 0x5730
DFU_PID = 0xDF11


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--reset",
        action="store_true",
        help="Perform a normal software reset instead of entering ROM DFU.",
    )
    args = parser.parse_args()

    if not args.reset and usb.core.find(idVendor=VID, idProduct=DFU_PID) is not None:
        print("Already in ROM DFU (2e3c:df11).")
        return

    devices = list(usb.core.find(find_all=True, idVendor=VID, idProduct=APP_PID))
    if len(devices) > 1:
        raise SystemExit("Multiple iRig-Pro devices found. Connect only one target board.")
    if not devices:
        raise SystemExit("iRig-Pro audio device (2e3c:5730) not found.")

    device = devices[0]
    req = 0x41 if args.reset else 0x42
    try:
        device.ctrl_transfer(0x41, req, 0, 0, b"", timeout=2000)
    except usb.core.USBError as error:
        if error.errno != 19:  # ENODEV expected as device disconnects to reboot
            raise SystemExit(f"USB control request failed: {error}")
    finally:
        usb.util.dispose_resources(device)

    if args.reset:
        print("Software reset requested.")
        return

    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if usb.core.find(idVendor=VID, idProduct=DFU_PID) is not None:
            print("ROM DFU ready (2e3c:df11). Run dfu-util to flash firmware.")
            return
        time.sleep(0.1)
    raise SystemExit("ROM DFU did not enumerate within 10 seconds.")


if __name__ == "__main__":
    main()
