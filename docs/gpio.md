# MCU Pinout & GPIO Reference (Rev E SW4)

Applies to the **Rev E SW4 PCB** with `U4` **Artery AT32F405KCU7-4 (QFN32, 3.3 V logic)**. Pin numbers refer to QFN32 package pads; directions are from the MCU's perspective.

## Keys, LED & Power Control

| Pin | GPIO | Signal | Direction / Config | Connection & Function |
| ---: | --- | --- | --- | --- |
| 8 | `PA2` | `KEY_MINUS` | Input, internal pull-up (active low) | `SW1` side tactile key; sends USB HID Volume Decrement (`0xEA`) |
| 9 | `PA3` | `KEY_PLUS` | Input, internal pull-up (active low) | `SW2` side tactile key; sends USB HID Volume Increment (`0xE9`) |
| 10 | `PA4` | `KEY_MON` | Reserved input (active low) | `SW3` side tactile key; reserved for direct monitoring (not yet implemented) |
| 11 | `PA5` | `LED_MON` | Push-pull output (active high) | Drives green status LED `D2` via `R49` (2.2 kΩ); lit solid after MCU init |
| 13 | `PA7` | `ADC_EN` | Push-pull output (active high) | `U2` (`ES9821Q`) `CHIP_EN` (pin 14); external `R26` 10 kΩ pull-down |
| 14 | `PB0` | `AUDIO_PWR_EN` | Push-pull output (active high) | `U6` (`TPS22918DBVR`) `ON` (pin 3); external `R3` 10 kΩ pull-down |
| 16 | `PB2` | `HP_1V8_EN` | Push-pull output (active high) | `U8` (`TPS7A2018PDBVR`) `EN` (pin 3); internal pull-down in `U8` |

- `PA7`, `PB0`, and `PB2` initialize low at reset. Startup order: assert `PB0` (`V3V3_A` & `X2` MCLK) → wait 10 ms → assert `PB2` (`V1V8_HP`) → wait 10 ms → configure I²C → assert `PA7` (`ES9821Q`).
- `SW1` and `SW2` are polled every 1 ms with 20 ms debounce and report standard HID Consumer Control volume presses; key repeat and volume steps are handled by the host OS and applied back over UAC 1.0.

## Audio & Control Interfaces

| Pin | GPIO | Alternate Function | Signal | Direction / Connection |
| ---: | --- | --- | --- | --- |
| 6 | `PA0` | Open-drain GPIO (`I2C2_SCL`, MUX4) | `I2C_SCL` | Shared I²C clock to `U2` pin 2 & `U3` pin 18; `R76` 2.2 kΩ pull-up to `V3V3_A` |
| 26 | `PB3` | Open-drain GPIO (`I2C2_SDA`, MUX4) | `I2C_SDA` | Shared I²C data to `U2` pin 3 & `U3` pin 17; `R77` 2.2 kΩ pull-up to `V3V3_A` |
| 7 | `PA1` | `I2SF5_SD` (MUX6) | `DAC_DATA` | **TX** → `R40` (22 Ω) → `U3` (`NAU88L25YGB`) `DACIN` (pin 25) |
| 32 | `PB8` | `I2SF5_SDEXT` (MUX6) | `ADC_DATA` | **RX** ← `R78` (22 Ω) ← `U2` (`ES9821Q`) `DATA2` (pin 25) |
| 29 | `PB6` | `I2SF5_WS` (MUX6) | `AUDIO_LRCK` | **Input** ← `U2` `DATA1` (via `R25` 22 Ω), shared with `U3` `FS` |
| 30 | `PB7` | `I2SF5_CK` (MUX6) | `AUDIO_BCLK` | **Input** ← `U2` `DATA_CLK` (via `R24` 22 Ω), shared with `U3` `BCLK` |

- **I²C Bus**: Firmware bit-bangs open-drain I²C at ~100 kHz on `PA0`/`PB3` (hardware `I2C2` MUX4 is also available on these pins). 7-bit addresses: `ES9821Q` = `0x20`, `NAU88L25YGB` = `0x1A`. Both pins are released floating with pull-ups disabled when audio power is cut.
- **I²SF5 Format**: Configured as **full-duplex slave transmit** (primary `SD` = TX, extended `SDEXT` = RX), Philips standard I²S, 24-bit data in 32-bit channel slots. `U2` generates `BCLK` (3.072 MHz @ 48 kHz) and `LRCK` (48 kHz) from `X2` (24.576 MHz).
- **Channel Mapping**: Hardware has one mono Hi-Z instrument input wired to `U2` CH1 (USB Left channel); `U2` CH2 is tied to `VCM`. Record mono **Input 1** in your DAW. Headphone playback is stereo.

## USB, Clock, Debug, Boot & Power

| Pin | Name | Connection & Configuration |
| ---: | --- | --- |
| 2 / 3 | `PF0` / `PF1` | `XTAL_IN` / `XTAL_OUT` — 12 MHz external crystal `Y1` with `C12` / `C13` (10 pF) |
| 4 | `NRST` | Test point `TP3`, `C50` 100 nF to `GND`, MCU internal pull-up |
| 17 | `OTGHS1_R` | `R6` 12 kΩ (1%) to `GND` — USB HS PHY reference resistor |
| 18 / 19 | `OTGHS1_D−` / `OTGHS1_D+` | Dedicated USB 2.0 HS differential pair (`USB_DM` / `USB_DP`) directly to `J3` |
| 23 / 24 | `PA13` / `PA14` | `SWDIO` / `SWCLK` routed to test points `TP1` / `TP2` |
| 31 | `PF11` / `BOOT0` | Test point `TP6`, `R41` 3.3 kΩ pull-down to `GND`; `SW4` connects to `V3V3_D` for ROM DFU entry |
| 1 / 5 / 20 | `VDD` / `VDDA` / `VDD` | Digital 3.3 V supply (`V3V3_D`) with local 100 nF / 1 µF / 4.7 µF decoupling |
| 33 | `VSS` / `VSSA` (EPAD) | Center exposed pad soldered to `GND` plane |

- QFN32 does not expose a dedicated `OTGHS` VBUS sensing pin; firmware builds with `USB_VBUS_IGNORE` for bus-powered device operation.
- `PB3` is used by I²C (`I2C_SDA`), so SWO is unused; debugging uses 2-wire SWD (`PA13`/`PA14`).

## Unconnected Pins

Pins left unconnected on the PCB: `PA6` (12), `PB1` (15), `PA11` (21), `PA12` (22), `PA15` (25), `PB4` (27), and `PB5` (28).

> **Note (`PA11` / `PA12`)**: Per the AT32F405 errata, `PA11`/`PA12` exhibit a weak parasitic pull-up in floating-input and analog modes. Firmware drives both pins low as push-pull outputs during `board_init()`.
