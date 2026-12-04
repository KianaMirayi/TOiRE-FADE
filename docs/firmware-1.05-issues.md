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

## Issue #2：USB-MIDI 接收路径疑似丢弃 Pitch Bend (`0xE0`) 与 Channel Pressure (`0xD0`)（高置信度观测，待独立发包终验）

### 1. SDK 头文件规范
- `sdk/include/resona/platform.h`（L127, L157–L161）：
  ```c
  #define RESONA_APP_EV_MIDI 3 /* a MIDI message (complete SysEx, or 1-3 byte message): .midi */
  ```
  规范明确要求完整的 SysEx 以及所有 1–3 字节通道 MIDI 消息均应通过 `RESONA_APP_EV_MIDI` 派发给 Box App。

### 2. 实机表现与串口日志证据
在 Fender Studio Pro (Studio One) 中配置 `Mackie -> Control`（`Receive From` 与 `Send To` 均独占指向 `Resona Box`），拖动轨道 1 推子、切换 Mute/Solo 并播放音频期间，Box App 在 `RESONA_APP_EV_MIDI` 入口统计收到的各类 MIDI 状态字节计数：

```text
RX syx=41 pb=0 at=0 note=23 cc=66 oth=0 known=0000
```

- `SysEx (0xF0)`：**41 条正常送达**（轨道名 LCD 正常显示）
- `Note On/Off (0x90/0x80)`：**23 条正常送达**（Mute/Solo/Play LED 正常同步）
- `Control Change (0xB0)`：**66 条正常送达**（V-Pot LED 环等正常同步）
- `Pitch Bend (0xE0..0xEF)`：**0 条**（Studio One 推子位置回传完全未到达 App）
- `Channel Pressure (0xD0..0xDF)`：**0 条**（Studio One 电平峰值表完全未到达 App）

### 3. 对 Box App 的影响
- **MCU 14-bit 电动推子位置无法回传**：App 无法通过标准 `0xE0` 直接获知 DAW 轨道的实时推子位置。
- **MCU 通道电平峰值表无法跳动**：App 无法通过标准 `0xD0` 驱动实时 Peak Meter。
- 任何依赖 Pitch Bend 或 Aftertouch 的 MIDI 控制器/合成器类 Box App 均会受影响。

### 4. 当前应用层临时绕过方案
- 利用正常送达的 `SysEx (0xF0)` 监听 DAW 写入 MCU LCD 第二行的 dB 文本（并在选轨/翻 Bank 时主动发起 65 ms 轻触探针触发 DAW 打印电平），再反向换算回 14-bit 推子值。
- 暂时移除主界面的峰值表显示。

### 5. 待执行的 5 秒独立复现步骤（排除宿主因素）
为在提交官方前达到 100% 确证（完全剥离 DAW 变量）：
1. 关闭所有 DAW 释放 Windows WinMM 对 `Resona Box` 的独占占用；
2. 开启 `resona-lab serial on`；
3. 直接用脚本向 `Resona Box` USB-MIDI OUT 依次发送 4 条原始字节：
   - `90 10 7F`（Note On）
   - `B0 30 06`（CC）
   - `D0 0A`（Channel Pressure，2 字节）
   - `E0 00 40`（Pitch Bend，3 字节）
4. 观察串口计数是否仍为 `note=1 cc=1 at=0 pb=0`。

### 6. 给官方的修复建议
- 检查固件 USB-MIDI RX 解析与过滤逻辑（尤其是 USB-MIDI CIN `0x0D` Channel Pressure 和 CIN `0x0E` Pitch Bend 的数据包路由），确保与 Note (`0x08`/`0x09`)、CC (`0x0B`)、SysEx (`0x04`–`0x07`) 一样原样转发至 `RESONA_APP_EV_MIDI`。
