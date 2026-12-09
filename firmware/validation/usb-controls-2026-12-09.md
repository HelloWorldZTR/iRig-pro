# 2.08 统一诊断与主机音量验证（2026-12-09）

前置基线：2.07 已由用户确认音乐正常、音量足够，独立提交 `66f7691`。本次保留相同 NAU 初始化与时钟配置，使用 Arm GNU Toolchain 14.2.Rel1 构建；雅特力官方 USB 库子模块仍为 `b7892df432e2fded996626a4c9363a7ffba62171`（v2.1.7）。

最终镜像 22,876 字节，USB `bcdDevice=0x0208`，已通过软件进入 ROM DFU 烧录及完整回读比对。镜像与回读文件 SHA-256 均为 `6c44f675e7940ee9c94b3f2967a59eb3c9bf2d9bcc02d430498631cad8d8ad1b`。

## 已验证

- `nau88l25_init_test.c`：成功初始化、全部 32 次写入逐一 NACK 注入后退出、固定插座接地位、电荷泵电流限制和运行状态分类均通过。
- `tests/usb_controls_check.py` 在最终板上镜像通过：UAC Volume 的 GET_CUR/MIN/MAX/RES 与 SET_CUR、Mute 的 SET/GET；−60、−54、−24、−23、0 dB 的模拟/数字衰减读回一致。音量边界测试保持静音，不播放满幅音频。
- 错误 Feature Unit、非主声道、长度、静音值、厂商请求方向/接口/偏移/DAC 开关值返回 STALL，控制状态不变；新 SETUP 清除未完成的 UAC OUT 状态，OUT 完成时检查实际长度。
- GET_DEBUG 从 1 字节短读到超过 608 字节的请求、跨包快照、连续 50 次只读查询通过；命令序号、音量/静音目标和增益写入次数不随查询改变。新接口导出的 8192 字节启动 GPIO trace 与旧接口逐字节一致。
- DAC 关闭时 PB2 与 DAC ready 为 0，PA7、ADC ready 保持开启。USB 播放/录音包及 TX/RX DMA 同时增长；两次 DAC 重新开启均成功，关闭期间改变的主机增益及未改变的增益都正确重新应用。
- DAC 初始化在主循环异步完成，忙时第二个开关请求返回 STALL，不覆盖原请求。
- 全零双向音频流覆盖 DAC 开启、关闭、第一次重启、第二次重启。每个状态取稳定的 1.5 秒窗口，播放/录音溢出、欠载四项增量均为 0；CoreAudio 没有回调错误。录音有非零样本，不代表已知模拟输入幅度或音质验收。
- 用 macOS CoreAudio 输出音量属性实际设置 −24 dB，固件目标/应用音量及耳放 `0x32=0x0618` 一致；再通过 CoreAudio 恢复 −23 dB。SW1/SW2 调音量逻辑已移除，按键 GPIO 只读。
- Python 语法检查与 `git diff --check` 通过。构建只有原有未使用参数、newlib stub 和 RWX 段警告。

## 交付状态与范围

最终 ADC/DAC 均就绪、PB0/PB2/PA7 为高、ADC 32 个寄存器和耳放 24 个寄存器全部有效、故障码 0；音量恢复用户原来的 −23 dB、未静音。ADC 不提供关闭命令。DAC 故障不会自动重启，只接受显式开启或应用重启恢复。

本轮播放测试仅发送全零数据，未重新要求用户试听。上一版有声验收来自 2.07；本轮验证主机控制、数据通路连续性和寄存器行为，不把数字计数当作新的音质结论。

本机原始记录（构建目录不入 Git）：`build/usb-controls-208.json`、`build/usb-controls-final.json`、`build/usb-controls-startup.bin`、`build/flash-readback.bin`。
