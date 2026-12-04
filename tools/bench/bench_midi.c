/* WinMM glue for the bench: MIDI out to a port, MIDI in queued for the App.
 * Desktop only; nothing here is compiled into the App. */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

static HMIDIOUT g_out;
static HMIDIIN g_in;
static int g_out_ok, g_in_ok;
static int g_sysex_unsupported = -1;

#define RING 64
static struct { uint16_t len; uint8_t data[256]; } g_ring[RING];
static volatile LONG g_head, g_tail;

static int find_device(int want_in, const char *match)
{
    UINT n = want_in ? midiInGetNumDevs() : midiOutGetNumDevs();
    for (UINT i = 0; i < n; ++i) {
        char name[64] = {0};
        if (want_in) {
            MIDIINCAPSA c; if (midiInGetDevCapsA(i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
            strncpy(name, c.szPname, sizeof name - 1);
        } else {
            MIDIOUTCAPSA c; if (midiOutGetDevCapsA(i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
            strncpy(name, c.szPname, sizeof name - 1);
        }
        fprintf(stderr, "bench midi %s %u: %s\n", want_in ? "in" : "out", i, name);
        if (match && *match) {
            if (strstr(name, match)) return (int)i;
        } else {
            return (int)i;
        }
    }
    return -1;
}

static void CALLBACK on_in(HMIDIIN h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    (void)h; (void)inst;
    const MIDIHDR *hdr = (const MIDIHDR *)(uintptr_t)p1;
    if (msg == MIM_DATA) {
        LONG next = (g_head + 1) % RING;
        if (next != g_tail) {
            uint8_t *d = g_ring[g_head].data;
            d[0] = (uint8_t)(p1 & 0xFF); d[1] = (uint8_t)((p1 >> 8) & 0xFF); d[2] = (uint8_t)((p1 >> 16) & 0xFF);
            g_ring[g_head].len = 3;
            g_head = next;
        }
    } else if (msg == MIM_LONGDATA && hdr && hdr->dwBytesRecorded) {
        LONG next = (g_head + 1) % RING;
        if (next != g_tail) {
            uint32_t n = hdr->dwBytesRecorded > 256 ? 256 : hdr->dwBytesRecorded;
            memcpy(g_ring[g_head].data, hdr->lpData, n);
            g_ring[g_head].len = (uint16_t)n;
            g_head = next;
        }
    }
    (void)p2;
}

/* Called once by bench.py before resona_preview_init. Empty strings disable that side. */
int bench_midi_open(const char *out_match, const char *in_match)
{
    if (out_match && *out_match) {
        int dev = find_device(0, out_match);
        if (dev >= 0 && midiOutOpen(&g_out, (UINT)dev, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) g_out_ok = 1;
    }
    if (in_match && *in_match) {
        int dev = find_device(1, in_match);
        if (dev >= 0 && midiInOpen(&g_in, (UINT)dev, (DWORD_PTR)on_in, 0, CALLBACK_FUNCTION) == MMSYSERR_NOERROR) g_in_ok = 1;
    }
    return (g_out_ok ? 1 : 0) | (g_in_ok ? 2 : 0);
}

int bench_midi_out(uint32_t port, const uint8_t *data, uint32_t n)
{
    (void)port;
    if (!g_out_ok) { /* no port: show the bytes so protocol work can still be checked */
        printf("OUT");
        for (uint32_t i = 0; i < n; ++i) printf(" %02x", data[i]);
        printf("\n"); fflush(stdout);
        return 0;
    }
    if (data[0] == 0xF0 && g_sysex_unsupported != 0) {
        MIDIHDR hdr;
        memset(&hdr, 0, sizeof hdr);
        hdr.lpData = (LPSTR)data;
        hdr.dwBufferLength = hdr.dwBytesRecorded = n;
        if (midiOutPrepareHeader(g_out, &hdr, sizeof hdr) == MMSYSERR_NOERROR) {
            MMRESULT rc = midiOutLongMsg(g_out, &hdr, sizeof hdr);
            midiOutUnprepareHeader(g_out, &hdr, sizeof hdr);
            if (rc == MMSYSERR_NOERROR) { g_sysex_unsupported = 0; return 0; }
        }
        g_sysex_unsupported = 1;
    }
    for (uint32_t i = 0; i + 3 <= n && i < 12; i += 3) {
        DWORD msg = (DWORD)data[i] | ((DWORD)data[i + 1] << 8) | ((DWORD)data[i + 2] << 16);
        midiOutShortMsg(g_out, msg);
    }
    return 0;
}

int bench_midi_in_poll(uint8_t *buf, uint32_t cap)
{
    if (g_tail == g_head) return 0;
    uint32_t n = g_ring[g_tail].len;
    if (n > cap) n = cap;
    memcpy(buf, g_ring[g_tail].data, n);
    g_tail = (g_tail + 1) % RING;
    return (int)n;
}

void bench_midi_close(void)
{
    if (g_out_ok) { midiOutReset(g_out); midiOutClose(g_out); g_out_ok = 0; }
    if (g_in_ok) { midiInReset(g_in); midiInClose(g_in); g_in_ok = 0; }
}
