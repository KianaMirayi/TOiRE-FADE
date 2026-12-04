# TOiRE-FADE：键位矩阵与模块契约（契约 v1 · 历史基线）

> [!NOTE]
> **历史契约说明**：本文档保留了早期五页（`FADER / MIX / PARAM / TRANSPORT / SETUP`）契约与 MCU 常量参考。经 Resona Box 固件 1.05 实机联调后，UI 已收敛为**无模式冲突的单页双协议控制台**（鼠标选轨，`E1` = Rewind/Solo-Mute/Loop，`E2` = 变速推子/Play-Stop/Long Fine 0.1 dB，并新增 `MCU_IN_FP8_TEXT` / `MCU_IN_FP8_MODE` 原生 FP8 协议支持）。当前实机键位与模块行为请以 [README.md](../../README.md)、`src/ui/ui.c` 和 `src/daw/daw.c` 为准。

> Pass 4 起草，Pass 6 按双方复审意见修订并冻结。改动协议见 §9。
> 代码按这份文档并行开工；任何偏离先改这里，并在 §9 记一行。

## 1. MCU 常量（权威表，已核对）

出处：Control-Surface 2.1.0 `MCU.hpp`（按 Mackie MCU/Logic Control 规范整理的公开实现，
https://tttapa.github.io/Control-Surface/2.1.0/Doxygen/db/d60/MCU_8hpp_source.html ）。
表里没有的东西一律当「未知」，由 probe 实测（§7）。

### 1.1 开关（Note，通道 1）

| 含义 | Note | 备注 |
| --- | --- | --- |
| Rec/Rdy 1..8 | `0x00..0x07` | strip 0..7 |
| Solo 1..8 | `0x08..0x0F` | |
| Mute 1..8 | `0x10..0x17` | |
| Select 1..8 | `0x18..0x1F` | 按下 = 把 DAW 的选中轨切到该 strip |
| V-Pot 按下 1..8 | `0x20..0x27` | |
| Assign Track/Send/Pan/Plugin/EQ/Instr | `0x28..0x2D` | |
| Bank Left / Right | `0x2E / 0x2F` | ±8 |
| Channel Left / Right | `0x30 / 0x31` | ±1 |
| Flip / Global View | `0x32 / 0x33` | |
| Name-Value / SMPTE-Beats | `0x34 / 0x35` | LCD 下行切换 |
| F1..F8 | `0x36..0x3D` | |
| View MIDI/Inputs/Audio/Instr/Aux/Busses/Outputs/User | `0x3E..0x45` | Logic Control 遗留 |
| Shift / Option / Control / Cmd-Alt | `0x46..0x49` | |
| **Automation Read-Off / Write / Trim / Touch / Latch** | **`0x4A / 0x4B / 0x4C / 0x4D / 0x4E`** | 我们最关心的一组 |
| Group | `0x4F` | |
| Save / Undo / Cancel / Enter | `0x50..0x53` | |
| Marker / Nudge / Cycle / Drop / Replace / Click / Solo | `0x54..0x5A` | |
| **Rewind / FastFwd / Stop / Play / Record** | **`0x5B / 0x5C / 0x5D / 0x5E / 0x5F`** | 走带 |
| Up/Down/Left/Right / Zoom / Scrub | `0x60..0x65` | |
| User A / B | `0x66 / 0x67` | |
| **Fader Touch 1..8** | **`0x68..0x6F`** | 自动化写入的关键 |
| Fader Touch Master | `0x70` | |
| SMPTE / Beats LED / Rude Solo / Relay | `0x71 / 0x72 / 0x73 / 0x76` | 只入 |

### 1.2 连续量

| 含义 | 消息 | 编码 |
| --- | --- | --- |
| 推子 1..8 | Pitch Bend，ch1..8 | 14-bit：`0xEz LSB MSB` |
| V-Pot 1..8 | `CC 0x10..0x17` | **相对**：bit6 = 方向（0 顺 / 1 逆），bits0..5 = 步数 1..63 |
| V-Pot LED 环 1..8 | `CC 0x30..0x37` | bit6 中心点，bits5..4 模式，bits3..0 位置 0..11 |
| 电平表 | Channel Pressure `0xDn` | `(strip << 4)` 加 `level`（0..12），`0xE` = clip，`0xF` = 清空 |
| Jog | `CC 0x3C` | 相对 |
| LCD | SysEx `F0 00 00 66 <机型> 12 <pos> <chars> F7` | 机型 `0x10` Logic Control / `0x14` MCU / `0x15` XT |

### 1.3 LCD 报文的实现要点（Pass 5 补，Pass 6 自纠一处）

1. **`pos` 是 112 字节双行缓冲的偏移**：`0x00..0x37`（0..55）= 上行（8 × 7 字符轨名），`0x38..0x6F`（56..111）= 下行（name/value）。
2. **字符顺序：按正序实现，但留一个开关。**
   Pass 5 我写「pos 指向该段最右字符、字节反序」—— 查了两个实例后**我自己推翻了它**：
   Logic Control 手册的 `F0 00 00 66 10 12 00 48 65 6C 6C 6F F7` 是正序 `Hello`；
   bcf-scribble-strips 的 `12 38 4C 35 30 52 35 30 20` 是正序 `L50R50`。两边都是正序。
   但确实存在按反序处理的实现，所以：**默认正序**（`row[pos + i] = chars[i]`），配置里留 `lcd_reverse`，
   由 probe 页 3（原样贴出整行）一眼定死 —— 镜像在屏上是**立刻看得见**的，不值得凭记忆赌。
3. **长度不固定**：可能是 56 字符单行、跨 strip 边界的局部更新（如 `pos=5, len=14`），也可能一次整行。
   注意 Logic Control 手册写明单条最多 **100 个数据字节**，所以 112 字符要两条；
   最长报文 6 + 100 + 1 = 107 B，在平台 256 B 上限内。整行报文反而**降低**队列压力（比 16 条短报文好）。

**因此解析层不能按 strip 切片，必须保留整行缓冲**，每次报文后从行缓冲重新切出 8 个名字（56 字节，成本可忽略），再比对是否变了。

### 1.4 三条容易写错的（都已核对）

1. **Record = `0x5F`**，不是 `0x5A`（`0x5A` 是 Solo 清除键）。
2. **自动化模式不是 `0x44..0x49`**（那是 View 键）。
3. **V-Pot 是相对编码**，按 0..127 绝对值发会让 DAW 里的 Pan 反向狂跳。

## 2. 手势分层（防误触的核心）

平台给 `EV_INPUT`（TURN/CLICK/LONG/DOUBLE）和 `EV_KEY`（原始按下/松开）。我们只用 TURN/CLICK/LONG + KEY。

### 2.1 四条规则

- **R1 转动优先**：一次按下期间只要发生过任何 TURN，这次按下的 `CLICK` 与 `LONG` 都丢弃。
- **R2 LONG 只在「安静的长按」成立**：0.6 s 内没有任何转动（平台到点就发，我们只能丢弃，不能撤回）。
- **R3 组合键要求修饰键仍按着**。
- **R4 不开 `RESONA_INPUT_DOUBLE`**（250 ms 单击延迟），两个编码器都不开。

### 2.2 危险动作要挡两道（Pass 5 改）

R2 只能事后丢弃，防不住「用户确实按久了」。所以凡是**会改状态且难撤销**的动作，两道保险：

1. **不循环、不经过危险态**：自动化模式改成**直选浮层**（Read/Touch/Latch/Write 直接点），绝不出现「转着转着经过 WRITE」；
2. **协议层硬闸**：`daw_auto_mode(WRITE)` 在走带运行中**直接拒绝**并返回 0（UI 显示 `STOP FIRST`），不靠 UI 自觉。

## 3. 页面与键位矩阵

五页：`FADER`（默认）、`MIX`、`PARAM`、`TRANSPORT`、`SETUP`。任意页 `E1` 长按 → 页面菜单（覆层）。

| 手势 | FADER | MIX | PARAM | TRANSPORT | SETUP |
| --- | --- | --- | --- | --- | --- |
| `E1` 转 | 选 strip 0..7（越界翻 bank） | 选 strip | 选参数槽 0..7 | 选功能项 | 选项 |
| `E1` 按 | Mute | Mute | V-Pot 按下（`0x20+k`） | 执行选中项 | 进入/提交 |
| `E1` 长按 | 页面菜单 | 页面菜单 | 页面菜单 | 页面菜单 | 页面菜单 |
| `E1` 按住 + `E1` 转 | Bank ±8 | Bank ±8 | 参数页 ±8 | — | — |
| `E1` 按住 + `E2` 转 | Fine（4 LSB/格） | Fine | Fine（V-Pot ±1） | Fine jog | 微调 |
| `E1` 按住 + `E2` 按 | **Solo** | **Solo** | V-Pot 按下 | — | 恢复默认 |
| `E2` 转 | **推子**（16/64/192 加速） | 当前 strip 推子 | **V-Pot 相对** | Jog（`CC 0x3C`） | 改值 |
| `E2` 按 | **Play / Stop** | 在 DAW 里 Select 该轨 | V-Pot 按下 | Play | 提交 |
| `E2` 长按 | **轨操作浮层**（见 3.1） | 轨操作浮层 | Fine 锁存开关 | Record | 取消 |
| `E2` 按住 + `E2` 转 | **Clutch 写入窗口** | Clutch | Clutch | — | — |

### 3.1 轨操作浮层（轨操作浮层 = 3 s 自动关闭）

`E2` 长按打开，`E1`/`E2` 转选，`E1`/`E2` 按执行，3 s 无操作或 `E1` 长按取消：

| 选项 | 动作 | 备注 |
| --- | --- | --- |
| `READ` / `TOUCH` / `LATCH` / `WRITE` | 发 `0x4A / 0x4D / 0x4E / 0x4B` | **直选，不经过中间态**；`WRITE` 在走带运行中被拒 |
| `REC ARM` | 发 `0x00 + k` | |
| `SOLO` | 发 `0x08 + k` | 双编码器同时按不方便时的备用入口 |
| `0 dB` | 推子在本地与 DAW 两边归位（发 pitch bend 8180 附近 + 走 touch 流程） | 需确认那一步由浮层本身承担 |

### 3.2 轨道选择与翻 bank

- `E1` 转 → 本地换 strip（**不产生 DAW 流量**），停稳 120 ms 后发 `Note 0x18 + k`，让 DAW 的选中轨跟过来；
- **越界翻页**：strip 7 继续右转 → `Bank Right`（`0x2F`）落 strip 0；strip 0 左转 → `Bank Left`。越界后再转 2 格、150 ms 冷却；
- **显式翻页**：`E1` 按住 + `E1` 转（方向定 ±8）；
- **回传跟随**：DAW 回 `0x18..0x1F` 的 LED 时，落在当前 bank 内就移焦点；不在 bank 内不动（MCU 没有窗口外轨号，协议上限）；
- 发 Select 之后 200 ms 内忽略自己触发的回传，防 follow-selection 来回搬。

### 3.3 自动化写入（`touch_sm`）

| 模式 | 进入 | 退出 | 适用 |
| --- | --- | --- | --- |
| Activity（默认） | 第一次 `E2` 转 | 停转 `N` ms（默认 400，可调 300..500） | Touch / Read |
| Clutch | `E2` 按住后的第一次转 | 松手 `E2`（产生 `G_HOLD_END`） | Latch / Write、打点 |

- 两者互斥：`E2` 按住期间进来的一律走 Clutch；
- 屏幕常驻 `WRITE` 角标 + RGB 联动；2 s 无任何 MIDI → 自动 touch-off 并显示 `NO HOST`；
- 发序：touch-on → 第一个 pitch bend。

## 4. C 契约

三条硬规矩：`mcu/` 不含平台调用（纯 C，可在 PC 上单测）；`ui/` 里不许出现 MCU 数字；`daw/` 不画像素、`ui/` 不改 `daw` 内部状态。

### 4.1 `mcu/mcu.h` —— 纯编解码

```c
typedef enum {
    MCU_IN_NONE = 0, MCU_IN_LCD, MCU_IN_FADER, MCU_IN_METER, MCU_IN_LED, MCU_IN_VPOT_RING
} mcu_in_kind;

typedef struct {
    uint8_t kind;        /* mcu_in_kind */
    uint8_t id;          /* LED: 原始 note 0x00..0x7F；其余 0 */
    uint8_t strip;       /* 0..7，或 0xFF 表示与 strip 无关 */
    uint8_t value;       /* LED: DAW 给的原始 velocity；meter: 原始字节；ring: 原始字节 */
    uint16_t fader;      /* 14-bit */
    uint8_t lcd_pos;     /* LCD: 112 字节缓冲里的偏移 0..111 */
    uint8_t lcd_len;     /* LCD: 本段长度 */
    const uint8_t *lcd;  /* LCD: 零拷贝切片，只在本次 event() 回调内有效 */
} mcu_in;

int      mcu_parse(const uint8_t *data, uint32_t len, mcu_in *out);
uint32_t mcu_build_fader(uint8_t strip, uint16_t v14, uint8_t out[3]);
uint32_t mcu_build_switch(uint8_t note, uint8_t down, uint8_t out[3]);
uint32_t mcu_build_vpot(uint8_t strip, int32_t detents, uint8_t out[3]);
```

- `mcu_in.lcd` 不做拷贝：**指针只在本次 `event()` 回调内有效**，`daw_event()` 必须当场写进行缓冲。
  契约层面禁止任何人把这个指针存进状态里（这是最容易在三个月后炸的一处）。
- LED 的 velocity **原样保留**，`daw/` 只把 `value != 0` 当「亮」；是否有 0/0x7F 以外的值（闪烁）由 probe 观测后再定，不先假设。

### 4.2 `daw/daw.h` —— 状态与命令

```c
enum {
    DAW_MUTE = 1u << 0, DAW_SOLO = 1u << 1, DAW_REC = 1u << 2,
    DAW_SELECT = 1u << 3, DAW_CLIP = 1u << 4, DAW_SIGNAL = 1u << 5
};
enum { DAW_AUTO_UNKNOWN = 0, DAW_AUTO_READ, DAW_AUTO_WRITE, DAW_AUTO_TRIM, DAW_AUTO_TOUCH, DAW_AUTO_LATCH };
enum { DAW_LINK_NONE = 0, DAW_LINK_OK, DAW_LINK_STALE, DAW_LINK_NO_HOST };

typedef struct {
    char     name[8];     /* 从 lcd_row[0] 切出 */
    char     value[8];    /* 从 lcd_row[1] 切出（DAW 写的 dB 文本） */
    uint16_t fader;       /* 0..16383 */
    uint8_t  meter;       /* 本地衰减后的 0..12 */
    uint8_t  peak;        /* peak hold 0..12 */
    uint8_t  vpot_ring;   /* CC 0x30..0x37 原样 */
    uint8_t  flags;       /* DAW_* */
} daw_strip;

enum { DAW_REGION_STRIPS = 0, DAW_REGION_FADER, DAW_REGION_METER, DAW_REGION_HEADER,
       DAW_REGION_STATUS, DAW_REGION_COUNT };

typedef struct {
    daw_strip strip[8];
    char      lcd_row[2][56];      /* 整行原文，UI 可以画跨列的 value 文本 */
    uint16_t  region_seq[DAW_REGION_COUNT];  /* 每个区域各自的变更序号 */
    uint8_t   focused;
    uint8_t   bank_known;
    uint8_t   transport;           /* PLAY/STOP/REC/CYCLE/CLICK 位，来自 LED 回传 */
    uint8_t   auto_mode;           /* 顶层：MCU 的自动化 LED 是「当前通道」的，不按 strip 存 */
    uint8_t   assign_mode;         /* 0x28..0x2D 的 LED 回显 */
    uint8_t   touch;               /* 0 关 / 1 activity / 2 clutch（WRITE 角标用） */
    uint8_t   fine_active;
    uint8_t   link;                /* DAW_LINK_* */
    uint32_t  generation;          /* 整体变更序号（= region_seq 的并集，快速判断） */
} daw_view;

void daw_init(const resona_platform *P, uint32_t store_offset, uint32_t store_cap);
void daw_event(const resona_app_event *ev);
void daw_frame(uint32_t ms);
const daw_view *daw_view_get(void);

void daw_select_strip(uint8_t i);
void daw_bank(int8_t direction);
void daw_fader_turn(int32_t detents, int fine);
void daw_fader_unity(void);
void daw_touch_begin(void);
void daw_touch_end(void);
int  daw_toggle(uint8_t what);          /* DAW_MUTE/SOLO/REC；返回 0 = 被拒 */
int  daw_auto_mode(uint8_t mode);       /* WRITE 且走带在跑 → 返回 0 拒绝 */
void daw_transport(uint8_t note);
void daw_vpot_turn(int32_t detents, int fine);
void daw_vpot_push(uint8_t strip);
void daw_assign(uint8_t which);
```

**为什么是 `region_seq` 而不是 `dirty_mask`**：两个 agent 共用一份「脏位图」时，
「谁负责清位」永远会吵起来（UI 清 → 抢帧；daw 清 → 丢帧）。改成**每区域一个只增序号**，
`ui/` 记下自己上次画的序号自行比对，谁也不写谁的字段，也不存在漏清。

### 4.3 `daw/gesture.h` —— 手势分类器

```c
typedef enum {
    G_NONE = 0, G_TURN, G_CLICK, G_LONG, G_HOLD_TURN, G_HOLD_BEGIN, G_HOLD_END
} gesture_kind;
typedef struct {
    uint8_t kind;      /* gesture_kind */
    uint8_t encoder;   /* 0 = SELECTOR, 1 = CUSTOMIZE */
    uint8_t held;      /* 另一个编码器是否按着（组合修饰） */
    int32_t value;     /* TURN 的格数 */
} gesture;

typedef struct {
    uint8_t down[2];   /* 每个编码器是否按着 */
    uint8_t turns[2];  /* 本次按下期间的累计格数 */
    uint8_t swallow;   /* 本次按下的 CLICK/LONG 已作废 */
} gesture_state;

void gesture_reset(gesture_state *gs);
int  gesture_feed(gesture_state *gs, const resona_app_event *ev, gesture *out);
```

- 状态显式传参，无静态全局：PC 单测可以随便复位，也符合 App 的 `state_size` 管理；
- `G_HOLD_END` 是 **Clutch 的退出信号**（Pass 5 补的漏洞）：`ui/` 收到就调 `daw_touch_end()`；
- `G_HOLD_BEGIN/END` 同时用于 UI 画 `SHIFT` 徽标。

### 4.4 `daw/config.h` —— SETUP 页的读写面

```c
typedef struct {
    uint8_t  touch_mode;      /* 0 activity / 1 clutch / 2 both */
    uint16_t touch_hold_ms;   /* 300..500 */
    uint8_t  accel;           /* 0 off / 1 三档 / 2 两档 */
    uint8_t  db_source;       /* 0 DAW / 1 local / 2 off */
    uint8_t  bank_edge;       /* 越界翻页开关 */
    uint8_t  midi_port;       /* 0 USB / 1 BLE / 2 UART / 3 follow */
    uint8_t  brightness;      /* 10..100 */
    uint8_t  coalesce_ms;     /* 4..16，推子合流窗口 */
    uint8_t  lcd_reverse;     /* 0 正序（默认）/ 1 反序，由 probe 页 3 定 */
    uint16_t unity_14bit;     /* 「0 dB」用的推子值，默认 12288，M2 按 DAW 显示值标定 */
} daw_config;

const daw_config *daw_config_get(void);
int  daw_config_set(const daw_config *cfg);   /* 下一帧生效，稳定 1 s 后落盘 */
```

### 4.5 `daw/store.h` —— 4 KiB 分区

`factory.c` 实测在 offset 0 读写 10 字节的 `store_t`（magic `'RFA1'`，对齐 12 B）。

| 区段 | 归属 | 大小 |
| --- | --- | --- |
| `0 .. 1023` | factory 壳保留 | 1 KiB |
| `1024 .. 4095` | DAW 配置 | 3 KiB |

```c
typedef struct { uint32_t magic; uint16_t version, bytes, owner; uint32_t crc; } store_head;
```

`daw_init(P, 1024, 3072)`，单壳与合并壳传同一组常量 + `_Static_assert(offset + cap <= 4096)`。

## 5. 电平表与 dB

- 电平表：DAW 只给当前值与 clip/clear，**衰减必须在 `daw_frame()` 里做**（约 300 ms/格；`0xF` 立刻清空；`0xE` 锁一个 1 s 的 clip 标）。
- dB：**只用 LCD 下行里 DAW 自己写的文本**；拿不到就显示归一化条 + 百分比，**不显示自算的 dB**（各 DAW 推子曲线不同，错的数字比没有更危险）。

## 6. 所有权

| 目录 | 所有者 | 不许做的事 |
| --- | --- | --- |
| `src/mcu/`, `src/daw/` | lead | 调平台 API（除 `daw_init` 的 `P`）、画像素 |
| `src/ui/` | antigravity | 出现 MCU 数字、改 `daw_*` 内部状态 |
| `tools/bench/`, `tools/probe/` | lead | 影响设备构建 |
| 字体 / `factory-shell/` / README | antigravity | 改协议常量 |

## 7. probe 规格（一次测掉全部未知）

一个独立 App（自己的 `resona.project.json`，不依赖 `toire_fade` 改造），6 页，`E1` 翻页，日志同时走 `P->log`。

| 页 | 做什么 | 回答什么 |
| --- | --- | --- |
| 1 `MIDI IN` | 屏上贴最近 6 条原始消息（hex + 端口） | 平台 CC/PC 映射吃什么、哪些消息根本不转给我们 |
| 2 `LED ECHO` | `E1` 选候选 note（0x00..0x7F）、`E2` 发；屏上显示 DAW 是否回 LED、**回的是什么 velocity**，并统计出现过的 velocity 取值 | 各 DAW 真实开关表；是否存在 0x7F/0 以外的值（闪烁语义） |
| 3 `LCD RAW` | 把收到的 LCD 段按原样拼进 2×56 缓冲显示，并记录 `pos/len` 直方图 | 各家报文长度与切分习惯；下行到底写不写 dB |
| 4 `TIMING` | 打 `EV_KEY` / `EV_INPUT` 时间戳；用户依次做 click / long / 按住+转 | `LONG` 是否补 `CLICK`、`EV_KEY` 与 `EV_INPUT` 先后 |
| 5 `QUEUE / FRAME` | 每 33 ms 帧的事件数、最大间隔、`frame()` 周期分布 | 真实队列压力与 CPU 余量 |
| 6 `STORE` | 写/读 1024..4095，回读校验 | 分区可用性与写耗时 |

**安装 probe 会顶掉正在跑的 factory App**，测完必须 `resona-lab app restore-factory`（预设/模型不受影响）。

## 8. 路线图（M0-M3）

| 里程碑 | 内容 | 完成判据 |
| --- | --- | --- |
| **M0**（0.5 天） | 用户定模板与 id；装一次 `tools/probe`，把 §7 六个答案落档 | 设计文档里再没有「未知」；`store` 分区验证通过 |
| **M1**（2-3 天） | `mcu/`+`daw/`+`gesture/`+`store/`（含 PC 单测）与五页 UI 并行；`tools/bench` + loopMIDI 对接真 DAW | 录制/回放自动化曲线闭环；golden trace 入库 |
| **M2**（1-2 天） | V1 独立 App 上机打磨（合流、加速手感、Activity/Clutch、看门狗、电平洪峰） | 见下方「可测的验收口径」；发布 V1 |
| **M3**（2-3 天） | `factory-shell` 合体（存储分区共存、入口菜单项）+ V1.5 通用 CC 模式 | 吉他链与 DAW 页共存不回归；CC 模式可用 |

**M2 的验收口径要写成可测的**：「32 格队列零丢包」是**测不出来**的说法 —— 丢包发生在事件进我们视野之前，
App 看不到丢了几条。可测的等价物：

- 电平表全速刷新 + 连续翻 bank 的压力下，轨名/推子/自动化状态**始终与 DAW 一致**（肉眼 + 屏幕录像比对）；
- 期间**没有超过 200 ms 的可见停顿**（probe 页 5 的间隔统计）；
- 断链 2 s 后显示 `NO HOST` 且不再发 touch；
- 松开 E2 后 DAW 侧 touch 状态确实清除（在 DAW 的 MIDI monitor 里看 `0x68..0x6F` 的 off）。

## 9. 冻结与变更协议

- 本文件 = **契约 v1，已冻结**（Pass 6）。冻结范围：四个头文件的签名与字段、§1 常量表、§3 键位矩阵；
- 任何一方要改签名/字段，先在 §10 写一行「为什么 + 影响哪一侧」，另一侧确认后才动代码；
- 只改实现、不改签名 → 不需要通知；
- 文档改动本身直接提交，不必等（这是唯一不需要同步的文件）。

### 10. 变更记录

| 日期 | 版本 | 变更 |
| --- | --- | --- |
| 2026-12-01 | v1 起草（Pass 4） | 常量表、键位矩阵、四个头文件、probe 规格 |
| 2026-12-01 | v1 冻结（Pass 6） | LCD 改零拷贝整行缓冲；`mcu_in` 补 `id`/`lcd_*`；`daw_view` 改 `region_seq` + 顶层 `auto_mode`；`gesture` 补 `G_HOLD_BEGIN/END` 与显式状态；`E2` 长按改轨操作浮层；`WRITE` 运行时拒绝；自纠 LCD 字符顺序为正序（留 `lcd_reverse`） |
| 2026-12-01 | v1.1 实现补充（M1） | 见 §11 的六条；全部为**增量**，不改变任何既有签名 |
| 2026-12-01 | v1.2.1 交叉评审修复 | ①**自由转动不再污染按下计数**：`turns[]` 只在 `down[]` 为真时累加（原来转一格就让下一次 CLICK 被吞；桌面预览根本不发 `EV_KEY`，所以预览里「转选 MIX 后点不进去」）。CLICK/LONG 的吞没改为只看 `swallow[]` ②§11.2 第 3 条 |
| 2026-12-01 | v1.2 交叉评审修复 | ①**Touch 是保持型开关**：begin 只发一条 Note On、end 只发一条 Note Off（原来经 `send_switch` 连发 On+Off，DAW 看到的是「同一毫秒按下又松开」，自动化写不进去）②`daw_view.touch` 改用独立的 `DAW_TOUCH_STATE_*`（0/1/2），不再复用 `config.h` 的 `touch_mode`（ACTIVITY=0 会被当成「关」）③`WRITE` 在播放**或录音**时一律拒绝 ④新增 `daw_jog()` / `mcu_build_jog()`（`CC 0x3C` 相对） |

## 11. M1 实现补充（v1.1，增量，不改既有签名）

实现过程中撞到六件事，都按「不加语义就写不下去」处理，记录在此：

1. **电平表两种编码都要吃**：一种是「通道=strip，数据=电平」（`0xD2 0x0A`），另一种是「数据高半字节=strip」（`0xD0 0x25`）。
   二者**不会混淆**——纯电平只有 `0x00..0x0F`，所以 `>= 0x10` 必定是打包格式。
   `mcu_parse` 两种都接受并归一化 `strip`，`value` 保持原样；`daw` 内部取电平。probe 页 5 记录实际用哪种。
2. **`daw_config` 增加 `uint16_t unity_14bit`**：「0 dB」不能凭空算（各 DAW 推子曲线不同），只能给一个可标定的值，默认 12288。
3. **Touch 语义定死**：`DAW_TOUCH_ACTIVITY` = 转自动 touch + 按住转 = Clutch；`DAW_TOUCH_CLUTCH` = 只有按住转才 touch。
   （否则默认配置下 Clutch 永远进不去。）
4. **`daw_bank_offset()`**：DAW 从不告诉我们绝对轨号，只能记住「相对连接时移动了几个 bank」。
5. **翻 bank 立刻清空轨名并置 `bank_known = 0`**：宁可短暂显示空白，也不显示上一个 bank 的名字。
6. **包含路径**：设备构建把每个源文件所在目录都加进 include 搜索。因此 `src/app.cpp` 用 `#include "daw/daw.h"`，
   `daw.c` 用 `#include "../mcu/mcu.h"` 都能解析。`tools/bench/build.ps1` 已按同样规则生成 `-I`。

### 11.1 M1 收官（2026-12-01，可直接拿去汇报）

| 项 | 状态 |
| --- | --- |
| `src/mcu/`（mcu_map.h / mcu.h / mcu.c） | 完成，纯 C 无平台依赖 |
| `src/daw/`（config.h / store.h / store.c / gesture.h / gesture.c / daw.h / daw.c） | 完成 |
| `tools/tests/`（PC 单测，含两条 trace 回放） | **447 项断言，0 失败** |
| `tools/probe/` | 完成，设备包 **3,480 B**，桌面预览正常，**待装机** |
| `tools/linkcheck/` | 完成：把五个核心源文件链进 RV32 app，image **5,520 B** / bss **704 B** |
| `tools/bench/traces/` | Studio One / Cubase 两条夹具（各 188 / 111 条消息），注明为规范推导、非实录 |
| 端到端 | trace → mcu → daw → ui → 像素，bench 里跑通（末帧显示 `DRUMS / 8448 / LINK 1 / AUTO 4`） |
| 集成（antigravity） | `src/app.cpp` + `src/ui/` + `ui_font.h` 接入，五页三浮层，9 组 PNG 验收通过 |
| 设备包总重 | **22,956 B**（image 22,624 + bss 672 + state 88）= 22.4 KiB，512 KiB 里余约 489 KiB |
| 真机验证 | **未做** —— 盒子未连接。M0 probe 与 M2 全部验收项都挂在这一步 |

**M1 结论**：软件层面已完成并自洽（412→447 项断言、两条 DAW 风格 trace、桌面 bench 闭环、RV32 设备包 22.4 KiB）。
**风险仍然集中在硬件侧**：契约 §7 的六条未知（平台 CC/PC 映射、DAW 的 LED/自动化回传、LONG 是否补 CLICK、
EV_KEY 时序、电量表编码、BLE 带宽）一条都还没被真实设备证实，全部押在 M0 probe 上。

### 11.2 两条被交叉评审抓到的真 Bug（记录，避免同类再犯）

1. **保持型开关不能走「按键发送」**。`send_switch()` 的本义是「按一下」（Note On + Note Off），
   对 Fader Touch 这种「按下即保持到松手」的信号是灾难：DAW 收到的是同一毫秒的 On+Off，等于没碰。
   修复后由 `send_switch_state(note, down)` 单发一条。
2. **两个枚举不能共用数值**。`config.h` 的 `touch_mode`（0=activity）和 `daw_view.touch`（0=off）语义不同，
   直接赋值让 Activity 永远等于「关」。修复后 `daw_view.touch` 用独立的 `DAW_TOUCH_STATE_*`。

**测试为什么没抓到**：原来的断言是 `sent_has(0x90, 0x68, 0x7F)` —— 只检查「发出过」，不检查「发了几条」。
On+Off 连发时 On 确实在，所以通过。修复后改成 `sent_count_of(...) == 1` 并补了「不能同时出现 Off」的反向断言。
**教训：对成对/状态型信号，断言次数与配对，不要断言存在性。**

### 11.3 第三个 Bug：测试和被修对象是共犯

`gesture.c` 原来在 `RESONA_EVENT_TURN` 里**无条件**累加 `turns[enc]`，而 `CLICK` 用 `turns > 0` 判定吞没。
于是任何一次「没按住就转」都会让**下一次单击被静默吞掉**。桌面预览恰好不发 `EV_KEY`（只发 `EV_INPUT`），
所以预览里「转选 MIX → 点击进入」永远进不去。

**为什么测试没抓到**：旧测试里那条「R2: long after a turn is swallowed」之所以通过，正是因为它依赖了这个 Bug ——
它先转 E2（没有按下 E2）再发 LONG，靠 `turns[1] > 0` 才被吞。修好之后这条断言反而失败，逼着把测试改成真实手势
（按住 E2 → 转 → LONG）。**一条测试通过的路径，可能是在替 Bug 作证。**

修法：`turns[]` 只在 `down[]` 为真时累加；`CLICK`/`LONG` 的吞没只依据 `swallow[]`（它本来就只在自己按住时置位）。

**由此得到的测试缺口**（值得记住）：

| 手势 | 桌面预览（resona-lab app preview） | bench（tools/bench） | 真机 |
| --- | --- | --- | --- |
| 单击 / 转动 | 可以 | 可以 | 可以 |
| 长按 | 可以（发 LONG，不发 KEY） | 可以 | 可以 |
| **按住 + 转（Fine / Clutch）** | **不可能**（没有 EV_KEY） | **可以**（`--key`） | 可以 |
| 按住 A + 点 B（Solo） | 不可能 | 可以 | 可以 |

所以 Fine/Clutch/Solo 这类组合键，在 M2 之前只能在 bench 里验，不能只靠预览。bench 的写法：

```powershell
python tools/bench/bench.py --dll build/bench/app-host.dll --key 1 1 --turn 1 3 --key 1 0 --seconds 1.5 --png build/clutch.png
```
