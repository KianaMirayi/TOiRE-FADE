# TOiRE-FADE

[中文](#中文) | [English](#english)

[![Release](https://img.shields.io/github/v/release/KianaMirayi/TOiRE-FADE)](https://github.com/KianaMirayi/TOiRE-FADE/releases)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

| FP8 原生跨 Bank 跟随 / FP8 Live Follow | 工作室绿推子调节 / Active Fader |
| :---: | :---: |
| ![FP8 Live Mode](images/01-fp8-live.png) | ![Active Fader](images/02-active-fader.png) |
| **`FINE` 0.1 dB 精调模式 / Fine 0.1 dB** | **MCU 走带快退 + 循环 + Solo / Rewind & Loop** |
| ![Fine 0.1 dB Mode](images/03-fine-mode.png) | ![MCU Rewind & Loop](images/04-rewind-loop.png) |

---

<a id="中文"></a>
## 中文

**TOiRE-FADE** 是一款面向 **Resona Box**（Box App `com.livtra.toire-fade`）的双向 **Mackie Control Universal (MCU)** 与 **PreSonus FaderPort 8 (FP8)** 桌面 DAW 推子、走带与自动化控制器。

- **作者**：KianaMirayi
- **目标硬件**：Resona Box（`320×172` RGB565 屏幕、双按压编码器 `SELECTOR` / `CUSTOMIZE`、RGB 状态灯、USB-MIDI / BLE-MIDI / UART-MIDI）
- **实测宿主**：
  - **Fender Studio Pro / Studio One**：免脚本，内置 `PreSonus → FaderPort 8` 原生模式全工程任意轨鼠标跟随；
  - **Cubase 12 / 13 / 14**：配套官方导出的 `LIVTRA_TOiRE_FADE.midiremote`，支持全工程任意轨（音频、乐器、编组、效果、总输出）鼠标实时跟随与精准 14-bit 电平同步；
  - **其他标准 MCU 宿主**：开箱即用标准 `Mackie Control` 协议。

### 核心特性

- **双协议自动识别**：自动识别 **PreSonus FaderPort 8 原生模式**（`FP8 LIVE`，10 字符轨名、真实全局轨号、全工程自动翻 Bank 跟随）与 **Mackie Control Universal**（`MCU LIVE`）。
- **无干扰单页混音台界面**：3 dB 专业混音台刻度尺（`-oo` 到 `+9 dB`）、工作室绿推子调节反馈（红色仅保留给 `MUTE` / `REC` / `WRITE` 警示）、全局轨号（`#N` / `TRK N`）以及 `MUTE` / `SOLO` / `LOOP` 状态灯。
- **护耳级电平同步**：通过 DAW SysEx 同步实时 dB 电平与 14-bit 位置（完整绕过 Resona Box 固件 1.05 USB-MIDI 丢弃 Pitch Bend RX 的限制），绝不把未同步轨道猛跳到 `-144 dB` 或 `0 dB`。
- **零冲突鼠标 + 双旋钮逻辑**：选轨交给右手鼠标，盒子双旋钮专注走带、Solo/Mute、循环与高精度推子控制，告别模式切换冲突。

### 键位操作

| 编码器 | 旋转 | 短按 | 长按（约 0.6 s） |
| --- | --- | --- | --- |
| **`E1`（`SELECTOR`）** | **快退（`0x5B`）/ 快进（`0x5C`）** | 循环切换 **`SOLO → MUTE → NORMAL`** *（自动处理宿主隐式 Solo-Mute）* | 开关 **循环 / Loop（`0x56`）** |
| **`E2`（`CUSTOMIZE`）** | **14-bit 轨道推子** *（四档旋转速度加速；`FINE` 模式下为 `0.1 dB` 精调）* | **播放 / 停止** *（0 ms 延迟）* | 切换 **`FINE`（`0.1 dB`）** 精调模式 |

### 宿主配置指南

#### 1. Fender Studio Pro / Studio One（免脚本，全轨鼠标跟随）
1. 打开 **选项 (Options) → 外部设备 (External Devices) → 添加 (Add) → PreSonus → FaderPort 8**。
2. 将 **接收自 (Receive From)** 与 **发送到 (Send To)** 均设为 **`Resona Box`**。
3. 移除同端口的其他 `Resona Box` 条目（如 `Mackie → Control` 或 `New Keyboard`），避免端口冲突。
4. 用鼠标点击工程里任意轨道（第 1 轨、第 9 轨、第 17 轨、第 20 轨……），盒子会自动跟随并显示 **`FP8 LIVE`**。

#### 2. Cubase 12 / 13 / 14（推荐：全轨鼠标跟随）
Cubase 旧版 `Mackie Control` 协议锁定单 8 轨窗口且不会随鼠标自动翻页，推荐使用配套的 **MIDI Remote** 一键导入包：
1. 前往 [GitHub Releases](https://github.com/KianaMirayi/TOiRE-FADE/releases) 下载 **`LIVTRA_TOiRE_FADE.midiremote`**（或直接取仓库内的 [tools/cubase/LIVTRA_TOiRE_FADE.midiremote](tools/cubase/LIVTRA_TOiRE_FADE.midiremote)）。
2. 在 Cubase 中打开 **工作室 (Studio) → 工作室设置 (Studio Setup)**：
   - 如有旧版 **Mackie Control** 绑定了 `Resona Box`，请取消连接或删除；
   - 在 **MIDI 端口设置 (MIDI Port Setup)** 中，取消勾选 `Resona Box` 的 **“在 'All MIDI Inputs' 中”**。
3. 打开 **工作室 (Studio) → MIDI Remote 管理器 (MIDI Remote Manager) → 脚本 (Scripts)**，点击 **导入脚本 (Import Script)** 并选择 **`LIVTRA_TOiRE_FADE.midiremote`**（Windows 与 macOS 通用）。
4. 自动识别为 **`LIVTRA / TOiRE_FADE`**，鼠标点击工程任意轨道即刻同步轨名、真实 dB 与 14-bit 推子。

#### 3. 其他 MCU 宿主（Logic / Reaper / Ableton 等）
添加标准 **Mackie Control** 设备并将 MIDI 输入/输出绑定至 **`Resona Box`** 即可（盒子自动识别为 **`MCU LIVE`**）。

### 本地测试、构建与安装

```powershell
# 运行主机单元测试（555 项断言）
powershell -ExecutionPolicy Bypass -File tools\tests\run.ps1

# 构建桌面 WinMM 联调 Bench（用于离线渲染与回环测试）
powershell -ExecutionPolicy Bypass -File tools\bench\build.ps1

# 刷入 Resona Box
resona-lab app install .

# 随时恢复出厂界面（不影响音色预设与模型）
resona-lab app restore-factory
```

---

<a id="english"></a>
## English

**TOiRE-FADE** is a bidirectional **Mackie Control Universal (MCU)** & **PreSonus FaderPort 8 (FP8)** desktop DAW fader, transport, and automation controller for **Resona Box** (Box App `com.livtra.toire-fade`).

- **Author**: KianaMirayi
- **Target Hardware**: Resona Box (`320x172` RGB565 screen, dual push-encoders `SELECTOR` & `CUSTOMIZE`, RGB status LED, USB-MIDI / BLE-MIDI / UART-MIDI)
- **Tested DAWs**:
  - **Fender Studio Pro / Studio One**: Zero scripts required — built-in `PreSonus -> FaderPort 8` native mode with full-project mouse track follow;
  - **Cubase 12 / 13 / 14**: Includes official exported `LIVTRA_TOiRE_FADE.midiremote` for unlimited-track mouse follow (Audio, Instrument, Group, FX, Master Bus) with exact 14-bit fader & live dB sync;
  - **Other MCU DAWs**: Works out of the box with standard `Mackie Control`.

### Highlights

- **Dual-Protocol Auto-Detection**: Automatically switches between **PreSonus FaderPort 8 Native Mode** (`FP8 LIVE`, 10-char track names, real global track numbers, automatic mouse-selection bank follow across all tracks) and **Mackie Control Universal** (`MCU LIVE`).
- **Distraction-Free Single-Page Console**: Calibrated 3 dB studio fader ruler (`-oo` to `+9 dB`), studio-green active adjustment feedback (red reserved strictly for `MUTE` / `REC` / `WRITE`), global track numbering (`#N` / `TRK N`), and live `MUTE` / `SOLO` / `LOOP` indicators.
- **Ear-Safe Level Sync**: Syncs live fader dB and exact 14-bit positions via SysEx (working around Resona Box firmware 1.05 USB-MIDI Pitch Bend RX drops) and never blind-jumps unsynced tracks to `-144 dB` or `0 dB`.
- **Conflict-Free Mouse + Two-Knob Ergonomics**: Track selection belongs to the mouse in the DAW; both encoders stay dedicated to transport, Solo/Mute, Loop, and high-resolution fader control.

### Controls

| Encoder | Turn | Short Click | Long Press (~0.6 s) |
| --- | --- | --- | --- |
| **`E1` (`SELECTOR`)** | **Rewind (`0x5B`) / Fast-Forward (`0x5C`)** | Cycle **`SOLO → MUTE → NORMAL`** *(handles DAW implicit solo-mute safely)* | Toggle **Loop / Cycle (`0x56`)** |
| **`E2` (`CUSTOMIZE`)** | **14-bit Track Fader** *(4-tier velocity acceleration; `0.1 dB` step in `FINE` mode)* | **Play / Stop** *(0 ms latency)* | Toggle **`FINE` (`0.1 dB`)** precision mode |

### DAW Setup

#### 1. Fender Studio Pro / Studio One (Recommended: Zero-Script Full-Project Mouse Follow)
1. Open **Options → External Devices → Add → PreSonus → FaderPort 8**.
2. Set both **Receive From** and **Send To** to **`Resona Box`**.
3. Remove any duplicate `Resona Box` entries (e.g., `Mackie -> Control` or `New Keyboard`) so `FaderPort 8` has exclusive MIDI access.
4. Click any track in the project (Track 1, 9, 17, 20+...) — the Box automatically snaps to that track (`FP8 LIVE`).

#### 2. Cubase 12 / 13 / 14 (Recommended: Full-Project Mouse Follow via MIDI Remote)
Legacy Cubase `Mackie Control` locks to one 8-track bank and does not auto-bank on mouse clicks. Use the included **MIDI Remote** package for instant unlimited-track mouse follow:
1. Download **`LIVTRA_TOiRE_FADE.midiremote`** from [GitHub Releases](https://github.com/KianaMirayi/TOiRE-FADE/releases) (or use [tools/cubase/LIVTRA_TOiRE_FADE.midiremote](tools/cubase/LIVTRA_TOiRE_FADE.midiremote)).
2. In Cubase, remove **`Resona Box`** from legacy **Studio → Studio Setup → Mackie Control** (to avoid port conflicts) and uncheck **`Resona Box`** under **MIDI Port Setup → In 'All MIDI Inputs'**.
3. Open **Studio → MIDI Remote Manager → Scripts**, click **Import Script**, and select **`LIVTRA_TOiRE_FADE.midiremote`** (Windows & macOS). **`LIVTRA / TOiRE_FADE`** auto-detects `Resona Box` and follows every mouse-selected track with exact 14-bit fader & live dB sync.

#### 3. Other MCU DAWs
Add a standard **Mackie Control** device and bind both **MIDI Input** and **MIDI Output** to **`Resona Box`** (`MCU LIVE`).

### Build, Test & Install

```powershell
# Run Host Unit Tests (555 checks)
powershell -ExecutionPolicy Bypass -File tools\tests\run.ps1

# Build Desktop WinMM Bench (for visual QA & loopback testing)
powershell -ExecutionPolicy Bypass -File tools\bench\build.ps1
python tools\bench\bench.py --midi-out "TOiRE Out" --midi-in "TOiRE In" --seconds 60 --png frame.png

# Install on Resona Box
resona-lab app install .

# Restore factory UI anytime (presets and models remain intact)
resona-lab app restore-factory
```

---

## Documentation / 文档
- [Architecture Overview (Historical M1 Design)](docs/design/pass1-architecture.md)
- [Keymap & Module Contracts (Historical v1 Baseline)](docs/design/keymap-and-contracts.md)
- [Resona Box Firmware 1.05 Known Issues](docs/firmware-1.05-issues.md)

## License
Released under the [MIT License](LICENSE).
