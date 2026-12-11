# iRig-Pro

English | [中文](README-cn.md)

**iRig-Pro** is a compact, open-source, bus-powered **USB 2.0 High-Speed** guitar and bass audio interface built around an **AT32F405** MCU, **ES9821Q** ADC, **OPA2320** 1 MΩ Hi-Z front-end, and **NAU88L25** DAC / Class-G headphone amplifier.

![iRig-Pro hardware overview](docs/images/hardware-overview.jpg)

*Top-left: assembled 50 × 26 mm PCB; Top-right: PCB fitted inside the 3D-printed enclosure (`V2-FDM`); Bottom-left: side volume/mode keycaps and USB-C port; Bottom-right: 6.35 mm Hi-Z guitar input and 3.5 mm headphone output.*

## Design Overview

- **USB Audio & Controls**: USB-C bus-powered, USB 2.0 High-Speed (480 Mbps), class-compliant **UAC 1.0** full-duplex audio (48 kHz, 16-bit USB audio / 24-bit in 32-bit I²S slots, driverless on macOS, Windows, and Linux) plus **USB HID Consumer Control** for hardware volume buttons.
- **Instrument Input**: Single-channel 6.35 mm TS Hi-Z input (1 MΩ nominal impedance) with an `OPA2320AIDRGR` unity-gain buffer and inverting differential driver feeding an `ES9821Q` ADC (CH1 active, CH2 tied to `VCM`).
- **Headphone Output**: 3.5 mm TRS stereo output driven by a `NAU88L25YGB` DAC and integrated Class-G headphone amplifier with internal charge pump (−60 to 0 dB host-controlled gain).
- **Clocking & MCU**: Single 24.576 MHz master oscillator (`SG-210STF`) shared by ADC and DAC; `ES9821Q` runs as I²S master while `AT32F405KCU7-4` (`I2SF5`) and `NAU88L25YGB` run as slaves.
- **Hardware Safety**: Cascaded analog/headphone power sequencing (`TPS22918` → `TPS7A2033` → `TPS7A2018`) with runtime headphone health monitoring that latches off the 1.8 V headphone rail if a codec fault occurs.

For full component selection, power tree, and circuit connections, see [**`docs/design.md`**](docs/design.md).
For MCU pin assignments and GPIO configuration, see [**`docs/gpio.md`**](docs/gpio.md).

## Repository Layout

| Directory | Contents |
| --- | --- |
| [`docs/`](docs/) | Hardware architecture & connections ([`design.md`](docs/design.md)), MCU pinout ([`gpio.md`](docs/gpio.md)), and hardware photos |
| [`fabrication/`](fabrication/) | PCB Gerber and BOM files for manufacturing |
| [`firmware/`](firmware/) | Bare-metal C firmware, codec drivers, Makefile, unit tests, USB DFU helper, and Artery BSP submodule |
| [`mechanics/`](mechanics/) | Final enclosure CAD deliverables for 3D printing ([`V2-FDM/`](mechanics/V2-FDM/)) and CNC aluminum ([`V2-CNC/`](mechanics/V2-CNC/)) |

## How to Build the Hardware

### 1. PCB Fabrication & Assembly

1. Order the 4-layer PCB (50 × 26 × 1.2 mm main body + 1 × 12 mm USB-C tongue) and components using the Gerber and BOM files in [`fabrication/`](fabrication/).
2. Reflow top-side SMD parts (`U1`–`U4`, `J2`, `J3`, `SW1`–`SW4`, `X2`, `Y1`, and passives), then solder bottom-side SOT-23-5/6 power devices (`U5`–`U8`) and decoupling capacitors.
3. Solder the through-hole 6.35 mm jack `J1` (`PJ-603`) last and **trim its protruding leads to ≤ 2.0 mm below the PCB bottom** (≤ 1.5 mm for the CNC enclosure), cleaning all clippings before test-fitting.

### 2. Enclosure

Choose one of the two enclosure options in [`mechanics/`](mechanics/) (parts from CNC and FDM editions are not interchangeable):

- **3D-Printed Enclosure ([`mechanics/V2-FDM/`](mechanics/V2-FDM/))**:
  - Designed for PETG (0.4 mm nozzle, 0.2 mm layer height, 4 walls).
  - Includes two lid options: **4.2 mm acrylic-window lid** (`02-lid-4p2mm.*` + laser-cut `04-acrylic-2mm.dxf` & `06-window-adhesive-0p2mm.dxf`) or **2.4 mm solid thin lid** (`02-lid-solid-2p4mm.*`).
  - Hardware required: 2× M2 heat-set inserts (OD 3.6 × L 4 mm) and 2× M2 × 6 mm low-profile button-head screws (see [`mechanics/V2-FDM/hardware.csv`](mechanics/V2-FDM/hardware.csv)). Print `08-insert-test-coupon.stl` first to verify insert fit.
- **CNC Aluminum Enclosure ([`mechanics/V2-CNC/`](mechanics/V2-CNC/))**:
  - 6061-T6 aluminum body, lid, and front plate (`01-body.step`, `02-lid.step`, `03-front.step`), POM keycaps, window/insulation DXFs, and machining notes ([`mechanics/V2-CNC/machining.csv`](mechanics/V2-CNC/machining.csv)).

## Building & Flashing Firmware

### Prerequisites

- **Arm GNU Toolchain** (`arm-none-eabi-gcc`, `arm-none-eabi-objcopy`, `arm-none-eabi-size`) in `PATH` (or passed via `TOOLCHAIN=...`)
- `make`
- `dfu-util`
- Python 3 + `pyusb` (optional, for software DFU entry without opening the enclosure)

On macOS (Homebrew):

```sh
brew install --cask gcc-arm-embedded
brew install dfu-util libusb
pip3 install pyusb
```

### Clone & Compile

Initialize the Artery BSP submodule and build:

```sh
git submodule update --init --recursive
make -C firmware
```

To use a custom toolchain path:

```sh
make -C firmware TOOLCHAIN=/path/to/bin/arm-none-eabi-
```

Build outputs are written to `firmware/build/irig-pro.elf` and `firmware/build/irig-pro.bin`.

Run host C unit tests (no hardware required):

```sh
make -C firmware test
```

### Flashing via USB DFU

**First-time flash (hardware `BOOT0`)**:

1. Hold/close `SW4` (`BOOT0`) and plug in the USB-C cable so the MCU enters Artery ROM USB DFU (`2e3c:df11`).
2. Release `SW4` and verify DFU enumeration:
   ```sh
   dfu-util -l -d 2e3c:df11
   ```
3. Flash application Flash (`alt 0` only; do not write `alt 1` option bytes):
   ```sh
   make -C firmware flash
   # equivalent to:
   # dfu-util -d 2e3c:df11 -a 0 -s 0x08000000:leave -D firmware/build/irig-pro.bin
   ```

**Subsequent updates (software DFU without opening the case)**:

Once the firmware is running, reboot directly into ROM DFU over USB:

```sh
python3 firmware/tools/dfu.py
make -C firmware flash
```

> Note: `dfu-util` may print a status-query error during `:leave` as the device disconnects to boot into the application. Verify that **`iRig-Pro HS Audio`** enumerates and the green LED `D2` turns on.

## Usage

- Select **`iRig-Pro HS Audio`** as your system input and output device.
- **Recording**: Select mono **Input 1** (left channel) in your DAW. Channel 2 is tied to `VCM` in hardware.
- **Volume Control**: Press the side **`−`** (`SW1`) and **`+`** (`SW2`) buttons to adjust system output volume via HID Consumer Control; the host updates the headphone gain over UAC 1.0 (−60 to 0 dB). `SW3` (`MON`) is currently reserved.
- **LED (`D2`)**: Lights solid green once MCU clock and GPIO initialization complete.

## Third-Party Components

- **Artery `AT32F402_405_Firmware_Library`** (`firmware/vendor/AT32F402_405_Firmware_Library`, adapted USB Audio class in `firmware/src/usb/`): BSD-3-Clause.
- **Nuvoton `NAU88L25` initialization** (`firmware/src/drivers/nau88l25.c`, adapted from `OpenNuvoton/NuMaker-mbed-Audio`): Apache-2.0 (see [`firmware/LICENSES/Apache-2.0.txt`](firmware/LICENSES/Apache-2.0.txt)).
