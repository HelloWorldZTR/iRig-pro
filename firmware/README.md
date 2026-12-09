# iRig-Pro USB HS 固件

目标板为根目录 README 中的 AT32F405KCU7-4 / Rev E SW4 版本。

当前实现固定 48 kHz、USB 16-bit 双声道录放，I²SF5 使用 24-bit / 32-bit 时隙。录音左声道对应乐器输入，右声道对应硬件接 VCM 的第二 ADC 通道。音量/静音由主机通过 UAC 1.0 控制，板上 ± 键通过 HID 通知主机调节音量，MON 尚未实现。D2（PA5，原 MON 灯）现用作启动指示，MCU 完成时钟和 GPIO 初始化后立即常亮，独立于 codec 初始化结果。耳机总增益默认 −12 dB，可调范围 −60～0 dB。

## 当前版本：2.09，HID 按键与主机统一音量

2.07 的已验收修复先独立提交为 `66f7691`。2.08 保留已验证的耳放初始化与时钟，增加统一只读 USB 查询和独立 DAC 开关。**ADC 不允许关闭**：ES9821Q 是共享 I²S 时钟主机，PA7 始终开启；关闭 DAC 不影响 ADC 录音、USB 枚举或 I²S 时钟。

音量仍使用标准 UAC 1.0 Feature Unit（ID 5、AudioControl 接口 0、主声道 0）：Volume 支持 `SET_CUR / GET_CUR / GET_MIN / GET_MAX / GET_RES`，范围 −60～0 dB、步长 1 dB；Mute 支持 `SET_CUR / GET_CUR`。音量下发无需专用驱动。2.09 另外增加标准 HID Consumer Control，SW1/SW2 向主机发送音量减/加，固件不会绕过主机直接修改增益。请求的目标值与芯片已应用值分别报告；DAC 关闭期间仍接收主机音量，重新开启时重新应用。故障切断耳放电源，不擅自修改主机的音量/静音目标。依据 [USB Audio 1.0 §5.2.2.4](https://www.usb.org/sites/default/files/audio10.pdf)。

### 板上 ± 键调节电脑音量

系统输出设备选择 **iRig-Pro HS Audio**，即可用板上 SW1（PA2）降低音量、SW2（PA3）提高音量。路径为：按键 → HID 音量键 → 系统音量 → UAC `SET_CUR` → 耳放增益，电脑滑块与实际音量使用同一份主机状态。

- 这与键盘媒体音量键相同，作用于**系统当前输出设备**，不能指定某一个非默认声卡或 DAW 独立推子。不同系统的步长和长按重复策略由系统决定，不固定为每按一次 1 dB。
- 固件每 1 ms 检查 GPIO，20 ms 消抖；按下/松开分别上报。长按保持 HID 状态，由主机重复调节，固件不额外重复加减。两键同时按下停止上报，需全部松开后恢复；上电/USB 恢复时若键被按住，也须先松开。
- USB 保留原 UAC 1.0 三个接口，增加接口 3 的 HID Consumer Control，IN 端点 `0x84`、1 字节报告；bit0=Volume Increment（Usage `0xE9`），bit1=Volume Decrement（`0xEA`），0=释放。无输出报告、Boot 协议或任意键盘输入功能。FS/HS 都按 1 ms 中断轮询。
- 调试 JSON 中 `control.hid_volume_keys` 表示支持；`playback.hid_volume_down_presses / hid_volume_up_presses` 是上报的按下次数（长按计一次），`volume_db / applied_volume_db` 可检查主机下发和实际应用。`key_inputs_pa2_pa3` 仍是按下为低的 GPIO 原始位。

HID 分派和端点生命周期参考雅特力官方 `middlewares/usbd_class/audio_hid`，传输继续使用未修改的官方 USB 驱动；报告语义依据 [USB HID Usage Tables（Consumer 页）](https://www.usb.org/sites/default/files/hut1_3_0.pdf)。macOS 已识别 Consumer Control，用户已确认短按、长按都会更新电脑音量，回读也确认主机目标和耳放应用增益跟随变化。其他操作系统未在本轮实机验证。

2.09 已用官方工具链编译、刷写并回读校验（23,996 字节）。HID 控制请求、按键消抖单测及原有录放回归通过，实物按键已由用户验收。见 [2.09 验证记录](validation/hid-volume-2026-12-09.md)。

```sh
# HID 描述符和控制请求检查，不会模拟按键
firmware/.venv/bin/python firmware/tests/hid_volume_check.py
# 纯 C 按键消抖测试，无需连接板子
cc -std=c11 -Wall -Wextra -Werror -Ifirmware/include firmware/src/volume_keys.c firmware/tests/volume_keys_test.c -o /tmp/irig-keys-test
/tmp/irig-keys-test
```

### 统一调试命令

在项目根目录执行，默认只读，不占用/解绑 CoreAudio 接口：

```sh
# 一次读取所有状态（GPIO、ADC、耳放、USB/DMA、队列、音量和错误）
firmware/.venv/bin/python firmware/tools/debug.py
# status.py 在 2.08 上也使用同一份统一状态，旧版仍可读取基础状态
firmware/.venv/bin/python firmware/tools/status.py
# 原始协议字和启动时 GPIO 采样（非实时逻辑分析仪）
firmware/.venv/bin/python firmware/tools/debug.py --raw
firmware/.venv/bin/python firmware/tools/debug.py --trace firmware/build/startup-gpio.bin
# 显式关闭/开启 DAC，命令等待完成后打印状态；ADC 始终保持开启
firmware/.venv/bin/python firmware/tools/debug.py --dac off
firmware/.venv/bin/python firmware/tools/debug.py --dac on
```

读取状态不会触发寄存器写入、刷新请求、计数清零或电源切换。主循环独立每秒采集一轮寄存器：ADC 每 10 ms 读一个、约 320 ms 完成一轮；耳放每秒采集一份，发布时保留整份快照。USB/DMA 计数为读取时的值，寄存器为缓存，不是同一时刻的模拟测量；有效位为 0 时 JSON 显示 `null`。ADC 缓存是滚动更新，`last_sweep_age_ms` 指上次完整扫描结束；耳放 `sample_age_ms` 指整份采集完成。ADC 峰值跨寄存器，不可视为精密瞬时测量。

关闭 DAC 会先静音再拉低 PB2（耳放 1.8 V），USB 播放包仍按正常时序消费，避免缓冲溢出和重新开启时播放积压音频。开启约需 0.7 秒，复用 2.07 初始化并检查时钟/OSR/电荷泵，再恢复主机增益。故障时保持 PB2 关闭，不自动重启；排除故障后可显式 `--dac on` 重试。`dac_requested` 是请求值，`dac_ready` 才是初始化成功值；GPIO 使能状态不是电压测量。

### USB 调试协议 v1

保留原有 `0x40～0x48` 请求以兼容旧工具；新工具统一使用以下接口 0 的厂商控制请求，没有任意寄存器写入接口：

| 操作 | bmRequestType / bRequest | wValue | wIndex / wLength |
|---|---|---|---|
| GET_DEBUG，只读状态 | `0xC1 / 0x49` | `0` | `0 / 608`；允许短读，超长截到 608 |
| GET_DEBUG，启动 GPIO trace | `0xC1 / 0x49` | `608 + offset`，offset 按 4 字节对齐 | `0 / 所需长度`，最多到 trace 尾部 |
| SET_DAC，独立写命令 | `0x41 / 0x4A` | `0` 关，`1` 开 | `0 / 0` |

GET_DEBUG 的 `wLength` 必须大于 0；状态区只接受 `wValue=0`，trace 区共 8192 字节。错误方向、接口、偏移、长度或开关值返回 STALL。SET_DAC 在忙时返回 STALL，不能覆盖正在执行的命令；不提供 ADC 开关。

状态块为 152 个小端 uint32（608 字节）。USB SETUP 时复制，跨 EP0 数据包保持不变。内容如下，完整字段名和解析见 `tools/debug.py`：

| word 索引 | 内容 |
|---|---|
| 0～5 | magic=`0x47445249`（字节 `IRDG`）、协议版本 1、长度 608、固件 BCD、采样 DWT 周期数、CPU Hz |
| 6～8 | DAC 请求开启、ADC 就绪、DAC 就绪 |
| 9～11 | 请求序号、完成序号、结果：0 完成/空闲、1 忙、2 初始化失败 |
| 12～15 | ADC 上轮完成周期、耳放快照周期、能力位（bit0 主机统一增益、bit1 禁止关闭 ADC、bit2 HID 音量键）、trace 字节数 |
| 16～31 | 原基础诊断 16 words（含 GPIO、USB/DMA、错误计数） |
| 32～95 | 原音频诊断 64 words（含 ADC 32 寄存器、有效位、队列、USB 端点和采样峰值） |
| 96～119 | 原播放诊断 24 words；word 97/99 是有符号 Q8 目标/已应用音量，98/100 是目标/已应用静音，105/106 是 HID −/＋按下计数，119 是耳放故障 |
| 120～151 | 耳放 schema 2 的完整快照，含 24 寄存器及有效位；寄存器顺序见 `HP_REGS` |

序号、计数和 DWT 都按 uint32 回绕，时间差用无符号模减；DWT 在 216 MHz 下约每 19.88 秒回绕，age 适用于正常持续刷新的缓存。故障与关闭时不要把历史已应用音量或寄存器缓存当成当前有声输出。上电恢复 DAC 默认开启，开关状态不写 Flash。

硬件回归命令（会临时静音、切换 DAC、改变音量，并恢复初始控制值；只播放全零数据）：

```sh
firmware/.venv/bin/python firmware/tests/usb_controls_check.py
```

2.08 已构建、烧录并完整回读校验（22,876 字节），UAC 请求、macOS CoreAudio 音量、只读诊断、DAC 两次开关与静音双向数据流回归通过；最终恢复 −23 dB、未静音。详见 [2.08 验证记录](validation/usb-controls-2026-12-09.md)。本轮未重新进行有声试听。

## 已验证基线：2.07，U8 补焊后的验证

用户找到 U8 接地虚焊，补焊后输出稳定 **1.799 V**；此前 U8 输入/输出/使能为 3.3/1.647/3.3 V，耳放曾在 MCU 不重启时整组回到复位默认值。此前寄存器对照实验是在异常供电下完成，不能据此把某个偏置位、时钟设置或去耦容量认定为唯一根因。

2.07 已用 Arm 官方工具链构建、烧录并逐字节回读校验，21,964 字节，SHA-256 `9cad4fff1d016b0d05aac252566dc57f552ab39b5ad21adeb53b3adcb8c1b81d`。雅特力官方 USB 库未改。耳放保留分阶段启动、固定 TRS 接地位、DAC 去耦、默认 AB 偏置、1.6 V DAC 参考和已验证的 48 kHz 时钟配置；关闭不用的 NAU 输入电路。来源和具体差异见 [官方参考适配](reference/nuvoton/README.md)。

新增每 50 ms 的运行状态检查：发现耳放失联、时钟/OSR 恢复默认或改变、泵关闭/保护关断时，立即清 DAC 就绪、使 DMA 送零并关闭 PB2 耳放 1.8 V，故障锁定至重启，独立 ADC 保留。`status.py` 的 `codec_stage=3` 为运行时耳放故障；`playback_control.py` 的 `headphone_fault` 为 1=I²C、2=时钟、3=OSR、4=泵关闭、5=泵紧急关断。时钟复位故障已在板上主动注入验证：PB2 拉低，故障保持，ADC 就绪及 RX/TX DMA 继续运行。注入代码不在交付源码或镜像中。

空载左右/双声道 −12～0 dBFS 扫描、四组同时录放、音量/静音及诊断控制请求、三次软件重启均通过。带耳机双声道 −12 dBFS、耳放 −24 dB 的录放也通过，稳定段四种缓冲错误增量为零，泵高档 `81=003C`。用户已确认**静音时的尖锐声消失，音乐正常、音量也够了**。最终读回 −23 dB、未静音，保留用户调节后的设置，所有寄存器可读、故障码为 0。详见 [补焊后验证记录](validation/post-u8-repair-2026-12-09.md)。

故障保护只依据数字状态，不能检测寄存器仍正常的模拟噪音，也不能代替正确供电和实际试听。录音验证覆盖 ADC/USB/DMA 通路，本轮未用已知幅度的吉他或外部模拟音源验收。

## 历史状态：2.06 实验未通过试听

以下为补焊前的历史调查记录；不代表上方 2.08 的当前状态。

2026-12-09：2.06 对照实验将故障定位到 Class-G 升档及输出级配置，但没有解决实际噪音。恢复正常 Class-AB 偏置后，空载左右/双声道直到 0 dBFS 的寄存器检查通过；用户接回耳机仍报告尖锐声，且数字及模拟静音、没有播放数据时仍响。恢复原驱动 trim、增加泵电压保持后，用户均反馈噪音未消失。最后尝试原 DAC 时钟延迟及泵快时钟时，用户指出“不戴耳机都能听到”，已立即停止试验。

关闭模拟供电后，用户确认噪音消失、声音来自耳机。曾停在 DFU 并回写 2.02（未运行）；随后用户再次拔掉耳机，继续做空载隔离。发现此前 `0C=3/0` 同时清除了默认的 JKR2/JKSLV 接地位，现改为启动 `000F`、完成 `000C`，只释放左右输出下拉。但该修正还未通过试听；配合正常 AB 偏置的空载测试在双声道 0 dBFS 时仍失联，不能把接地位认定为已证实根因。

之后读回发现：MCU 持续运行，耳放整组寄存器自行回到复位值（`03=0050,2C=0001,50=0,7F=0,80=0B00,81=0013`），但原固件仍保留 `dac_ready=true`。用户实测耳放 1.8 V/C40/C41 为 **1.65/0.2/0.008 V**；进一步直接测 U8 的 IN1/OUT5/EN3 为 **3.3/1.647/3.3 V**。该读数已处于耳放复位后的状态，不是正常开泵电压；U8 输出本身偏低，尚需区分接地/焊接、稳压器和下游负载。

**当前已执行模拟供电关闭，Flash 回写并校验 2.02、未启动应用，用户进行断电阻值检查。** 当前源码仍为未通过音质验收的 2.06，不可发布；已增加运行时失联/复位保护并通过编译和主机测试，但尚未刷入验证。源码每 50 ms 检查 NAU 时钟、OSR、泵状态，异常时清 DAC 就绪标志、关闭 PB2 耳放供电并锁定，保持独立 ADC；不自动重试。`codec_stage=3` 表示运行时故障，`playback_control.py` 的 `headphone_fault` 为 1=I²C、2=时钟、3=OSR、4=泵关闭、5=泵紧急关断。该检查不能检测“寄存器正常但模拟输出有噪音”的故障，也不能代替电源修复。

上一份实际运行的静音诊断镜像为 21,692 字节；此前失败镜像保存在 `build/playback-isolation/rejected-206.bin`。详细证据见 [2.06 调查记录](validation/playback-isolation-2026-12-09.md)。

## 历史版本：新唐官方初始化移植 2.05

以下为 2.05 阶段记录；当前状态以本页上方为准。

耳放初始化已移植到 `src/nau88l25.c`，源自 OpenNuvoton 的 `NAU88L25::power()`，固定提交 `adf36866b78e94704a1a215fedd8f71420b78821`。未修改的官方源文件、Apache-2.0 许可证及全部适配差异见 [reference/nuvoton](reference/nuvoton/README.md)。雅特力官方 USB 库及 ES9821Q 录音配置保持使用原实现。

保留官方耳放模拟参数：`50=2007, 68=C300, 6A=0083, 73=332C, 76=3140, 80=0820`。按外部 MCLK、24-bit I²S 从机、独立 ADC、固定 TRS 接口调整相关字段，保留官方 `31=1000` 基准位，静音时仅增加 soft-mute 位，避免音量控制覆盖它。没有混入 Linux 的另一套偏置和 JAMNODCLOW 策略。

**当前源码 2.05 为未通过有声验收的实验版，板上已回退到 2.02；不要把默认构建产物作为已验收固件烧录。** 最新分阶段慢启动版本为 21,708 字节，烧录回读一致。先建立 VREF 并等待 10 ms 后开全局偏置；保持耳机输出级关闭，参考和时钟稳定 300 ms 后开泵，等待 100 ms 后开启积分器及中间驱动，再等 100 ms 开主输出，最后等 100 ms 释放下拉，保持静音直到主循环应用音量。最终模拟参数沿用参考值，增加的等待值为实验设置，不是厂家指定值。

慢启动后 24 个寄存器均可读、`81=0018`（泵开启、无紧急关断），连续三次软件重启通过；五秒全零录放的稳定段四种缓冲错误增量均为零。但随后左声道 997 Hz、−12 dBFS、耳放 −12 dB 测试音使耳放再次全部读失败，用户同时反馈“这次又出现了尖锐噪音”。已停止测试并回退。慢启动仅改善启动，不是播放修复；未继续右声道、双声道或音量回归。

此前完整参考模拟配置版本 21,644 字节在写入 `80=0820` 后，下一条 `01` 写入失败，随后全部读失败，ADC 仍应答。用户在该失败现场测得耳放供电 **1.738 V、C40 −0.001 V、C41 +0.001 V**，两路泵输出均接近零。该电压不是最新慢启动版有声失败时的测量。

仅将 `80=0820` 改为 `0800`（关闭泵、其余完整配置不变）时，全部 24 个寄存器均可读，初始化返回成功，`81=0013` 明确显示泵未开启。这只证明失联与开泵有关，不代表该诊断配置可以正常播放。此前只提前开启数字时钟并等待 10 ms、去掉输出下拉及模拟静音、普通 SDA 驱动、强制泵时钟及恢复完整 ADC/PGA 参考配置都未解决启动失联。当前源码只保留上述分阶段慢启动及完整参考模拟参数，其他临时试验已撤回。

尚不能从稳态万用表电压区分瞬间供电跌落、电荷泵外围连接、芯片状态或剩余配置问题，未判定硬件损坏，也未通过音量/音质验收。下一步需要观察开泵时芯片电源波形，并核查电荷泵外围连接。调查记录见 [2.05 验证记录](validation/nuvoton-startup-2026-12-09.md)。

`tools/headphone_check.py --refresh` 使用新版诊断快照（schema 2，128 字节）：头部 8 个 uint32 为版本、序号、有效位、累计读错、DAC 初始化结果、codec 阶段、寄存器数量、最后 I²C 写错地址/寄存器；随后 24 个寄存器依次为 `01,02,03,0C,1C,1D,1E,2C,31,32,33,34,50,58,66,68,6A,72,73,74,76,7F,80,81`。仅启动或手动刷新时主循环读取，USB 中断只返回缓存副本；`dac_initialized` 不代表模拟质量已经合格。

验证：Arm GNU Toolchain 构建、Flash 逐字节回读、Python 语法检查、`git diff --check` 均通过；主机测试对初始化的全部 32 次写入逐个注入 NACK，确认失败后立即退出、不继续写后续电源配置。实际音量/音质和有声录放回归失败，原始数据在 `build/nuvoton-port/`。可运行：

```sh
cc -std=c11 -Wall -Wextra -Werror -Ifirmware/include firmware/src/nau88l25.c firmware/tests/nau88l25_init_test.c -o firmware/build/init-test
firmware/build/init-test
firmware/.venv/bin/python firmware/tools/headphone_check.py --refresh
```

## 上一轮回退记录：2.02

**2.04 未通过用户试听验收，已回退，不能视为修复完成。** 用户反馈启动后无声，现场读回为 `codec_stage=1`、`dac_initialized=false`，I²C 最后失败位置 `0x1A:0x0033`，18 个耳放寄存器全部读失败。软件重启后初始化恢复，但用户反馈持续尖锐声。初始化成功和电荷泵状态正常都不能证明实际音质正常。

已重新刷入之前用户确认音乐正常的 2.02，并逐字节校验 21,212 字节，USB 版本读回 `0x0202`，ADC/DAC 初始化及增益寄存器正常。回退镜像 SHA-256：`d0d1650173920ef56b045b70baaffe4be33fa2e873c73bb04bb5e0e58b471b30`。回退后用户反馈“声音仍偏小”；此时目标和应用增益均为 0 dB、未静音，模拟衰减为 0，数字增益为单位增益。原先最大音量偏小的问题仍未解决；用户没有单独确认尖锐声是否消失。

当时默认源码恢复到 2.02，并重新构建。回退镜像为 `build/headphone-repair/before.bin`，校验为 `build/no-sound-check/rollback-readback.bin`。2.04 的代码、二进制、补丁和旧 `headphone_check.py` 已归档到本机 `build/no-sound-check/rejected-2.04/`，不参与默认构建。下文 2.04 数据保留为调查记录，不代表已通过实际播放验收；当前 2.05 及 schema 2 以本页顶部为准。

## 已回退的调查版本：耳放 Class-G 配置（2.04，2026-12-09）

已使用 Arm 官方 GNU Toolchain 14.2.Rel1 编译，并通过软件进入 ROM DFU 烧录及逐字节回读。二进制 **21,864 字节**，`bcdDevice=2.04`。USB 继续使用雅特力官方库。SHA-256：`d9f65bb5109e7654a106b4714edebc9a01e1c7bef6451e273c8dbb8e69a73833`。

**确认修复了一处启动配置遗漏：原代码没有配置 NAU 的 `CLASSG_CTRL(0x50)`。** 同一块板上，旧值 `0x0000` 时，电荷泵状态 `0x81=0x0003`，实际开启标志为 0，尽管 `0x80` 的使能命令已经写入。现在按[新唐 NAU88L25 官方示例](https://github.com/OpenNuvoton/NuMaker-mbed-Audio/blob/master/NAU88L25.cpp)配置 `0x50=0x2007`，启用 Class-G、左右 DAC 比较器及 64 ms 回落时间。最终配置保留原来的时钟、0 dB 数字增益上限、电流限制及 `0x80=0x00A0`。

修复后静音状态读到 `0x0018`，电荷泵已开启；左右单独和双声道播放 997 Hz / −12 dBFS 测试音（耳放 −12 dB）均读到 `0x003C`：已开启、进入高电压模式、VPOS 正常且无紧急关断。四组同时录放的稳定段 USB/DMA 运行正常，缓冲错误增量为零；−60～0 dB 的代表音量点、静音、三次软件重启均通过检查。详见[耳放验证记录](validation/headphone-2026-12-09.md)。

启动现在先保持数字和模拟输出静音，待电荷泵启动后读回芯片 ID、配置及状态，检查通过才设置 `dac_ready` 并交给音量控制解除静音。失败时保留输出静音，ADC 录音仍可独立工作。正常运行不会持续轮询耳放。

**待用户验收：** 同一副耳机试听实际响度、失真和底噪；必要时复测 C40/C41 非接地端对 GND 的直流电压。Class-G 会随信号切换电源档位，不能要求静音时始终有 ±1.8 V；有声时 C40 应为正、C41 应为负，数值受实际 VDDA 影响。用户之前报告的 1.655 V 供电没有经过本次仪表复测。数字状态正常不等于已测得模拟电压、输出功率或音质；此次没有宣称已经完成这些验收。

## 调查版耳放状态检查（已撤回，当前 2.02 不支持）

以下命令在项目根目录执行：

```sh
# 读取缓存，不触发 I²C
firmware/.venv/bin/python firmware/tools/headphone_check.py
# 请求主循环刷新一轮，等待新快照后输出
firmware/.venv/bin/python firmware/tools/headphone_check.py --refresh
# 试听从较低音量开始，再逐步调高；主机可能恢复自己的音量设置
firmware/.venv/bin/python firmware/tools/playback_control.py --volume-db -12 --mute off
```

`all_reads_valid=true` 表示本轮 18 个寄存器读取成功；`generation` 是本次开机内的快照序号。`startup_fault=0` 且 `dac_initialized=true` 表示启动检查通过；`pump_status.enabled=true` 才是电荷泵状态的开启标志。静音/低电压模式下 `vpos_ok=false` 不单独判为故障。有声进入高电压模式后应检查 `mode1`、`vpos_ok`，并确认 `emergency_shutdown=false`。脚本读回失败、启动检查失败、电荷泵未开启或紧急关断时返回非零退出码。运行中快照发现故障仅报告，不自动清除保护或重启耳放。

启动故障码：0=通过；1=启动读回失败；2=配置不匹配；3=电荷泵未开启；4=紧急关断；5=初始化未完成（包括前面的 I²C 写入失败，具体地址见 `status.py`）。`dac_initialized` 是启动检查结果，并非持续更新的模拟健康判定。上电后首次快照自动读取，此后仅手动刷新；所有 I²C 操作都在主循环，USB 中断只返回固定快照。

诊断协议：`0xC1/0x47`、`wValue=wIndex=0`，最多 128 字节；`0x41/0x48`、`wValue=wIndex=wLength=0` 请求一次刷新。快照为 32 个小端 uint32：0=格式版本 1，1=序号，2=有效位掩码，3=累计读取错误，4=DAC 初始化结果，5=codec 阶段，6=寄存器数量 18，7=启动故障码；8～25 依次为 `01,03,0C,1C,2C,31,32,33,34,50,58,66,68,73,76,7F,80,81`；26=启动时 `0x81`，27=启动时 `0x58`，28～31 保留。寄存器逐个采样，整份快照统一发布，USB 传输期间使用副本，避免跨包混入下一轮结果。

## 此前版本：时钟修复与音量控制（2.02，2026-12-09）

固件设备版本 `bcdDevice=2.02`，二进制 **21,212 字节**，已通过 Arm GNU Toolchain 编译、ROM DFU 烧录和逐字节回读校验。USB 仍使用雅特力官方库。用户已确认电脑系统音量/静音与板上 ± 键均能调节实际声音；修正 DAC 时钟后，同一段音乐的固定吱声消失，音乐正常。

原配置将外部 24.576 MHz 直接作为 NAU 内部 MCLK，只对 DAC 分频并选择 OSR 256。现按 NAU88L25B 手册第 9 章设置内部 MCLK 为 256fs：`CLK_DIVIDER(0x03)=0x0012`，外部 24.576 MHz → 内部 MCLK 12.288 MHz → DAC 时钟 6.144 MHz；`DAC_CTRL1(0x2C)=0x0002` 选择 OSR 128，得到 48 kHz。两个寄存器已读回确认。时钟在使能 DAC 前配置，避免运行中切换引起杂音。

定位过程保留了区分证据：关闭持续 I²C 寄存器轮询后，用户反馈吱声基本没变；60 秒全零播放期间用户反馈无吱声，MCU TX 非零帧计数增量为 0，稳定段 USB/DMA 正常、缓冲错误无新增；随后修正时钟，用户确认有声音乐正常。这也说明只测 DMA、USB 包计数或静音传输不能代替有声验收。最终真实音乐播放取样三秒，USB 录放各完成 3006 包，四种缓冲错误增量均为零。

本机完整记录在 `build/playback-final-validation.json`、`build/volume-control-check.json`、`build/coreaudio-volume-properties.json`、`build/noise-silence-retest.json`。构建产物和原始测试文件不入 Git；提交中的摘要见 [验证记录](validation/playback-2026-12-09.md)。

## 音量与静音用法

- 系统选择 `iRig-Pro HS Audio` 后，可用系统输出音量与静音。USB UAC1 声明播放主声道的 Volume/Mute Feature Unit，音量用有符号 1/256 dB 单位，范围 −60～0 dB，步长 1 dB；录音增益仍固定。
- 2.09 的 SW1 / PA2 与 SW2 / PA3 分别通过 HID 请求主机降低/提高音量；主机再通过 UAC 下发实际增益，按键不直接写增益。系统应选择本声卡为当前输出设备。
- 上电固件默认 −12 dB，主机可能恢复自己的音量设置。前 54 dB 使用耳放模拟衰减，剩余 6 dB 使用 DAC 数字衰减；静音同时控制 DAC soft mute 与耳机输出 mute。所有 I²C 写入及回读在主循环处理，不在 USB/DMA 中断执行。
- 2.08 的寄存器快照由主循环定期更新，读取命令本身没有刷新副作用。暂停播放并不等于静音数据仍在传输，本机播放器暂停时会关闭音频端点。

```sh
# 兼容工具：读取目标增益、应用增益与耳放回读，minus/plus_events 为 HID 按下次数
firmware/.venv/bin/python firmware/tools/playback_control.py
firmware/.venv/bin/python firmware/tools/playback_control.py --volume-db -24
firmware/.venv/bin/python firmware/tools/playback_control.py --mute on
firmware/.venv/bin/python firmware/tools/playback_control.py --mute off
# 旧调试请求仍兼容；2.08 默认每秒刷新，无需主动请求
# 追加一轮 ADC 诊断，同时停止旧版连续轮询模式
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

扩展诊断为 `0xC1/0x43`，`wValue=wIndex=0`，最长 256 字节，64 个小端 uint32；脚本给出各字段名称。包含 ADC/DAC 独立就绪、原始 RX、USB 队列、反馈完成计数、缓存的 ADC 寄存器、端点状态及峰值。2.08 寄存器由主循环每秒启动一轮分次读取，不能把缓存的多字节峰值当作实时或同时刻的精密测量。`0xC1/0x44` 读取只读 GPIO 快照，`wValue` 是 4 字节对齐的字节偏移、`wIndex=0`，总长 8192 字节。

## 板级实现

- `src/bootloader.c` 处理一次性重启标记和 ROM 跳转；`retained.ld` 保留标记内存。
- `src/main.c` 配置 216 MHz 系统时钟、官方 OTG HS Device 驱动与主循环。
- `src/board.c` 配置音频供电、PA0/PB3 开漏软件 I²C、ES9821Q 与 NAU88L25B。
- `src/audio_stream.c` 配置 PA1 TX、PB8 RX、PB6 LRCK、PB7 BCLK，以及 DMA 环形缓冲和显式反馈。
- `tools/status.py` 读取 codec 初始化结果、I²C 扫描结果、DMA/USB 包计数及缓冲错误计数。
- `tools/audio_check.py` 保存录音、扩展状态与只读 GPIO 启动采样，供后续验证。

当前软件 I²C 使用 GPIO 开漏输出，后续若切换硬件 I²C2，PA0/PB3 使用 MUX4。寄存器配置依据仓库 `datasheets/ES9821Q.pdf` 与 `datasheets/NAU88L25B.pdf`。后续录放验证需要确认 I²C 应答、48 kHz LRCK、3.072 MHz BCLK、DMA 持续运行和实际模拟输入输出。
