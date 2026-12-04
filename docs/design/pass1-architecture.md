# TOiRE-FADE：第一轮架构评估（Pass 1）

> [!NOTE]
> **历史设计稿说明**：本文档记录 M1 阶段的初始五页架构评估。实机固件（Firmware 1.05）验证后，产品已演进为**单页、双协议（MCU + PreSonus FaderPort 8 原生自动识别）**交互方案；当前实机键位与行为请以 [README.md](../../README.md)、`src/ui/ui.c` 和 `src/daw/daw.c` 为准，另见 [docs/firmware-1.05-issues.md](../firmware-1.05-issues.md)。

> 写于 2026-12-01。基于工作区里的 SDK / 文档 / 源码实测，不是推测。
> 每条结论后面标了出处或实测数字；拿不准的放进了「必须上机验证」清单。

## 0. 一句话结论

做**独立 Box App**（不是 `.rpk`），**一个代码库两个外壳**（精简壳负责迭代，`app-factory` 合并壳负责出货）；
协议上**不要试图让单推子去「绝对定位」某条轨**，而是接受 MCU 的 8-strip 窗口语义：
**bank（±8）+ 本地 strip 选择（0 通讯）+ 屏幕上的 8 轨小混音页**；自动化写入靠**虚拟 Touch 状态机**；
桌面联调用 `tools/bench`（已跑通），不用等盒子。

## 1. 已核实的硬事实

### 1.1 体积：合并不是问题，之前的担心不成立

`resona-lab app build` 实测 `apps/resona_factory`：

| 项 | 值 |
| --- | --- |
| `.rpk` | **68,136 B** |
| image（code + rodata + data） | 67,744 B |
| bss | 5,104 B |
| 合计 | **72,848 B ≈ 71 KiB** |
| 上限（`device/app.ld`：`SIZEOF(.image)+SIZEOF(.bss) <= 512K`） | 512 KiB |
| **剩余** | **≈ 440 KiB** |

也就是说：`app-factory` 那 165 KB 的踏板像素美术**已经算在这 68 KB 里了**，
再加一个 DAW 模块（估 15-30 KiB）+ 一套字体（ASCII + 少量 CJK，几 KiB）不过 100 KiB 量级。
**「体积不够所以不能合并」这个理由不成立。** 真正要问的是工程风险和产品形态，不是预算。

### 1.2 `app-factory` 根本不碰 MIDI

`src/factory.c` 全文只有 3 处 MIDI 字样，全是 `RESONA_SETTING_MIDI_CHANNEL` 这个设置项本身；
`RESONA_APP_EV_MIDI` **一次都没处理**，`midi_send` **一次都没调用**。所以：

- 「原厂 App 的 MIDI 处理和我们的冲突」——**不存在代码级冲突**，工厂 App 对 MIDI 完全无感；
- 但**平台固件**有一个 `RESONA_SETTING_MIDI_CHANNEL`（0 = omni，1..16，文档称其为 the platform's MIDI CC/PC mapping），
  SDK 文档里**没有这张映射表**。它对我们是黑盒，必须上机实测（见 §6.2 第 1 条）。

### 1.3 桌面预览完全不模拟 MIDI

`host/app_platform.c:153`：`midi_send()` 直接 `return unavailable();`（= `RESONA_ERR_UNSUPPORTED`）；
`resona_preview_init/input/step` 也没有任何注入 MIDI 的入口，`app preview --event` 只能喂编码器。
结论：**`resona-lab app preview` 只能验 UI，验不了协议。**

### 1.4 平台给的能量边界（`platform.h` / `box-apps.md`）

| 约束 | 值 | 对我们的含义 |
| --- | --- | --- |
| 事件队列 | **32 条，满了直接丢**，且与平台通知共用 | MCU 电平表是最大压力来源，见 §4 |
| MIDI 收 | 单条 ≤ 256 B，超了**整条丢弃** | MCU LCD SysEx 是 20-70 B，安全 |
| MIDI 发 | ≤ 512 B | 够 |
| 保留 SysEx | `F0 7D 4E 43` 平台占用，不会到 App | MCU 是 `F0 00 00 66`，不冲突 |
| 回调 CPU | 每次 ≤ 200 ms（init 2 s） | `event()` 里别画屏 |
| 线程 | **没有** | 一切靠 `frame()` 30 Hz + 8 个 timer |
| App 存储 | 4 KiB | 放配置/校准值，不放预设 |
| 屏幕 | 320×172 RGB565，30 fps，可局部 present | 电平表用局部刷新，别整屏重画 |

### 1.5 界面字体只有大写（影响「真实轨道名」）

`font/font5x7.inc` 一共 **54 个字形**：空格、数字、`A-Z`、`-./+#:<>!=_?%(),*`。**没有小写。**
`ui->text` 遇到不支持的字符画一个替换字形。
DAW 回传的轨道名是原始大小写（`Kick In`），直接画会变成全大写或替换符。
要保真就得用 App 自带字体（`resona/font.h` + `tools/font.py`，见 `apps/unicode_font`）。

## 2. 决策 1：App 形态

**立场：先做独立精简 App，但代码按「可合并」写；合并放在协议稳定之后，而且是同一份源码换外壳，不是重写。**

理由（按重要性）：

1. **迭代速度**：DAW 模块的调试次数是 UI 的十倍，独立壳一次 build 只编译 3-4 个文件；
   `resona-lab app install` 重启盒子只影响我们自己。
2. **回归风险**：`app-factory` 是唯一能操作吉他链的 UI，改坏它 = 用户拿到砖（安全模式可救，但体验极差）。
3. **尺寸不是理由**（§1.1）：所以合并随时可做，不欠技术债。
4. **独立壳的真实代价**：盒子一次只能跑一个 App，独立壳意味着「当控制器时看不见吉他链」。
   注意：**音频链照常在跑**（平台在 `init` 之前就恢复了预设，App 只是 UI），只是屏幕不显示。

**做法：**

- `toire_fade/` 改成 `kind: "app"`，id 定死（见 §7，id 决定 4 KiB 存储命名空间，改了就丢数据）；
- `src/` 全部是「与外壳无关」的东西：`mcu_*`、`daw_*`、`ui_*`，对外只暴露 `daw_init/daw_event/daw_frame/daw_draw`；
- 两个 `resona.project.json`：`toire_fade/resona.project.json`（精简壳）与 `toire_fade/factory-shell/resona.project.json`
  （`sources` 里用相对路径同时列出 `../../resona_factory/src/*.c` 和 `../src/*.c`）——SDK 只编译 `sources` 列出的文件，
  这条机制 `../../lib/widgets/box_ui.c` 已经在用，成立；
- **合并时机**：协议 + 手感在盒子上稳定（验收清单全绿）之后，一次合并，然后两个壳同时出包。

## 3. 决策 2：协议

### 3.1 主协议 MCU：不要「单推子绝对定位某条轨」

MCU 没有「跳到第 37 轨」这种消息。`Bank L/R` 是 ±8，`Channel L/R` 是 ±1，都是**相对**，
而且每按一次 DAW 会回吐一整套状态（8 个 pitch bend + 最多 12 条 LCD SysEx ≈ 20 条事件）。
如果「切轨 = 按一次 Channel R」，用户连拧 10 格就是 200 条事件灌进 32 格队列，这是自找的。

**建议的模型（省通讯、跨 DAW 一致、和 MCU 语义对齐）：**

```
本地缓存 8 个 strip（名字/电平/静音/独奏/录音/自动模式）
E1 旋转  = 在 8 个 strip 里选一个（纯本地，0 通讯）
E1 长按  = Bank ±8（一条 Note，DAW 回吐 8 个 strip，我们整批刷新）
E2 旋转  = 选中 strip 的推子（MIDI ch = strip+1 的 Pitch Bend）
```

屏幕正好放得下 8 轨小混音（320 px / 8 = 40 px 一轨），用户随时知道「推子在谁身上」。
去第 37 轨：Bank 按 4 次（32）→ 本地选第 5 格。**每条命令都是离散通讯，不是连续流。**

备选「Channel L/R 逐轨走」保留在 SETUP 里作为可选项（Reaper 用户可能喜欢），但默认关。

### 3.2 自动化写入：虚拟 Touch 必须是状态机，不是「转就发」

MCU 的 fader touch = `Note 0x68 + strip`（ch1..8），DAW 用它决定「谁在写自动化」。
没有电容触摸，我们只能合成，而且**必须让用户看得见当前是不是在写**。

两套触发合并进一个 `touch_sm`：

| 模式 | 触发 | 松开 | 用途 |
| --- | --- | --- | --- |
| **Activity**（默认） | 第一次 TURN 时发 touch-on | 停转 `N` ms（默认 400，可调）后发 touch-off | Touch / Read 模式，像真推子 |
| **Clutch** | 原始 `RESONA_APP_EV_KEY` 按下（拧不拧都行） | 松手 | Latch / Write 打点、精准控制写入窗口 |

屏幕常驻 `WRITE` 角标（写的时候亮），RGB 状态灯同步——这是**信任问题**：
用户必须一眼看出「盒子现在在往自动化里写东西」，否则误写一次就毁掉一段混音。

顺序保证：`midi_send` 同步进 USB 栈，touch-on 先发、第一个 pitch bend 后发，DAW 侧顺序正确，不需要 sleep。

### 3.3 14-bit 手感，以及一条容易忽略的物理上限

**更正：USB-MIDI 1.0 走 USB Full-Speed Bulk（12 Mbps），不受 31.25 kbit/s 限制**（那是 DIN/UART 的速率）。
所以合流不是为了「带宽」，而是为了另外三件事：① 自动化轨上过密的节点；② DAW 回声对 32 格队列的压力；③ UART / BLE-MIDI 这两个慢通道的兼容（BLE-MIDI 是 20 字节/包、连接间隔 7.5-30 ms 量级）。

建议：

- 内部 14-bit 累加器（0..16383），每格步进 `16 → 64 → 192`（按转动速率加速，也就是粗调/微调）；
- **合流**：同一 5-8 ms 窗口内只发最后一次值（`frame()` 里 flush，一个 33 ms 帧最多 4 条）；
- MCU 的 V-Pot（`CC 0x10..0x17`）是 **相对**编码（bit6=方向，bits0..5=步数，即 sign-magnitude），不是绝对 7-bit ——
- 需要 14-bit 的参数用 NRPN 兜底（只在「通用 CC」模式里提供）。

### 3.4 双向同步与回环

三个必须做的护栏：

1. **收到的不回声**：touch 期间 DAW 会把推子位置回吐，收到就只更新本地显示，**绝不重发**；
2. **死区 + 时间窗**：收到的值与刚发出的值差 ≤1 LSB 时丢弃；发出后 25 ms 内收到的同通道 pitch bend 只用于显示；
3. **host wins**：不在写自动化时，DAW 永远是权威（用户可能在 DAW 里用鼠标拉过推子）。

### 3.5 备用：通用 CC 模式

MCU 覆盖 Reaper/Cubase/Studio One/Live，但 Bitwig/FL 的用户更愿意用 CC learn。保留一个 CC 模式：
每页 8 个参数 = `{cc, ch, min, max, curve}`，4 KiB 存储放得下 100+ 条还有富余。
**配置不要靠两个编码器硬编**（320×172 + 两个旋钮配 100 个参数是灾难）：写一个 30 行的 Python 工具，
用自定义 SysEx（`F0 7D 54 46 ...`，`7D` 是非商业 ID，和平台的 `7D 4E 43` 不冲突）把配置灌进 4 KiB。

## 4. 决策 3：队列与鲁棒性

**32 格队列不是「要小心」的问题，是「架构上必须让 event() 变成常数时间」的问题。**

MCU 电平表 = 每个 strip 一条 Channel Pressure（`0xD0`），DAW 通常 20-30 Hz 刷新，8 轨就是 160-240 条/秒；
加上 fader 回吐、LCD SysEx，峰值可以到 300-500 条/秒。队列是在**主循环两帧之间**攒起来的，
如果我们的 `event()` 花 2 ms，就必然丢事件（丢了不报错，只表现为「名字没更新/电平卡住」）。

硬规则：

1. **`event()` 只解析**，把结论写进一个 `dirty` 位图 + 小结构体，绝不画屏、绝不写 flash、绝不循环发 MIDI；
2. 所有绘制在 `frame()`（30 Hz）里做，且只 `screen_present` 变化过的矩形（电平表一条 8 像素高的带）；
3. **电平表按需**：只保留当前 bank 的 8 个值，其余消息直接丢；
4. 唯一允许在 `event()` 里发的 MIDI 是**直接回应用户动作的那一条**（touch-on / pitch bend），且已合流；
5. `app_store_write` 只在一个 timer 里、值稳定 1 s 后写一次，不在 `event()` 里。

「DAW 切换工程」的重同步：

- 平台给 `RESONA_APP_EV_CHANGED`（preset / global / USB）→ 标记 `resync` 并显示 `SYNC` 1 秒；
- 看门狗：2 s 没收到任何 MIDI → 显示 `NO HOST`，并自动 touch-off，避免「忘了松手」把自动化写成一条直线；
- 工程切换后 DAW 会自己回吐整套状态，我们**不主动请求**（MCU 没有通用的「请重发」，别自创）。

## 5. 决策 4：交互与 UI

### 5.1 输入策略（绕开 250 ms）

**两个编码器都不开 `RESONA_INPUT_DOUBLE`。** 双击在硬件上就等于 250 ms 单击延迟，控制器上不可接受。
第二动作给 **LONG（0.6 s）**，Shift 给 **原始 `RESONA_APP_EV_KEY` 按住 + 转另一个**：

- `input_config(SELECTOR, 0)`、`input_config(CUSTOMIZE, 0)`：click 在松手时到，
  我们自己跟踪「按下期间转过了 → 松手时把这次 click 丢掉」，于是**按住+转 = 组合键，不会误触发 click**；
- 想给某个动作更快的响应（比如 E2 的 Play/Stop），再单独给那个编码器开 `PRESS_ON_DOWN`，
  代价是它就不能当 Shift 用了——这个取舍按页做，不按全局做。

### 5.2 页面

| 页 | 内容 | E1 | E2 |
| --- | --- | --- | --- |
| **FADER**（默认） | 大字轨名 + dB（DAW 回传的 name/value 行）+ 推子条 + 电平 + M/S/R + 自动模式 | 选 strip / 长按 Bank | 推子 / 按=播放暂停 / 长按=切自动模式 |
| **MIX** | 8 轨小混音，当前 strip 高亮 | 选轨 | 当前轨电平 |
| **PARAM** | V-Pot 页：Pan / Send / 插件参数 | 选参数 | 调值 |
| **TRANSPORT** | 走带 + 循环 + 节拍 | 选功能 | 触发 |
| **SETUP** | 协议档、加速曲线、touch 保持时长、MIDI 端口、亮度、恢复默认 | 选选项 | 改值 |

**dB 从哪来**：MCU 的 LCD 是 2 行 × 56 字符——上行 8 × 7 字符是轨名，下行是 name/value，
DAW 在你碰推子时会往里写 `Volume  -6.0 dB`。**这才是权威 dB 值**，不要用我们的 14-bit 自己换算（各 DAW 推子曲线不同）。

### 5.3 画法

**手写 `resona_ui` + 局部脏矩形**，不用 LVGL（150 KiB，换来我们用不上的布局引擎）；
`lib/widgets`（4 KiB）可以拿来做 toast/list，但主界面自己画：我们要的是「大轨名 + 大 dB + 一条推子 + 一条电平」，
现成控件（tile/list/bar）凑不出 FaderPort 那种一眼可读的层级。

字体：轨名要保真大小写 → 自带一份 ASCII 字体（`tools/font.py`，几 KiB）；
中文轨名 V1 不做（要 CJK 字体，几十 KiB 起）。

## 6. 决策 5：目录与验证

```
toire_fade/
  resona.project.json          kind=app，id 定死（建议 com.livtra.toire-fade）
  src/app.c                    外壳：init/event/frame，页路由
  src/mcu/                     纯协议：编解码 + 状态机（不依赖平台，可在 PC 上单测）
  src/daw/                     模型：strip 缓存、touch 状态机、合流、看门狗
  src/ui/                      绘制（只依赖 resona_ui）
  src/store.c                  4 KiB 配置（magic + version + crc）
  src/generated/ui_font.h      tools/font.py 生成
  tools/bench/                 桌面联调（见下）
  tools/config_sysex.py        CC 模式配置工具
  docs/design/                 设计文档（本文件）
```

### 6.1 桌面联调：已跑通

`resona-lab app preview` 不模拟 MIDI（§1.3），所以做了 `tools/bench`：

- `build.ps1`：读项目的 `resona.project.json` → `resona-lab sdk status` 找 SDK →
  把 SDK 的 `host/app_platform.c`（**就是预览助手用的那个桌面平台模型**：同样的 32 格队列、30 Hz frame、参数校验）
  复制进 `build/bench/` 并**只改一行**：`midi_send` 接到 WinMM；再追加 4 个入口（注入 MIDI / 注入按键 / pump 输入端口 / 停）；
- `bench.py`：ctypes 加载这个 DLL，喂编码器事件、注入 DAW 消息、抓帧出 PNG；
- 实测（`selftest/`）：

```
OUT e0 50 40                     <- 转一格，14-bit 推子值出去
OUT f0 00 00 66 14 12 ... f7     <- 注入的 MCU SysEx 被 App 原样回显
```

也就是说：**换一条 loopback（loopMIDI）就能和真 DAW 对着跑，不用碰盒子。**
它不模拟的：USB 线上带宽（§3.3）、真实队列时序、CPU 预算（PC 快约 100 倍）——这三件事仍然要上机。

### 6.2 必须上机验证（按顺序，每条都是阻塞项）

1. **平台 CC/PC 映射到底吃什么**：把 `RESONA_SETTING_MIDI_CHANNEL` 设 1..16，从 PC 发 CC/PC，看盒子会不会动预设/音量。
   → 决定我们是否要把它设成一个我们不用的通道。**这条不验证就发货，可能现场把预设切走。**
2. **DAW 回传 LED 状态**：MCU 的按钮 LED 是 host 回 Note On velocity 0x7F/0 实现的——反手就是我们的全部按钮状态来源。
   Reaper/Cubase 回，其它家不一定。不回就退化为「本地乐观状态 + 300 ms 超时」。
3. **`LONG` 之后是否还会补一个 `CLICK`**：直接影响状态机（长按=切片，若还补 click 会误触发第二动作）。
4. **`RESONA_APP_EV_KEY` 与 `EV_INPUT` 的时序**：down → turn → up 的顺序与时间戳，决定「按住+转」能否可靠实现。
5. **`frame()` 的实际抖动**：30 Hz 名义值，实测是否掉帧（影响 touch 超时和合流窗口的取值）。
6. **BLE-MIDI 带宽**：电平表经 BLE 是否可行（Windows 对 BLE-MIDI 支持很差，大概率只做 USB）。

## 7.1 更正（Pass 3 之后）

- **V-Pot 是相对编码**（见 §3.3），不是绝对。
- **自动化模式键是 `0x4A/0x4B/0x4C/0x4D/0x4E`**（Read-Off/Write/Trim/Touch/Latch），`0x44..0x49` 是 Logic Control 的 View 键，我在 Pass 1 写错了。
- **USB-MIDI 1.0 不是 31.25 kbit/s**：那是 DIN/UART 的速率；USB 走 Full-Speed Bulk（12 Mbps）。合流仍然必须做，但理由换成「自动化节点密度 / 队列压力 / UART 与 BLE 兼容」。

## 7. 未决（需要拍板）

1. **出货形态**：独立 App（盒子变控制器，看不见吉他链但音频照跑）vs 合并进 factory（一个 App 两套页）。
   技术上都能做（§1.1），差别是「用户怎么在两种身份间切换」。
2. **默认自动化模式**：Activity 还是 Clutch？我倾向 Activity 默认 + Clutch 可选，但这是手感问题，要上手试。
3. **V1 要不要就做 CC 模式**（多一套 4 KiB + 配置工具，约 2-3 天）还是 V1 只 MCU。
4. **id 定名**（决定 4 KiB 命名空间，越早越好）。
5. **是否接受「轨名 7 字符 + 需要自带字体」这个现实**（MCU 给的就这么多，改不了）。
