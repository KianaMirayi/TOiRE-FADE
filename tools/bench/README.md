# DAW bench: run the App's code on the desktop with real MIDI

`resona-lab app preview` models the screen, the encoders and the settings, but it does not
touch MIDI: the host model answers `midi_send` with `RESONA_ERR_UNSUPPORTED` and has no way
to inject an incoming message. That is fine for drawing and useless for a MIDI controller.

This bench builds the same App sources natively (gcc, on this machine) against a *copy* of
the SDK's desktop platform model (`host/app_platform.c`, the exact model the preview helper
uses: same 32-slot queue, same 30 Hz `frame`, same argument checks), plus one change:

- `midi_send` goes to a real Windows MIDI OUT port (WinMM),
- an incoming MIDI IN port is queued as `RESONA_APP_EV_MIDI`, like the box does.

So the App can talk to a DAW through a loopback pair (loopMIDI or an IAC bus) while the
bench draws the 320x172 frame to a PNG. The device build is untouched: this only compiles a
DLL on the PC.

## Use

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Project ..\..                        # compile build/bench/app-host.dll
python bench.py --png frame.png                             # one frame, no MIDI ports
python bench.py --midi-out "loopMIDI Port 1" --midi-in "loopMIDI Port 2" --seconds 20
python bench.py --midi "f0 00 00 66 14 12 00 41 42 f7"     # a DAW message in
python bench.py --turn 1 3 --click 0                       # encoder gestures
```

`--trace in.jsonl` replays a recorded session (`{"t":12,"midi":"f0 ..."}`) in order;
`--trace-out` writes everything that came in and went out, which is what a protocol change
should be judged by.

## selftest

`selftest/` is a 60-line App whose only job is to prove the wiring: it echoes any message it
receives and sends a 14-bit fader move on every detent.

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Project selftest
python bench.py --dll selftest\build\bench\app-host.dll --midi "f0 00 00 66 14 12 00 41 f7" --turn 1 3
# OUT e0 30 40   <- the detent
# OUT f0 00 00 66 14 12 00 41 f7   <- the echo
```

## Text

The driver draws `ui->text` with the SDK's 5x7 face (`font/font5x7.inc`, copied next to the
DLL). That face has 54 glyphs: digits, `A-Z` and a few symbols, **no lowercase** — same as on
the Box. A track name with lowercase in it needs an App-owned font (`resona/font.h`).

## What it does not model

USB/BLE transport speed (a 3-byte message takes about 1 ms on the wire at 31.25 kbit/s),
the real 32-event queue *timing* (the model drains after every callback, the Box between
callbacks), and the 200 ms per-callback CPU budget (a PC is about 100x faster). Keep those
in the on-box checklist: `docs/design/pass1-architecture.md`.

The model copy lives in `build/bench/` and is regenerated from the pinned SDK on every
build, so an SDK update does not leave a stale fork behind.
