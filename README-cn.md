# iRig-Pro

[English](README.md) | 中文

**iRig-Pro** 是一款开源、紧凑型 **USB 2.0 High-Speed** 总线供电吉他/贝斯乐器声卡，采用 **AT32F405** 主控、**ES9821Q** ADC、**OPA2320** 1 MΩ 高阻（Hi-Z）模拟前端与 **NAU88L25** DAC/Class-G 耳放。

![iRig-Pro 硬件实拍总览](docs/images/hardware-overview.jpg)

*左上：50 × 26 mm 成品裸板；右上：装入 3D 打印外壳（`V2-FDM`）内部视图；左下：侧边按键帽与 USB-C 接口；右下：6.35 mm 高阻乐器输入与 3.5 mm 耳机输出接口。*

## 设计方案简介

- **USB 音频与控制**：USB-C 总线供电，USB 2.0 High-Speed（480 Mbps），免驱 **UAC 1.0** 全双工录放（48 kHz、USB 16-bit 音频 / I²S 24-bit 装入 32-bit 时隙，支持 macOS / Windows / Linux），并通过 **USB HID Consumer Control** 支持侧边硬件音量键。
- **乐器输入**：单声道 6.35 mm TS 高阻输入（标称 1 MΩ），经 `OPA2320AIDRGR` 单位增益缓冲与反相差分驱动进入 `ES9821Q` ADC（CH1 采集乐器信号，CH2 接 `VCM`）。
- **耳机输出**：3.5 mm TRS 立体声输出，由 `NAU88L25YGB` DAC 及内置电荷泵的 Class-G 耳放驱动（主机统一控制 −60～0 dB 增益）。
- **时钟与主控**：单颗 24.576 MHz 有源晶振（`SG-210STF`）为 ADC/DAC 提供共用 MCLK；`ES9821Q` 作为 I²S 主机产生 BCLK/LRCK，`AT32F405KCU7-4`（`I2SF5`）与 `NAU88L25YGB` 均为从机。
- **供电保护**：采用受控上电与级联供电（`TPS22918` → `TPS7A2033` → `TPS7A2018`），固件每 50 ms 监测耳放状态，发生异常时自动切断 1.8 V 耳放电源并保持录音通道可用。

完整硬件选型、电源树与电路连接详见 [**`docs/design.md`**](docs/design.md)。
主控引脚分配与 GPIO 配置详见 [**`docs/gpio.md`**](docs/gpio.md)。

## 仓库结构

| 目录 | 说明 |
| --- | --- |
| [`docs/`](docs/) | 最终版硬件设计文档（[`design.md`](docs/design.md)）、主控引脚定义（[`gpio.md`](docs/gpio.md)）与实物图 |
| [`fabrication/`](fabrication/) | PCB 制板 Gerber 与 BOM 文件 |
| [`firmware/`](firmware/) | 裸机 C 固件源码、芯片驱动、Makefile、单元测试、USB DFU 跳转工具与雅特力 BSP 子模块 |
| [`mechanics/`](mechanics/) | 外壳最终制造文件：3D 打印版（[`V2-FDM/`](mechanics/V2-FDM/)）与 CNC 铝合金版（[`V2-CNC/`](mechanics/V2-CNC/)） |

## 硬件制作指南

### 1. PCB 打样与焊接装配

1. 使用 [`fabrication/`](fabrication/) 目录中的 Gerber 与 BOM 文件制作四层 PCB（主体 50 × 26 × 1.2 mm，含 1 × 12 mm USB 舌片）并采购元件。
2. 顶面回流焊主要贴片器件（`U1`–`U4`、`J2`、`J3`、`SW1`–`SW4`、`X2`、`Y1` 及阻容），背面焊接 SOT-23-5/6 电源芯片（`U5`–`U8`）及去耦电容。
3. 最后焊接通孔 6.35 mm 插座 `J1`（`PJ-603`），**务必将焊后伸出板底的引脚剪短至 ≤ 2.0 mm**（若装入 CNC 壳体需 ≤ 1.5 mm），并清理金属碎屑。

### 2. 外壳制作

[`mechanics/`](mechanics/) 提供两种外壳方案（两版零件不可混用）：

- **3D 打印外壳（[`mechanics/V2-FDM/`](mechanics/V2-FDM/)）**：
  - 推荐使用 PETG 打印（0.4 mm 喷嘴、0.2 mm 层高、4 道墙）。
  - 提供两种顶盖：**4.2 mm 亚克力窗盖**（`02-lid-4p2mm.*` + 激光切割 `04-acrylic-2mm.dxf` 与 `06-window-adhesive-0p2mm.dxf`）或 **2.4 mm 一体无窗薄盖**（`02-lid-solid-2p4mm.*`）。
  - 紧固件：2 枚 M2 热熔螺母（OD 3.6 × L 4 mm）与 2 颗 M2 × 6 mm 低圆头螺丝（详见 [`mechanics/V2-FDM/hardware.csv`](mechanics/V2-FDM/hardware.csv)）。建议先打印 `08-insert-test-coupon.stl` 测试热熔孔径。
- **CNC 铝合金外壳（[`mechanics/V2-CNC/`](mechanics/V2-CNC/)）**：
  - 6061-T6 铝合金底壳、顶盖、前挡板（`01-body.step`、`02-lid.step`、`03-front.step`）、POM 键帽、窗片/绝缘膜 DXF 及加工说明（[`mechanics/V2-CNC/machining.csv`](mechanics/V2-CNC/machining.csv)）。

## 固件编译与刷写

### 环境依赖

- **Arm GNU Toolchain**（`arm-none-eabi-gcc`、`arm-none-eabi-objcopy`、`arm-none-eabi-size`），加入 `PATH` 或通过 `TOOLCHAIN=...` 指定
- `make`
- `dfu-util`
- Python 3 + `pyusb`（可选，用于软件触发进入 ROM DFU，无需拆壳按按键）

macOS（Homebrew）安装示例：

```sh
brew install --cask gcc-arm-embedded
brew install dfu-util libusb
pip3 install pyusb
```

### 拉取子模块并编译

```sh
git submodule update --init --recursive
make -C firmware
```

如需指定工具链路径：

```sh
make -C firmware TOOLCHAIN=/path/to/bin/arm-none-eabi-
```

编译产物位于 `firmware/build/irig-pro.elf` 与 `firmware/build/irig-pro.bin`。

运行主机端 C 单元测试（无需连接开发板）：

```sh
make -C firmware test
```

### 通过 USB DFU 刷写固件

**首次刷写（硬件 `BOOT0`）**：

1. 按住/闭合 `SW4`（`BOOT0`）后插入 USB-C，芯片将枚举为雅特力 ROM USB DFU（`2e3c:df11`）。
2. 松开 `SW4`，确认检测到 DFU 设备：
   ```sh
   dfu-util -l -d 2e3c:df11
   ```
3. 刷写应用区 Flash（仅操作 `alt 0`，切勿写入 `alt 1` 选项字节）：
   ```sh
   make -C firmware flash
   # 等效命令：
   # dfu-util -d 2e3c:df11 -a 0 -s 0x08000000:leave -D firmware/build/irig-pro.bin
   ```

**后续升级（免拆壳软件进入 DFU）**：

固件正常运行时，可直接通过 USB 命令重启进入 ROM DFU：

```sh
python3 firmware/tools/dfu.py
make -C firmware flash
```

> 提示：使用 `:leave` 自动跳转应用时，设备断开可能导致 `dfu-util` 输出状态查询报错；请以系统重新枚举出 **`iRig-Pro HS Audio`** 且绿色指示灯 `D2` 点亮为准。

## 使用说明

- 在系统音频设置中选择 **`iRig-Pro HS Audio`** 作为输入/输出设备。
- **录音**：在 DAW 中选择单声道 **Input 1**（左声道）；硬件第二通道固定接 `VCM`。
- **音量调节**：侧边 **`−`**（`SW1`）与 **`+`**（`SW2`）键通过 HID Consumer Control 调节系统输出音量，再由主机经 UAC 1.0 同步下发到耳放（−60～0 dB）。`SW3`（`MON`）目前为预留按键。
- **状态灯（`D2`）**：MCU 完成时钟与 GPIO 初始化后常亮绿灯。

## 第三方组件与许可

- **Artery `AT32F402_405_Firmware_Library`**（`firmware/vendor/AT32F402_405_Firmware_Library` 及 `firmware/src/usb/` 中基于其修改的 USB Audio 类）：BSD-3-Clause。
- **Nuvoton `NAU88L25` 初始化参考**（`firmware/src/drivers/nau88l25.c`，改编自 `OpenNuvoton/NuMaker-mbed-Audio`）：Apache-2.0（许可全文见 [`firmware/LICENSES/Apache-2.0.txt`](firmware/LICENSES/Apache-2.0.txt)）。
