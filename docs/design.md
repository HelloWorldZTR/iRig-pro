# iRig-Pro Hardware Design (Rev E)

This document describes the final **Rev E (SW4, Single-Range Hi-Z)** hardware selection and circuit connections for **iRig-Pro**, a compact USB 2.0 High-Speed bus-powered instrument audio interface for guitar and bass.

For the MCU pinout and GPIO configuration, see [`gpio.md`](gpio.md).

## 1. System Overview

- **Host Interface**: USB-C bus-powered, USB 2.0 High-Speed (480 Mbps), UAC 1.0 full-duplex audio + HID Consumer Control volume buttons (driverless).
- **Instrument Input**: Single-channel 6.35 mm TS Hi-Z input, 1 MΩ nominal input impedance, unity-gain buffer with differential ADC driver.
- **Headphone Output**: 3.5 mm TRS stereo headphone output driven by an integrated Class-G headphone amplifier with internal charge pump.
- **Audio Clocking**: Single 24.576 MHz oscillator (`X2`), supporting the 48 kHz clock family (48 / 96 / 192 kHz in hardware; current firmware runs at 48 kHz, 24-bit in 32-bit I²S slots, 16-bit USB audio).
- **Controls & Indicators**: Side tactile switches for Volume `−` (`SW1`), Volume `+` (`SW2`), and reserved `MON` (`SW3`); internal `BOOT0` switch (`SW4`) for ROM DFU recovery; green status LED (`D2`).
- **Form Factor**: 4-layer FR-4 PCB, 50 × 26 × 1.2 mm main body with a 1 × 12 mm USB-C tongue (51 mm total length) and two Ø2.2 mm NPTH mounting holes at the USB end.

```mermaid
flowchart LR
    J1["J1: 6.35 mm TS"] --> AFE["R60 / C60 / R61 (1 MΩ Hi-Z)"]
    AFE --> U1["U1: OPA2320AIDRGR<br/>Buffer + Diff Driver"]
    U1 --> RC["36 Ω / 1 nF / 100 pF"]
    RC --> U2["U2: ES9821Q<br/>ADC (I²S Master, 0x20)"]
    U2 -->|ADC_DATA| U4["U4: AT32F405KCU7-4<br/>MCU (USB HS + I²SF5 Slave)"]
    J3["J3: USB-C"] <-->|USB 2.0 HS| U4
    U4 -->|DAC_DATA| U3["U3: NAU88L25YGB<br/>DAC + Class-G Amp (0x1A)"]
    U3 --> J2["J2: 3.5 mm TRS"]
    X2["X2: 24.576 MHz Osc"] -->|MCLK| U2
    X2 -->|MCLK| U3
    U2 -->|BCLK / LRCK| U4
    U2 -->|BCLK / LRCK| U3
    U4 -.->|I²C 3.3 V| U2
    U4 -.->|I²C 3.3 V| U3
```

## 2. Core Component Selection

| Ref | Function | Part Number | Package | Notes |
| --- | --- | --- | --- | --- |
| `U4` | USB MCU | Artery `AT32F405KCU7-4` | QFN32 (4 × 4 mm) | 216 MHz Cortex-M4F, integrated USB 2.0 HS PHY, full-duplex `I2SF5`, 256 KB Flash |
| `U2` | Audio ADC | ESS `ES9821Q` | QFN28 (5 × 5 mm) | I²C software mode (`0x20`), I²S master, 24-bit in 32-bit slots |
| `U3` | DAC / Headphone Amp | Nuvoton `NAU88L25YGB` | QFN32 (5 × 5 mm) | I²C (`0x1A`), 24-bit stereo DAC, Class-G headphone amp, internal charge pump |
| `U1` | Hi-Z Front-End Op-Amp | TI `OPA2320AIDRGR` | WSON-8 (3 × 3 mm) | Low-noise CMOS dual op-amp; unity Hi-Z buffer + inverting differential driver |
| `U5` | Digital 3.3 V LDO | TI `TLV75533PDBVR` | SOT-23-5 | `VBUS` → `V3V3_D` (always-on MCU/USB rail) |
| `U6` | Audio Load Switch | TI `TPS22918DBVR` | SOT-23-6 | `VBUS` → `V5V_AUDIO_SW`, controlled by `PB0`, slew-rate limited |
| `U7` | Analog 3.3 V LDO | TI `TPS7A2033PDBVR` | SOT-23-5 | `V5V_AUDIO_SW` → `V3V3_A` (analog 3.3 V rail) |
| `U8` | Headphone 1.8 V LDO | TI `TPS7A2018PDBVR` | SOT-23-5 | `V3V3_A` → `V1V8_HP`, controlled by `PB2` |
| `X2` | Audio Master Clock | Epson `X1G0041710032` (`SG-210STF`) | SMD2520-4 | 24.576 MHz 3.3 V CMOS oscillator powered by `V3V3_A` |
| `Y1` | MCU Crystal | `X2B012000B91H-U` | SMD2520-4 | 12 MHz passive crystal for MCU PLL & USB HS PHY (`C12`/`C13` 10 pF) |
| `FB1`, `FB3` | Supply Isolation | Murata `BLM18PG121SN1D` | 0603 | 120 Ω @ 100 MHz ferrite beads isolating `V3V3_ADC` and `V3V3_DAC` |
| `J1` | Instrument Input | HOOYA `PJ-603` | Through-hole | 6.35 mm jack wired for mono TS; leads trimmed ≤ 2.0 mm below PCB bottom |
| `J2` | Headphone Output | HRO `PJ-327C-4A` | SMD | 3.5 mm stereo TRS jack |
| `J3` | USB-C Receptacle | HRO `TYPE-C-31-M-12` | SMD / TH tabs | 16-pin USB 2.0 Type-C, dual 5.1 kΩ `CC` pull-downs (`R1`/`R2`) |
| `SW1`–`SW3` | Side Tactile Keys | ALPS `SKSCLCE010` | Side-actuated SMD | Volume `−`, Volume `+`, and reserved `MON` |
| `SW4` | Boot Switch | Tactile / Boot switch | SMD | Pulls `BOOT0` to `V3V3_D` for hardware ROM DFU entry |
| `D2` | Status LED | `LTST-C190KGKT` | 0603 | Green LED driven by `PA5` through `R49` (2.2 kΩ) |

## 3. Power Architecture & Sequencing

```mermaid
flowchart LR
    VBUS["USB VBUS (5 V)"] --> U5["U5: TLV75533PDBVR"] --> V3V3D["V3V3_D (3.3 V)<br/>U4 MCU + USB PHY"]
    VBUS --> U6["U6: TPS22918DBVR<br/>EN: PB0"] --> V5VA["V5V_AUDIO_SW (5 V)"]
    V5VA --> U7["U7: TPS7A2033PDBVR"] --> V3V3A["V3V3_A (3.3 V)<br/>U1, X2, I²C Pull-ups"]
    V3V3A --> FB1["FB1"] --> V3V3ADC["V3V3_ADC<br/>U2 ES9821Q"]
    V3V3A --> FB3["FB3"] --> V3V3DAC["V3V3_DAC<br/>U3 VDDB / VDDMIC"]
    V3V3A --> U8["U8: TPS7A2018PDBVR<br/>EN: PB2"] --> V1V8HP["V1V8_HP (1.8 V)<br/>U3 VDDA / VDDC"]
```

- **Digital Rail (`V3V3_D`)**: `U5` (`C1` 1 µF in, `C2` 4.7 µF out) powers `U4` (`VDD`/`VDDA`) continuously whenever USB is connected.
- **Switched Audio Supply (`V5V_AUDIO_SW` → `V3V3_A`)**: `U6` (`C3` 1 µF in, `C4` 1 nF slew control, `R4` 1 kΩ quick-output-discharge, `R3` 10 kΩ pull-down on `ON`) gates inrush to `U7` (`C5` 1 µF in, `C6` 4.7 µF out). `V3V3_A` supplies `U1`, `X2`, the I²C pull-ups (`R76`/`R77`), `FB1` → `V3V3_ADC`, `FB3` → `V3V3_DAC`, and `U8`.
- **Headphone 1.8 V Rail (`V1V8_HP`)**: Cascaded from `V3V3_A` through `U8` (`C30` 1 µF in, `C31` 4.7 µF out; internal EN pull-down) to power `NAU88L25YGB` `VDDA` (pins 1, 6) and `VDDC` (pin 22). Cascading reduces LDO thermal dissipation and satisfies the `NAU88L25` cross-rail constraints (`VDDMIC > VDDA − 1.2 V`, `VDDB > VDDC − 0.6 V`).
- **Internal Regulators & Charge Pump**:
  - `ES9821Q` internal `VREF` (pin 6) and `VREF_BUF` (pin 7) each decouple with 4.7 µF (`C25`, `C26`). Internal `DVDD` (pin 22) and `PLL_HVREG` (pin 19) each decouple with 1 µF (`C24`, `C23`) and must never be driven externally.
  - `NAU88L25YGB` `VREF` (pin 4) decouples with 4.7 µF (`C39`). Its Class-G charge pump uses three 2.2 µF MLCCs: `C40` (`CPOUTP` pin 7 to GND), `C41` (`CPOUTN` pins 9/14 tied together to GND), and `C42` (flying capacitor between `CPCA` pin 11 and `CPCB` pin 10).
- **Power-Up / Power-Down Sequence**:
  1. At boot, `PB0` (`AUDIO_PWR_EN`), `PB2` (`HP_1V8_EN`), and `PA7` (`ADC_EN`) initialize low.
  2. Firmware asserts `PB0` → waits 10 ms → asserts `PB2` → waits 10 ms → configures `PA0`/`PB3` open-drain I²C → asserts `PA7` → waits 20 ms for `X2` and `U2` startup → initializes `ES9821Q` → runs staged `NAU88L25YGB` startup.
  3. On runtime headphone fault (I²C error, clock/OSR reset, or charge-pump fault), firmware immediately mutes DMA TX and pulls `PB2` low to latch off `V1V8_HP` while keeping `ES9821Q` and USB recording running.

## 4. Analog Front-End & ADC Connections

The input stage is a fixed single-range 1 MΩ Hi-Z front-end feeding `ES9821Q` Channel 1 differentially:

- **Input Coupling & Bias**:
  `J1` Tip (pin 4) → `R60` (1 kΩ) → `C60` (220 nF) → `HIZ_IN` (`U1` pin 3). `R61` (1 MΩ) biases `HIZ_IN` to `VCM`, forming a ~0.72 Hz high-pass filter. `J1` Ring (pin 5) and Sleeve (pin 2) connect to `GND`; pin 3 (NC switch contact) is unconnected.
- **Common-Mode Reference (`VCM`)**:
  Derived from `U2` `VREF_BUF` (pin 7) through `R70` / `R71` (10 kΩ / 10 kΩ divider, ~1.4 V), decoupled to `GND` by `C64` (10 µF) // `C65` (100 nF).
- **Buffer & Differential Driver (`U1` `OPA2320AIDRGR`)**:
  - `U1A` (pins 1, 2, 3): unity-gain follower (`A_OUT = VCM + Vin`).
  - `U1B` (pins 5, 6, 7): unity-gain inverter around `VCM` with matched 0.1% resistors `R64` / `R65` (2 kΩ each), producing `B_OUT = VCM − Vin` (total differential gain = 2× / +6 dB).
- **ADC Input RC & Unused Channel**:
  `A_OUT` → `R66` (36 Ω) → `U2` `IN_P1` (pin 9); `B_OUT` → `R67` (36 Ω) → `U2` `IN_M1` (pin 10). `C61` (1 nF C0G) bridges `IN_P1`–`IN_M1`, with `C62` / `C63` (100 pF C0G) to `GND` for RF/kickback filtering.
  Unused Channel 2 (`IN_P2` pin 12, `IN_M2` pin 11) is tied directly to `VCM`.
- **ADC Configuration Strapping**:
  `MODE` (pin 18), `ADDR0` (pin 1), `ADDR1` (pin 28), and `RT1` (pin 16) are tied to `GND` for I²C software mode at 7-bit address `0x20`. `CHIP_EN` (pin 14) is driven by `PA7` with `R26` (10 kΩ) pull-down.

## 5. Audio Clocks, I²S, I²C & Headphone Output

- **Shared Master Clock**: `X2` (`ST` and `VCC` on `V3V3_A`, `C28` 100 nF) drives `AUDIO_MCLK` (24.576 MHz) via `R21` (22 Ω) to `U2` `ACLK1` (pin 17) and `U3` `MCLK` (pin 19).
- **Shared I²S Bus (3.3 V logic, standard Philips I²S, 24-bit data in 32-bit slots)**:
  - `U2` (`ES9821Q`) is the **I²S Master** and must remain enabled even during playback-only operation to keep driving clocks.
  - `AUDIO_BCLK`: `U2` pin 27 → `R24` (22 Ω) → `U4` `PB7` (pin 30) & `U3` `BCLK` (pin 26).
  - `AUDIO_LRCK`: `U2` pin 26 → `R25` (22 Ω) → `U4` `PB6` (pin 29) & `U3` `FS` (pin 23).
  - `ADC_DATA`: `U2` pin 25 → `R78` (22 Ω) → `U4` `PB8` (pin 32, `I2SF5_SDEXT` RX).
  - `DAC_DATA`: `U4` `PA1` (pin 7, `I2SF5_SD` TX) → `R40` (22 Ω) → `U3` `DACIN` (pin 25).
- **Shared I²C Bus (3.3 V open-drain)**:
  - `I2C_SCL`: `U4` `PA0` (pin 6) → `U2` `SCL` (pin 2) & `U3` `SCLK` (pin 18), pulled up to `V3V3_A` via `R76` (2.2 kΩ).
  - `I2C_SDA`: `U4` `PB3` (pin 26) ↔ `U2` `SDA` (pin 3) & `U3` `SDIO` (pin 17), pulled up to `V3V3_A` via `R77` (2.2 kΩ).
  - 7-bit addresses: `ES9821Q` = `0x20`, `NAU88L25YGB` = `0x1A` (`GPIO1` pin 16 tied to `GND`).
  - When audio power is off, the MCU releases `PA0`/`PB3` as floating inputs without internal pull-ups to avoid back-powering the codecs.
- **Headphone Output (`U3` → `J2`)**:
  - `U3` `HPL` (pin 12) → `J2` Tip (pin 2); `U3` `HPR` (pin 13) → `J2` Ring (pin 3); `J2` Sleeve (pin 1) → `GND`; `J2` pin 4 unconnected.
  - Fixed TRS configuration: `U3` unused pins (`MICBIAS`, `IRQ`, `ADCOUT`, `JKDET`, `JKSLV`, `JKR2`, `MIC+`, `MIC−`) are left unconnected, and microphone/jack-detect features are kept disabled in firmware.

## 6. USB-C & Mechanical Notes

- **USB 2.0 HS**: `J3` `A6`/`B6` (`USB_DP`) connect directly to `U4` `OTGHS1_D+` (pin 19); `A7`/`B7` (`USB_DM`) connect to `U4` `OTGHS1_D−` (pin 18). `A5` (`CC1`) and `B5` (`CC2`) each have an independent 5.1 kΩ pull-down (`R1`, `R2`) to `GND`. USB shield connects to `GND` via `R7` (0 Ω). `U4` pin 17 (`OTGHS1_R`) connects to `GND` via `R6` (12 kΩ 1%).
- **PCB Stackup & Assembly**: 4-layer PCB with continuous `GND` on L2. Top side carries QFN/SON ICs and main SMD passives; bottom side carries SOT-23-5/6 regulators (`U5`–`U8`) and local decoupling. Through-hole jack `J1` is soldered after SMD reflow, and its protruding leads must be trimmed to **≤ 2.0 mm below the PCB bottom** (≤ 1.5 mm for the CNC enclosure).
