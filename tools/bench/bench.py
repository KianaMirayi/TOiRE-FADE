#!/usr/bin/env python3
"""Drive a Resona Box App on the desktop with real MIDI: the bench half of tools/bench.

The DLL comes from build.ps1: the App's own sources plus the SDK's desktop platform model,
with midi_send wired to WinMM and an entry point to deliver a message the way the Box does.
"""
import argparse, json, os, struct, sys, zlib
from ctypes import CDLL, CFUNCTYPE, POINTER, Structure, byref, c_char_p, c_int, c_int16, c_int32, c_uint16, c_uint32, c_void_p

W, H = 320, 172
HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_DLL = os.path.normpath(os.path.join(HERE, '..', '..', 'build', 'bench', 'app-host.dll'))

CLEAR = CFUNCTYPE(None, c_void_p, c_uint16)
RECT = CFUNCTYPE(None, c_void_p, c_int32, c_int32, c_int32, c_int32, c_uint16)
TEXT = CFUNCTYPE(None, c_void_p, c_int32, c_int32, c_uint32, c_uint16, c_char_p)
LINE = CFUNCTYPE(None, c_void_p, c_int32, c_int32, c_int32, c_int32, c_uint16)
ELL = CFUNCTYPE(None, c_void_p, c_int32, c_int32, c_int32, c_int32, c_uint16)
DOTS = CFUNCTYPE(None, c_void_p, c_int32, c_int32, c_int32, c_int32, c_int32, c_int32, c_uint32, c_uint32, c_uint32, c_uint16)
POLY = CFUNCTYPE(None, c_void_p, POINTER(c_int16), c_uint32, c_uint16)
DOTL = CFUNCTYPE(None, c_void_p, c_int32, c_int32, c_int32, c_int32, c_uint32, c_uint16)


class UI(Structure):
    _fields_ = [('width', c_uint16), ('height', c_uint16), ('ctx', c_void_p),
                ('clear', CLEAR), ('rect', RECT), ('text', TEXT), ('ext', c_uint32),
                ('line', LINE), ('ellipse', ELL), ('ellipse_fill', ELL), ('dots', DOTS),
                ('poly', POLY), ('poly_fill', POLY), ('dotline', DOTL)]


def write_png(path, fb):
    def rgb(c):
        return bytes(((c >> 11 & 31) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31))
    raw = b''.join(b'\x00' + b''.join(rgb(c) for c in fb[y * W:(y + 1) * W]) for y in range(H))
    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)
    head = struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', head) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def load_font(path):
    """The Box's 5x7 face, parsed from the SDK copy next to the DLL: {'A': [7 rows], ...}."""
    import re
    font = {}
    try:
        text = open(path, encoding='utf-8', errors='replace').read()
    except OSError:
        return font
    for ch, rows in re.findall(r"\{'(.)',\s*\{([^}]*)\}\}", text):
        values = [int(v, 16) for v in rows.split(',') if v.strip()]
        if len(values) == 7:
            font[ch] = values
    return font


class Bench:
    def __init__(self, dll):
        self.lib = CDLL(dll)
        self.font = load_font(os.path.join(os.path.dirname(os.path.abspath(dll)), 'font5x7.inc'))
        self.fb = (c_uint16 * (W * H))()
        self.texts = []
        self.ui = UI(W, H, None, CLEAR(self._clear), RECT(self._rect), TEXT(self._text), 0x31495552,
                     LINE(lambda *a: None), ELL(lambda *a: None), ELL(lambda *a: None),
                     DOTS(lambda *a: None), POLY(lambda *a: None), POLY(lambda *a: None),
                     DOTL(lambda *a: None))
        self.lib.resona_preview_init.argtypes = [POINTER(UI), POINTER(c_uint16)]
        self.lib.resona_preview_init.restype = c_int
        self.lib.resona_preview_step.argtypes = [c_uint32]
        self.lib.resona_preview_log.restype = c_char_p
        self.lib.resona_bench_midi.argtypes = [c_uint32, c_char_p, c_uint32]
        self.lib.resona_bench_key.argtypes = [c_uint32, c_uint32]
        self.lib.resona_bench_open.argtypes = [c_char_p, c_char_p]
        self.lib.resona_bench_pump.restype = c_int
        self.lib.resona_preview_input.argtypes = [c_uint32, c_uint32, c_int32]
        self.lib.resona_preview_rgb.argtypes = [c_char_p]

    def _clear(self, ctx, color):
        for i in range(W * H):
            self.fb[i] = color

    def _rect(self, ctx, x, y, w, h, color):
        for yy in range(max(0, y), min(H, y + h)):
            row = yy * W
            for xx in range(max(0, x), min(W, x + w)):
                self.fb[row + xx] = color

    def _text(self, ctx, x, y, scale, color, s):
        text = s.decode('utf-8', 'replace')
        self.texts.append((x, y, scale, text))
        if not self.font:
            return
        cx = x
        for ch in text:
            rows = self.font.get(ch) or self.font.get(' ')
            if rows:
                for row, bits in enumerate(rows):
                    for col in range(5):
                        if bits & (0x10 >> col):
                            for dy in range(scale):
                                for dx in range(scale):
                                    px, py2 = cx + col * scale + dx, y + row * scale + dy
                                    if 0 <= px < W and 0 <= py2 < H:
                                        self.fb[py2 * W + px] = color
            cx += 6 * scale

    def open_midi(self, out_name, in_name):
        return self.lib.resona_bench_open(out_name.encode(), in_name.encode())

    def init(self):
        return self.lib.resona_preview_init(byref(self.ui), self.fb)

    def step(self, ms):
        self.lib.resona_bench_pump()
        self.lib.resona_preview_step(ms)

    def midi(self, data):
        return self.lib.resona_bench_midi(0, bytes(data), len(data))

    def key(self, k, down):
        self.lib.resona_bench_key(k, 1 if down else 0)

    def turn(self, encoder, detents):
        self.lib.resona_preview_input(encoder, 1, int(detents))

    def click(self, encoder):
        self.lib.resona_preview_input(encoder, 2, 1)

    def long(self, encoder):
        self.lib.resona_preview_input(encoder, 3, 1)

    def rgb(self):
        buf = bytes(48)
        self.lib.resona_preview_rgb(buf)
        return list(buf)

    def log(self):
        return (self.lib.resona_preview_log() or b'').decode('utf-8', 'replace')


def parse_hex(s):
    return bytes(int(t, 16) for t in s.replace(',', ' ').split())


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dll', default=DEFAULT_DLL)
    ap.add_argument('--png', help='write the screen here when the run ends')
    ap.add_argument('--seconds', type=float, default=1.0, help='how long to run (33 ms frames)')
    ap.add_argument('--midi-out', default='', help='WinMM MIDI OUT port name (substring)')
    ap.add_argument('--midi-in', default='', help='WinMM MIDI IN port name (substring)')
    ap.add_argument('--midi', action='append', default=[], help='a message to deliver on entry, hex')
    ap.add_argument('--turn', nargs=2, action='append', default=[], metavar=('ENC', 'N'))
    ap.add_argument('--click', action='append', default=[], type=int, metavar='ENC')
    ap.add_argument('--key', nargs=2, action='append', default=[], metavar=('KEY', 'DOWN'))
    ap.add_argument('--trace', help='replay a JSONL trace: {"t":ms,"midi":"f0 ..."}')
    ap.add_argument('--trace-out', help='write what happened to this JSONL file')
    args = ap.parse_args(argv)

    b = Bench(args.dll)
    flags = b.open_midi(args.midi_out, args.midi_in)
    rc = b.init()
    if rc != 0:
        print('init failed: %d' % rc, file=sys.stderr)
        return 2
    state = 'out+in' if flags == 3 else 'out' if flags & 1 else 'in' if flags & 2 else 'none (outgoing is printed)'
    print('midi ports: %s' % state)

    script = []
    for enc, n in args.turn:
        script.append({'turn': [int(enc), int(n)]})
    for enc in args.click:
        script.append({'click': int(enc)})
    for k, d in args.key:
        script.append({'key': [int(k), int(d)]})
    for m in args.midi:
        script.append({'midi': m})
    if args.trace:
        script = [json.loads(line) for line in open(args.trace) if line.strip()]

    trace = []
    total_ms = int(args.seconds * 1000)
    t = 0
    for item in script:
        when = int(item.get('t', t))
        while t < when:
            b.step(min(33, when - t))
            t += min(33, when - t)
        if 'turn' in item:
            b.turn(item['turn'][0], item['turn'][1])
        elif 'click' in item:
            b.click(item['click'])
        elif 'key' in item:
            b.key(item['key'][0], item['key'][1])
        elif 'midi' in item:
            b.midi(parse_hex(item['midi']))
        trace.append(dict(item, at=t))
    while t < total_ms:
        b.step(min(33, total_ms - t))
        t += min(33, total_ms - t)

    print('log: %s' % b.log().strip().replace(chr(10), ' | '))
    print('rgb: %s' % b.rgb()[:3])
    if args.png:
        write_png(args.png, b.fb)
        print('png: %s' % args.png)
    if args.trace_out:
        with open(args.trace_out, 'w') as f:
            for row in trace:
                f.write(json.dumps(row) + chr(10))
        print('trace: %s' % args.trace_out)
    b.lib.resona_bench_close()
    return 0


if __name__ == '__main__':
    sys.exit(main())
