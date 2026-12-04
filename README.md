# TOiRE-FADE

Bidirectional **Mackie Control Universal (MCU)** & **PreSonus FaderPort 8 (FP8)** desktop DAW fader, transport, and automation controller for **Resona Box** (Box App `com.livtra.toire-fade`).

- **Author**: KianaMirayi
- **Target Hardware**: Resona Box (`320x172` RGB565 screen, dual push-encoders `SELECTOR` & `CUSTOMIZE`, RGB status LED, USB-MIDI / BLE-MIDI / UART-MIDI)
- **Tested DAWs**: **Fender Studio Pro (Studio One)** (`PreSonus -> FaderPort 8` native mode with full-project mouse track follow) and **Cubase** (`Mackie Control`), plus standard MCU-compatible DAWs.

---

## Highlights

- **Dual-Protocol Auto-Detection**: Automatically switches between **PreSonus FaderPort 8 Native Mode** (`F0 00 01 06 02`, displaying `FP8 LIVE` with 10-char track names, real global track numbers, and automatic mouse-selection bank follow across all tracks) and **Mackie Control Universal** (`F0 00 00 66`, displaying `MCU LIVE`).
- **Distraction-Free Single-Page Console**: Clean 3 dB calibrated studio fader ruler (`-oo` to `+9 dB`), studio green active adjustment feedback (red reserved strictly for `MUTE` / `REC` / `WRITE`), global track numbering (`#N` / `TRK N`), and live `MUTE` / `SOLO` / `LOOP` console indicators.
- **Ear-Safe Level Sync**: Syncs live fader dB from DAW LCD/scribble-strip SysEx (working around Resona Box firmware 1.05 USB-MIDI RX limitations) and never blinds-jumps unsynced tracks to `-144 dB` or `0 dB`.
- **Conflict-Free Mouse + Two-Knob Ergonomics**: Track selection belongs to the mouse in the DAW; both encoders stay dedicated to transport, Solo/Mute, Loop, and high-resolution fader control.

---

## Controls

| Encoder | Turn | Short Click | Long Press (~0.6 s) |
| --- | --- | --- | --- |
| **`E1` (`SELECTOR`)** | **Rewind (`0x5B`) / Fast-Forward (`0x5C`)** | Cycle **`SOLO → MUTE → NORMAL`** *(handles DAW implicit solo-mute safely)* | Toggle **Loop / Cycle (`0x56`)** |
| **`E2` (`CUSTOMIZE`)** | **14-bit Track Fader** *(4-tier velocity acceleration; `0.1 dB` step in `FINE` mode)* | **Play / Stop** *(0 ms latency)* | Toggle **`FINE` (`0.1 dB`)** precision mode |

---

## DAW Setup

### Fender Studio Pro / Studio One (Recommended: Full-Project Mouse Follow)
1. Open **Options → External Devices → Add → PreSonus → FaderPort 8**.
2. Set both **Receive From** and **Send To** to **`Resona Box`**.
3. Remove any duplicate `Resona Box` entries (e.g., `Mackie -> Control` or `New Keyboard`) so `FaderPort 8` has exclusive MIDI access.
4. Click any track in the project (Track 1, Track 9, Track 17, Track 20+...) — the Box automatically snaps to that track (`FP8 LIVE`).

### Cubase 12 / 13 / 14 (Recommended: Full-Project Mouse Follow via MIDI Remote)
Legacy Cubase `Mackie Control` locks to one 8-track bank and does not auto-bank on mouse clicks. Use the included **MIDI Remote** driver for instant unlimited-track mouse follow:
1. Download **`TOiRE-FADE-Cubase-MIDI-Remote.zip`** from the [GitHub Releases](https://github.com/KianaMirayi/TOiRE-FADE/releases) page (or open `tools/cubase/`), then double-click:
   - **Windows**: `install-windows.bat` (or run `powershell -ExecutionPolicy Bypass -File tools\cubase\install.ps1`)
   - **macOS**: `install-macos.command`
2. In Cubase, remove **`Resona Box`** from legacy **Studio → Studio Setup → Mackie Control** (to avoid port conflicts) and uncheck **`Resona Box`** under **MIDI Port Setup → In 'All MIDI Inputs'**.
3. Open **Studio → MIDI Remote Manager → Scripts**, click **Reload Scripts** (or restart Cubase) — **`LIVTRA / TOiRE_FADE`** auto-detects `Resona Box` and follows every mouse-selected track (Audio, Instrument, Group, FX, Master Bus) with exact 14-bit fader & live dB sync.

### Other MCU DAWs
1. Add a **Mackie Control** device and bind both **MIDI Input** and **MIDI Output** to **`Resona Box`**.
2. The Box automatically detects MCU traffic (`MCU LIVE`).

---

## Build, Test & Install

### Run Host Unit Tests (555 checks)
```powershell
powershell -ExecutionPolicy Bypass -File tools\tests\run.ps1
```

### Build Desktop WinMM Bench (for visual QA & loopback testing)
```powershell
powershell -ExecutionPolicy Bypass -File tools\bench\build.ps1
python tools\bench\bench.py --midi-out "TOiRE Out" --midi-in "TOiRE In" --seconds 60 --png frame.png
```

### Install on Resona Box
```powershell
resona-lab app install .
```

Restore factory UI anytime (presets and models remain intact):
```powershell
resona-lab app restore-factory
```

---

## Documentation
- [Architecture Overview](docs/design/pass1-architecture.md)
- [Keymap & Module Contracts](docs/design/keymap-and-contracts.md)
- [Resona Box Firmware 1.05 Known Issues](docs/firmware-1.05-issues.md)

## License
Released under the [MIT License](LICENSE).
