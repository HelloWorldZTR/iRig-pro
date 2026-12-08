# iRig-Pro USB HS 固件

目标板为根目录 README 中的 AT32F405KCU7-4 / Rev E SW4 版本。

当前实现固定 48 kHz、USB 16-bit 双声道录放，I²SF5 使用 24-bit / 32-bit 时隙。录音左声道对应乐器输入，右声道对应硬件接 VCM 的第二 ADC 通道。系统输出音量/静音与板上音量 ± 键已接入，MON 尚未实现。D2（PA5，原 MON 灯）现用作启动指示，MCU 完成时钟和 GPIO 初始化后立即常亮，独立于 codec 初始化结果。耳机总增益默认 −12 dB，可调范围 −60～0 dB。

## 当前版本：时钟修复与音量控制（2026-12-09）

固件设备版本 `bcdDevice=2.02`，二进制 **21,212 字节**，已通过 Arm GNU Toolchain 编译、ROM DFU 烧录和逐字节回读校验。USB 仍使用雅特力官方库。用户已确认电脑系统音量/静音与板上 ± 键均能调节实际声音；修正 DAC 时钟后，同一段音乐的固定吱声消失，音乐正常。

原配置将外部 24.576 MHz 直接作为 NAU 内部 MCLK，只对 DAC 分频并选择 OSR 256。现按 NAU88L25B 手册第 9 章设置内部 MCLK 为 256fs：`CLK_DIVIDER(0x03)=0x0012`，外部 24.576 MHz → 内部 MCLK 12.288 MHz → DAC 时钟 6.144 MHz；`DAC_CTRL1(0x2C)=0x0002` 选择 OSR 128，得到 48 kHz。两个寄存器已读回确认。时钟在使能 DAC 前配置，避免运行中切换引起杂音。

定位过程保留了区分证据：关闭持续 I²C 寄存器轮询后，用户反馈吱声基本没变；60 秒全零播放期间用户反馈无吱声，MCU TX 非零帧计数增量为 0，稳定段 USB/DMA 正常、缓冲错误无新增；随后修正时钟，用户确认有声音乐正常。这也说明只测 DMA、USB 包计数或静音传输不能代替有声验收。最终真实音乐播放取样三秒，USB 录放各完成 3006 包，四种缓冲错误增量均为零。

本机完整记录在 `build/playback-final-validation.json`、`build/volume-control-check.json`、`build/coreaudio-volume-properties.json`、`build/noise-silence-retest.json`。构建产物和原始测试文件不入 Git；提交中的摘要见 [验证记录](validation/playback-2026-12-09.md)。

## 音量与静音用法

- 系统选择 `iRig-Pro HS Audio` 后，可用系统输出音量与静音。USB UAC1 声明播放主声道的 Volume/Mute Feature Unit，音量用有符号 1/256 dB 单位，范围 −60～0 dB，步长 1 dB；录音增益仍固定。
- SW1 / PA2 为音量 −，SW2 / PA3 为音量 ＋。20 ms 消抖，每次 1 dB；长按 0.5 秒后每 125 ms 连调。＋键同时解除静音。按键与 USB 共同修改同一份目标增益；未增加 USB 控件状态通知端点，因此实体键操作后，系统滑块不保证立即同步显示。
- 上电固件默认 −12 dB，主机可能恢复自己的音量设置。前 54 dB 使用耳放模拟衰减，剩余 6 dB 使用 DAC 数字衰减；静音同时控制 DAC soft mute 与耳机输出 mute。所有 I²C 写入及回读在主循环处理，不在 USB/DMA 中断执行。
- ADC 寄存器默认只在启动后读取一轮，避免持续轮询；需要新数据时手动刷新。暂停播放并不等于静音数据仍在传输，本机播放器暂停时会关闭音频端点。

```sh
# 读取目标增益、应用增益、耳放寄存器回读与按键事件计数
firmware/.venv/bin/python firmware/tools/playback_control.py
firmware/.venv/bin/python firmware/tools/playback_control.py --volume-db -24
firmware/.venv/bin/python firmware/tools/playback_control.py --mute on
firmware/.venv/bin/python firmware/tools/playback_control.py --mute off
# 刷新一轮 ADC 诊断，同时停止连续轮询
firmware/.venv/bin/python firmware/tools/playback_control.py --adc-poll once
# 仅排查时需要：重新启用持续 ADC 轮询
firmware/.venv/bin/python firmware/tools/playback_control.py --adc-poll continuous
```

播放诊断：厂商请求 `0xC1/0x45`，`wValue=wIndex=0`，最长 96 字节（24 个小端 uint32）。`0x41/0x46`、`wIndex=wLength=0` 请求 ADC 读取，`wValue=0` 表示一轮、`1` 表示连续。寄存器缓存不是实时测量；读取诊断本身不会触发 I²C 轮询。

## 新板初始验证记录（修复时钟前）

新板使用相同的 19,492 字节固件，Flash 回读一致。此前耳放 `0x1A` 持续无 ACK；用户处理 U3 引脚后，软件复位重新扫描已检测到 `0x1A`、`0x20`、`0x24`，`codec_stage=2`、`adc_ready=1`、`dac_ready=1`，I²C 错误为零。

耳放恢复后的十秒静音播放/同时录音完成：收到 10,239 个播放包、发送 10,275 个录音包、完成 641 个反馈包；录音欠载/溢出和播放溢出增量均为零，整个启停过程播放欠载增量为 1，CoreAudio 无报错。左声道峰值 442、RMS 73.17，右声道峰值 1（USB 16-bit 样本）。此前耳放未就绪时大量播放缓存错误已不再出现，但实际耳机出声和音质仍需试听或模拟测量，不能用静音传输代替验收。

记录：`build/new-board-20261209-01/dac-recovered-01/duplex.json` 和同名 WAV；刷写校验见该新板目录的 `flash-validation.json`。该目录保留耳放修复前的检查记录，修复后的状态以上述 `dac-recovered-01` 为准。

## 首块板验证记录

更新于 2026-12-09。清理后的固件已使用 Arm 官方 GNU Toolchain 编译，经 ROM DFU 刷入 **19,492 字节并逐字节回读一致**。macOS 枚举名称为 `iRig-Pro HS Audio`，USB 速率 480 Mbps，CoreAudio 显示 2 输入、2 输出。软件进入 ROM ISP、返回声卡模式、普通重启后 ADC/DAC 重新初始化和 DMA 运行均已验证，无需操作 SW4。当前源码与板上版本一致；验证索引和固件 SHA-256 见 `build/post-repair-validation.json`。

**ADC → MCU → USB → 主机录音链路已恢复。** 先前 PB8（ADC_DATA）与 PB6（LRCK）在 4096 个 GPIO 采样点中全部相同；用户断电确认短路并修复。修复后同长度快照有 2408 个采样点不同，DATA 出现独立跳变。十秒录音左声道峰值 946/32768（约 −30.8 dBFS）、RMS 480，频谱主要是 50 Hz 及其谐波，与当前空线拾取工频一致；右声道在 USB 16-bit 录音中为零，符合 CH2 接 VCM 的硬件连接。记录见 `build/post-repair-trace.json`、`build/post-repair-duplex.json` 和同名 WAV。

USB HS 反馈端点间隔和反馈包续传已修复：UAC1 数据端点保持 `bInterval=4`（1 ms），反馈端点也用 `bInterval=4`，从接口启动和反馈完成回调发送反馈。修复短路后的十秒静音播放/同时录音收到 10,235 个播放包、发送 10,267 个录音包，capture underflow/overflow 和 playback overflow 均未增加，CoreAudio 无错误。三次五秒重复启停均成功，每次取中间三秒检查，四种缓冲错误增量均为零，停止后 USB 音频包计数停止。记录：`build/post-repair-repeat.json`。

**仍待验收：** 已知音源（吉他/测试信号）的幅度、失真和音质，以及耳机实际模拟播放。当前没有这类信号源，静音播放只能验证传输，不能证明耳放输出正常。启停边界每次累计约 1 次 playback underflow，部分检查有 capture overflow（10、13 次）；USB incomplete 事件仍有计数，尚未将这些边界问题视为已解决。稳定传输期间的零错误不代表所有启停时序均无异常。

ES9821Q（0x20 / 0x24）和 NAU（0x1A）均应答，I²C 无错误，TX/RX DMA 持续运行。ADC 与 DAC 就绪状态已分离：耳放初始化失败不再关闭已就绪的 ADC/DMA。耳放 1.8 V 电源的先前实测异常没有在本次用仪表复测；它不是此次 DATA/LRCK 短路的替代解释。

已移除临时关闭 ADC DATA 输出的隔离测试，仅保留只读启动 GPIO 快照。历史隔离证据保存在 `build/logic-isolation-summary.json`、`build/logic-data-tristate.bin`；旧诊断二进制 `build/irig-pro-isolation-diagnostic.bin` 不是当前板上版本。

## 依赖与构建

USB 底层直接编译雅特力官方 `usb_core.c`、`usbd_core.c`、`usbd_int.c`、`usbd_sdr.c` 及外设驱动。`usb_audio` 基于同一 BSP 的官方 Audio 类，调整设备名称、总线供电、固定增益、HS 反馈大小、控制请求检查和诊断接口。上游版权头保留。

- 官方 BSP 仓库为 `https://github.com/ArteryTek/AT32F402_405_Firmware_Library`。
- 当前固定提交为 `b7892df432e2fded996626a4c9363a7ffba62171`。
- 编译器为 Arm 官方 GNU Toolchain 14.2.Rel1，macOS arm64 版。雅特力官方 IDE 支持 GNU ARM 工具链。
- 编译器目录位于 `toolchain/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi`。

先初始化官方 BSP 子模块，然后在项目根目录构建：

```sh
git submodule update --init --recursive
```


```sh
make -C firmware
```

也可传入其他主机上的工具链前缀

```sh
make -C firmware TOOLCHAIN=/absolute/path/bin/arm-none-eabi-
```

产物为 `build/irig-pro.elf`、`build/irig-pro.bin` 和链接映射文件。编译沿用官方启动代码与 AT32F405xC 链接脚本，另用 `retained.ld` 在 `.bss` 外保留一次性启动标记。当前上游代码和链接脚本仍产生部分编译警告。

## 软件进入 ISP / DFU 与烧录

以下命令均在项目根目录执行。首次安装本功能仍需按住 SW4 插入 USB，进入 ROM ISP 后烧录一次。此后应用固件正常运行、USB 可通信时，无需按键或拔插即可进入下载模式：

```sh
firmware/.venv/bin/python firmware/tools/status.py --iap
```

`--dfu` 是同一命令的别名。这里的“IAP”实际使用芯片内置的 **ROM ISP / USB DFU**，没有安装额外的 Flash bootloader。命令先停止音频、关闭模拟供电与 D2，再软件复位并跳转 ROM；脚本等待最多 10 秒，只有检测到 `2e3c:df11` 才报告成功。

USB 进入 ROM 后会从声卡列表消失，D2 熄灭。松开 SW4，使用下面的命令烧录并返回应用：

```sh
make -C firmware
firmware/.venv/bin/python firmware/tools/status.py --iap
dfu-util -l -d 2e3c:df11
dfu-util -d 2e3c:df11 -a 0 -s 0x08000000:leave -D firmware/build/irig-pro.bin
```

仅操作 `alt 0` 的应用 Flash，不操作 `alt 1` 选项字节。`:leave` 时设备断开可能使 dfu-util 返回状态查询错误；须确认 `iRig-Pro HS Audio` 重新枚举且下述状态命令成功，不能仅凭退出码判断。首次原 Flash 完整备份位于 `firmware/build/preflash-backup.bin`。

需要逐字节校验时，先不加 `:leave` 写入，再按固件长度回读到一个不存在的文件：

```sh
dfu-util -d 2e3c:df11 -a 0 -s 0x08000000 -D firmware/build/irig-pro.bin
# readback.bin 必须不存在；已存在时换一个文件名。
dfu-util -d 2e3c:df11 -a 0 -s "0x08000000:$(wc -c < firmware/build/irig-pro.bin | tr -d ' ')" -U firmware/build/readback.bin
cmp firmware/build/irig-pro.bin firmware/build/readback.bin
```

比较成功后松开 SW4，拔插 USB 即可启动应用；也可使用上面的 `:leave` 烧录命令。启动标记只消费一次，普通复位或断电后正常从 Flash 启动。若应用损坏、卡死或 USB 无法通信，仍需按住 SW4 复位或重新上电进入 ROM ISP。

依赖为 `dfu-util`、`libusb` 和 Python `pyusb`。本机环境已安装；新 macOS 环境可运行：

```sh
brew install dfu-util libusb
python3 -m venv firmware/.venv
firmware/.venv/bin/python -m pip install pyusb
```

## 状态与普通重启

```sh
firmware/.venv/bin/python firmware/tools/status.py
firmware/.venv/bin/python firmware/tools/status.py --reset
```

`--reset` 是普通复位，松开 SW4 时回到应用；`--iap` 才是不依赖 SW4 的 ROM 下载命令。D2（PA5）在应用时钟和 GPIO 初始化后常亮，表示已执行到 GPIO 初始化，不表示音频或电源一定正常。状态中的 `startup_led_pa5`、`audio_power_enable_pb0`、`headphone_1v8_enable_pb2` 是 GPIO 电平，不能代替实际电压测量。

USB 厂商控制请求均使用接口 0：读取诊断 `bmRequestType=0xC1, bRequest=0x40, wLength=64`；普通复位 `0x41/0x41`；进入 ROM `0x41/0x42`。两种复位请求的 `wValue/wIndex/wLength` 均为 0。

实现依据雅特力 [AN0008 Jump To Boot Memory](https://www.arterychip.com/download/APNOTE/AN0008_Jump_To_Boot_Memory_EN_V2.0.0.pdf) 的先复位再跳转思路；AT32F405 ROM 入口为 `0x1FFFA400`。保留标记需同时满足魔数、反码和软件复位来源，进入 ROM 前即清除。

## 录音与链路诊断

硬件只接一路乐器输入：CH1 → USB 左声道；CH2 接 VCM。DAW 中使用单声道 **Input 1**，不要用两个声道的非零计数相等作为成功条件。USB 输出仍为双声道。空线不保证产生足够的噪声，最终验收需已知音频信号。

主机检查脚本依赖 `numpy`、`sounddevice` 和 `pyusb`。macOS 需在“系统设置 → 隐私与安全性 → 麦克风”允许运行脚本的应用录音；本机是 Codex / ChatGPT。权限被拒时，主机可能得到全零，即使板端有数据。

```sh
firmware/.venv/bin/python -m pip install numpy sounddevice pyusb
firmware/.venv/bin/python firmware/tools/audio_check.py --status
firmware/.venv/bin/python firmware/tools/audio_check.py --seconds 10 --output firmware/build/input-check
firmware/.venv/bin/python firmware/tools/audio_check.py --seconds 10 --duplex --output firmware/build/duplex-check
firmware/.venv/bin/python firmware/tools/audio_check.py --trace --output firmware/build/startup-trace
```

录音检查保存 WAV 和 JSON（峰值、RMS、非零计数、USB/DMA 前后计数及错误增量）；`--duplex` 同时发送静音播放。`--trace` 读取上次启动时的 GPIOB 快照并保存 BIN/JSON，并非实时逻辑分析仪；PB6/7/8 分别为 WS/BCLK/DATA，采样窗口约 114 µs。

扩展诊断为 `0xC1/0x43`，`wValue=wIndex=0`，最长 256 字节，64 个小端 uint32；脚本给出各字段名称。包含 ADC/DAC 独立就绪、原始 RX、USB 队列、反馈完成计数、缓存的 ADC 寄存器、端点状态及峰值。寄存器默认只在启动后或手动请求时由主循环分次读取，不能把缓存的多字节峰值当作实时或同时刻的精密测量。`0xC1/0x44` 读取只读 GPIO 快照，`wValue` 是 4 字节对齐的字节偏移、`wIndex=0`，总长 8192 字节。

## 板级实现

- `src/bootloader.c` 处理一次性重启标记和 ROM 跳转；`retained.ld` 保留标记内存。
- `src/main.c` 配置 216 MHz 系统时钟、官方 OTG HS Device 驱动与主循环。
- `src/board.c` 配置音频供电、PA0/PB3 开漏软件 I²C、ES9821Q 与 NAU88L25B。
- `src/audio_stream.c` 配置 PA1 TX、PB8 RX、PB6 LRCK、PB7 BCLK，以及 DMA 环形缓冲和显式反馈。
- `tools/status.py` 读取 codec 初始化结果、I²C 扫描结果、DMA/USB 包计数及缓冲错误计数。
- `tools/audio_check.py` 保存录音、扩展状态与只读 GPIO 启动采样，供后续验证。

当前软件 I²C 使用 GPIO 开漏输出，后续若切换硬件 I²C2，PA0/PB3 使用 MUX4。寄存器配置依据仓库 `datasheets/ES9821Q.pdf` 与 `datasheets/NAU88L25B.pdf`。后续录放验证需要确认 I²C 应答、48 kHz LRCK、3.072 MHz BCLK、DMA 持续运行和实际模拟输入输出。
