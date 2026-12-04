# MCU traces

Two fixtures the bench and the tests replay:

| file | what it exercises |
| --- | --- |
| `studio_one.jsonl` | per-strip 7-character LCD segments, plain channel-pressure meters (`0xDn <level>`), automation LEDs answered, a whole row replaced on a project switch |
| `cubase.jsonl` | one 56-character LCD row, nibble-packed meters (`0xD0 <strip<<4 | level>`), a host that never echoes automation LEDs, clip then clear |

Each line is `{"t": ms, "midi": "f0 00 00 66 ..."}`; `tools/bench/bench.py --trace <file>` replays one
through a real build of the app, and `tools/tests` parses every message of both files.

**Provenance:** these are written from the MCU/Logic Control switch and LCD tables, not captured
from a running DAW — the box was not connected when they were made. When a DAW is available, capture
the real traffic (a MIDI monitor on the control-surface port, exported as hex) and replace the bodies;
keep the file names and the shape, and the tests keep working.

What the two files deliberately disagree about: meter encoding and LCD segmentation. Those are exactly
the two places where implementations differ, and `mcu_parse` accepts both forms of each.
