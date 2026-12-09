# 2.09 HID 音量按键验证（2026-12-09）

用户要求板上 ± 键通知电脑，由电脑更新系统音量，再通过 UAC 1.0 下发耳放增益。2.09 在 2.08 基础上增加 HID Consumer Control，保留统一只读诊断、DAC 开关及 ADC 不可关闭的约束。未改 NAU 初始化、音频时钟或官方 USB 驱动子模块。

## 构建与烧录

- Arm 官方 GNU Toolchain 14.2.Rel1，`make -B -C firmware` 成功。
- 镜像 23,996 字节，USB bcdDevice `0x0209`；ROM DFU 烧录并完整回读一致。
- 镜像/回读 SHA-256：`f43dc63b2e0d245fb0181292fb06f51aa754f47f09ae21f7ba310673e5707607`。
- 固件运行内存 BSS 22,080 字节；新增 HID IN `0x84`，复用已分配的官方端点 FIFO。

## 协议与回归

- macOS 枚举出原 UAC1 音频接口 0/1/2 和 HID 接口 3，CoreAudio 声卡仍为 `iRig-Pro HS Audio`。IORegistry 的 `AppleUserUSBHostHIDDevice` 确认 PrimaryUsagePage=12、PrimaryUsage=1，报告描述符与板上定义相同。
- `tests/hid_volume_check.py` 通过：HID/Report 描述符、短读、GET_REPORT、GET/SET_IDLE、GET/SET_INTERFACE 0；输出报告、错误报告 ID/类型/长度、Boot GET_PROTOCOL 等被拒绝。不存在的 alternate setting 1 在 Darwin 返回 EIO，不能把这一项宣称为已观测到设备 STALL；随后接口仍为 alt 0。
- `tests/usb_controls_check.py` 在 2.09 再次通过：UAC 音量/静音及实际增益回读、只读诊断、DAC 两次开关、全零双向流持续运行，稳定窗口四种缓冲错误增量为 0。
- `tests/volume_keys_test.c` 通过：20 ms 消抖、按下/松开、保持按下、触点抖动、双键互斥、启动按住后须松开、毫秒计数回绕。
- Python 语法检查和 `git diff --check` 通过。尚未在 Windows/Linux 或物理 FS 总线上实测，也未实测系统睡眠/恢复；固件已实现相应 HID 清理/重新开启及先释放再响应的逻辑。

## 实物按键验收

用户明确回复：**“短按、长按都能调节”**。

USB 状态记录同时观察到：

- ＋短按使主机目标和芯片应用音量依次 −23 → −20 → −17 → −14 dB；−短按使它们回到 −23 dB。
- ＋长按期间 HID 按下计数保持 4，主机自行重复下发音量直至 −2 dB；−长按时对应计数也只增加一次，主机连续调至 −38 dB。证明重复发生在主机，固件没有自行叠加本地步进。
- 两个按键最终释放，GPIO 原始值回到 3；共记录 +/− 各 4 次按下。目标和实际应用增益一致，最终保留用户按键调到的 −38 dB、未静音，ADC/DAC 就绪且故障为 0。

按键监视器保存了上述变化；后续并行进行非法 HID 请求检查时，监视器曾因一次 PyUSB “Other error”退出，未当成完整 120 秒稳定性测试。HID 协议检查独立重跑通过，之后连续 100 次独立诊断读取也通过，未重刷或重启板子。

本机原始记录：`build/usb-controls-0209.json`、`build/hid-209-protocol.json`、`build/hid-209-button-events.json`、`build/hid-209-final.json`。构建目录不入 Git。
