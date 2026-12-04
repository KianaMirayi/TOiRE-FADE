# Resona Box Firmware 1.05 已知问题与官方反馈记录

本文档记录在开发与实机测试 **TOiRE-FADE**（Box App，`com.livtra.toire-fade`）过程中，观测到的 **Resona Box 固件 `1.05`** 与 Resona SDK v1 规范不符的问题，便于后续整理提交给 LIVTRA 官方团队。

## 测试环境
- **设备**：Resona Box（USB `33C3:1307`）
- **固件版本**：`1.05`
- **SDK / Platform API**：`RESONA_PLATFORM_VERSION = 1`
- **测试宿主**：Windows + Fender Studio Pro (Studio One)，Mackie Control 双向 USB-MIDI
- **记录日期**：2026-12-04

---

## Issue #1：`RESONA_APP_EV_KEY` 未向 Box App 派发旋钮按下/松开事件（已 100% 实机确证）

### 1. SDK 文档与头文件规范
- `sdk/include/resona/platform.h`（L126, L153–L156）：
  ```c
  #define RESONA_APP_EV_KEY 2 /* raw press/release of a push or footswitch: .key */
  struct {
      uint32_t key;   /* 0 = encoder 1 push, 1 = encoder 2 push, 2.. = footswitches */
      uint32_t down;  /* 1 pressed, 0 released */
  } key;
  ```
- `sdk/agent/docs/box-apps.md`（L127–L128）：
  > Raw press/release arrives as `RESONA_APP_EV_KEY`.

### 2. 实机表现与串口日志证据
在 `resona_app.event()` 入口直接打印所有收到的 `RESONA_APP_EV_KEY` 和 `RESONA_APP_EV_INPUT`，实机按住旋钮 2（`CUSTOMIZE`）与旋钮 1（`SELECTOR`）直至触发长按并松手，串口捕获日志如下：

```text
EV_INP in=1 kind=3 val=1   // RESONA_EVENT_LONG on CUSTOMIZE
EV_INP in=0 kind=3 val=1   // RESONA_EVENT_LONG on SELECTOR
```

- **结论**：整个按下、按住、松开过程中，**没有任何 `RESONA_APP_EV_KEY`（`down=1` 或 `down=0`）送达 Box App**，仅派发了 `RESONA_APP_EV_INPUT` 的手势事件（`TURN` / `CLICK` / `LONG`）。

### 3. 对 Box App 的影响
- 无法实现任何基于物理按住状态的交互手势，包括：
  - 按住旋钮旋转（`Hold E1 + Turn E1` / `Hold E1 + Turn E2` / `Hold E2 + Turn E1`）
  - 修饰键组合点击（`Hold E1 + Click E2`）
  - 离合式实时控制（如按住写自动化、松手释放 Touch）

### 4. 当前应用层临时绕过方案
- 改用固件稳定支持的 `RESONA_EVENT_LONG`（长按 ~0.6s）做**模式锁定/切换**，替代物理“按住不放”。

### 5. 给官方的修复建议
- 在固件事件分发层补齐 `RESONA_APP_EV_KEY` 对编码器 1/2 按键（`key=0`, `key=1`）的原始 `down=1` / `down=0` 派发，并与 `RESONA_APP_EV_INPUT` 按时间顺序送达 `resona_app.event()`。

---

## Issue #2：USB-MIDI 接收路径丢弃 Poly Aftertouch (`0xA0`)、Channel Pressure (`0xD0`) 与 Pitch Bend (`0xE0`)（已 100% 实机独立裸包确证）

### 1. SDK 头文件规范
- `sdk/include/resona/platform.h`（L127, L157–L161）：
  ```c
  #define RESONA_APP_EV_MIDI 3 /* a MIDI message (complete SysEx, or 1-3 byte message): .midi */
  ```
  规范明确要求完整的 SysEx 以及所有 1–3 字节通道 MIDI 消息均应通过 `RESONA_APP_EV_MIDI` 派发给 Box App。

### 2. 零宿主独立裸包实测证据（Windows WinMM 直发 `Resona Box`）
完全关闭所有 DAW，直接通过 Windows WinMM `midiOutShortMsg` / `midiOutLongMsg` 向 `Resona Box` USB-MIDI OUT 依次发送全部 8 类 MIDI 消息（每条间隔 120–200 ms），并在 Box App 的 `resona_app.event()` 入口打印所有 `RESONA_APP_EV_MIDI` 原始字节，实测结果如下：

| 序号 | 发送内容（Hex） | MIDI 类型 / USB-MIDI CIN | WinMM 返回值 | 实机 `RESONA_APP_EV_MIDI` 是否收到 |
| --- | --- | --- | --- | --- |
| 1 | `80 10 00` | Note Off（CIN `0x08`） | `0` (OK) | **收到**（`RAW_RX len=3 b=80 10 00`） |
| 2 | `90 10 7F` | Note On（CIN `0x09`） | `0` (OK) | **收到**（`RAW_RX len=3 b=90 10 7F`） |
| 3 | `A0 10 40` | **Poly Aftertouch（CIN `0x0A`）** | `0` (OK) | **丢弃（0 条）** |
| 4 | `B0 30 06` | Control Change（CIN `0x0B`） | `0` (OK) | **收到**（`RAW_RX len=3 b=B0 30 06`） |
| 5 | `C0 05` | Program Change（CIN `0x0C`） | `0` (OK) | **收到**（`RAW_RX len=2 b=C0 05 00`） |
| 6 | `D0 0A` | **Channel Pressure（CIN `0x0D`）** | `0` (OK) | **丢弃（0 条）** |
| 7 | `E0 00 40` | **Pitch Bend Ch 1（CIN `0x0E`）** | `0` (OK) | **丢弃（0 条）** |
| 8 | `E1 12 55` | **Pitch Bend Ch 2（CIN `0x0E`）** | `0` (OK) | **丢弃（0 条）** |
| 9 | `F0 00 00 66 14 12 00 41 F7` | SysEx（CIN `0x04`/`0x07`） | `0` (OK) | **收到**（`RAW_RX len=9 b=F0 00 00`） |
| 10 | `90 11 7F` | Sentinel Note On（CIN `0x09`） | `0` (OK) | **收到**（`RAW_RX len=3 b=90 11 7F`） |

串口原始截取：
```text
RAW_RX len=3 b=80 10 00
RAW_RX len=3 b=90 10 7F
RAW_RX len=3 b=B0 30 06
RAW_RX len=2 b=C0 05 00
RAW_RX len=9 b=F0 00 00
RAW_RX len=3 b=90 11 7F
```

- **结论**：排除任何 DAW 宿主变量后，**100% 确证 Resona Box 固件 `1.05` 仅转发了 `0x80` / `0x90` / `0xB0` / `0xC0` / `0xF0`，完整丢弃了 `0xA0`（Poly Aftertouch）、`0xD0`（Channel Pressure）和 `0xE0`（Pitch Bend）**。

### 3. 对 Box App 的影响
- **MCU 14-bit 电动推子位置无法回传**：App 无法通过标准 `0xE0` 直接获知 DAW 轨道的实时推子位置。
- **MCU 通道电平峰值表无法跳动**：App 无法通过标准 `0xD0` 驱动实时 Peak Meter。
- 任何依赖 Pitch Bend 或 Aftertouch 的 MIDI 控制器 / 合成器类 Box App 均会受影响。

### 4. 当前应用层临时绕过方案
- **Fender Studio Pro / Studio One**：利用正常送达的 `SysEx (0xF0)` 解析 PreSonus FaderPort 8 / MCU LCD 的实时 dB 文本并反向换算为 14-bit 推子值。
- **Cubase 12/13/14**：在配套 `LIVTRA_TOiRE_FADE.midiremote` 中将 14-bit 推子值封装为 10 字节 SysEx（`F0 00 01 06 02 14 <strip> <lsb7> <msb7> F7`）回传给盒子。
- 暂时移除主界面的峰值表显示。

### 5. 给官方的修复建议
- 检查固件 USB-MIDI RX 解析与过滤逻辑，补齐对 USB-MIDI **CIN `0x0A`（Poly Aftertouch）、CIN `0x0D`（Channel Pressure）和 CIN `0x0E`（Pitch Bend）** 的数据包路由，确保与 Note (`0x08`/`0x09`)、CC (`0x0B`)、Program Change (`0x0C`)、SysEx (`0x04`–`0x07`) 一样原样转发至 `RESONA_APP_EV_MIDI`。
