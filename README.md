# iRig-Pro Rev E MCU 引脚分配

适用于 **Rev E 带 SW4 的 PCB**。MCU 为 U4 **AT32F405KCU7-4（QFN32）**，逻辑电平 3.3 V。表中脚号为 U4 的封装焊盘号，信号方向以 MCU 为参照。

## 按键、指示灯与电源控制

| 脚号 | GPIO | 固件信号 | 接线与配置 |
| --- | --- | --- | --- |
| 8 | PA2 | `KEY_MINUS` | SW1，HID 音量 −，通知主机调节；输入上拉，按下为低 |
| 9 | PA3 | `KEY_PLUS` | SW2，HID 音量 +，通知主机调节；输入上拉，按下为低 |
| 10 | PA4 | `KEY_MON` | SW3，预留干声监听，后续配置输入上拉，按下为低 |
| 11 | PA5 | `LED_MON` | 经 R49 接 D2，推挽输出，高电平点亮 |
| 13 | PA7 | `ADC_EN` | U2 ES9821Q 的 `CHIP_EN`，推挽输出，高有效，R26 10 kΩ 下拉 |
| 14 | PB0 | `AUDIO_PWR_EN` | U6 TPS22918 的 `ON`，推挽输出，高有效，R3 10 kΩ 下拉。飞针网表名为 `NET_7` |
| 16 | PB2 | `HP_1V8_EN` | U8 TPS7A2018 的 `EN`，推挽输出，高有效，由 U8 片内下拉 |

- SW1/SW2 已使用片内上拉、约 1 ms 扫描和 20 ms 消抖，每次调整耳放增益 1 dB；长按 0.5 秒后每 125 ms 连调。SW3 的 MON 功能尚未实现。D2 目前作为 MCU 启动灯，上电初始化后常亮。
- 三个电源控制输出初始化为低。PB0 打开音频电源，待 `V3V3_A` 稳定后使能 PB2，待 ADC 供电和 MCLK 稳定后拉高 PA7。

## 音频接口

| 脚号 | GPIO | 外设复用 | 信号与方向 |
| --- | --- | --- | --- |
| 6 | PA0 | `I2C2_SCL`，MUX4 | `I2C_SCL`，复用开漏，R76 2.2 kΩ 上拉至 `V3V3_A` |
| 26 | PB3 | `I2C2_SDA`，MUX4 | `I2C_SDA`，双向开漏，R77 2.2 kΩ 上拉至 `V3V3_A` |
| 7 | PA1 | `I2SF5_SD`，MUX6 | `DAC_DATA`，**TX**，经 R40 到 U3 NAU88L25B 的 DACIN |
| 32 | PB8 | `I2SF5_SDEXT`，MUX6 | `ADC_DATA`，**RX**，来自 U2 ES9821Q 的 DATA2，经 R78 |
| 29 | PB6 | `I2SF5_WS`，MUX6 | `AUDIO_LRCK`，输入，由 U2 提供，U3 共用 |
| 30 | PB7 | `I2SF5_CK`，MUX6 | `AUDIO_BCLK`，输入，由 U2 提供，U3 共用 |

- **录音只有一路单声道输入**：乐器插孔接 U2 CH1，对应当前 USB 左声道；U2 CH2 接 VCM，无第二路输入。录音软件选择单声道 Input 1。USB 暂时声明 2 输入、2 输出，耳机播放仍为立体声。
- I²C2 使用 7 位地址，ES9821Q 为 `0x20`，NAU88L25B 为 `0x1A`。音频电源关闭时释放 SCL/SDA，关闭片内上拉。
- I²SF5 配置为 **全双工从机发送**，主 SD 发送，扩展 SDEXT 接收。音频格式用标准 I²S，24 位有效数据、每声道 32 位时隙。U2 输出 BCLK 和 LRCK。X2 的 24.576 MHz MCLK 经 R21 送至 U2、U3。

## USB、调试与启动

| 脚号 | 引脚 | 接线与配置 |
| --- | --- | --- |
| 2 / 3 | PF0 / PF1 | `XTAL_IN` / `XTAL_OUT`，外部 12 MHz 晶体 Y1，用于 USB HS |
| 4 | NRST | TP3，C50 100 nF 到地，使用 MCU 片内上拉 |
| 17 | OTGHS1_R | R6 12 kΩ 到地，USB HS PHY 参考 |
| 18 / 19 | OTGHS1_D− / OTGHS1_D+ | USB-C 专用 HS 差分线 `USB_DM` / `USB_DP` |
| 23 / 24 | PA13 / PA14 | `SWDIO` / `SWCLK`，分别引到 TP1 / TP2 |
| 31 | PF11 / BOOT0 | TP6，R41 3.3 kΩ 下拉。闭合 SW4 时接 `V3V3_D`，复位采样为高。正常从 Flash 启动时断开 SW4 |
| 1 / 5 / 20 | VDD / VDDA / VDD | 均接数字 3.3 V `V3V3_D` |
| 33 | VSS / VSSA（中心裸焊盘） | GND |

USB 固件使用 QFN32 的 OTGHS1 Device 配置，板上无 VBUS 检测 GPIO。PB3 由 I²C2 占用，调试使用 PA13/PA14 的 SWD。

板上悬空的 GPIO 为 PA6（12）、PB1（15）、PA11（21）、PA12（22）、PA15（25）、PB4（27）和 PB5（28）。其中 PA11/PA12 的浮空输入及模拟模式存在寄生弱上拉，见[芯片勘误第 10 页](datasheets/AT32F405_402_Errata.pdf#page=10)。

引脚接线以[投板压缩包](fabrication/iRig-Pro-RevE-SW4-Gerber.zip)内的 `FlyingProbeTesting.json` 为准，封装和复用见 [AT32 数据手册图 7](datasheets/AT32F405_402.pdf#page=30)及 [AT32 参考手册](datasheets/AT32F405_402_RM.pdf)。其余电路见 [Rev E 单档 Hi-Z 说明](docs/single-hiz.md)。

## 固件开发与下载

固件源码位于 `firmware/`。构建、GPIO 状态、无需按键进入 ROM ISP 的 `--iap` 命令及烧录方法见 [固件 README](firmware/README.md#软件进入-isp--dfu-与烧录)。

U8 接地虚焊已由用户修复，输出恢复稳定 1.799 V。2.07 基线已通过空载满幅、带耳机录放、三次重启及耳放复位断电保护测试，用户确认音乐正常且音量足够。当前 2.09 提供统一只读 USB 诊断和 DAC 开关，板上 ± 键通过 HID 通知电脑，电脑通过 UAC 1.0 统一控制音量；ADC 始终开启以维持共享音频时钟。详见[固件 README](firmware/README.md)。
