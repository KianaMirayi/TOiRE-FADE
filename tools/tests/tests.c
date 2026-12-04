/* tests.c -- PC unit tests for mcu/, daw/ (store, gesture, surface).
 *
 *   powershell -ExecutionPolicy Bypass -File tools/tests/run.ps1
 *
 * No framework: one binary, counters, exit code.  Everything here runs on the host with a
 * fake platform table, which is the whole point of keeping mcu/ and daw/ free of UI code.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <resona/platform.h>

#include "mcu.h"
#include "store.h"
#include "gesture.h"
#include "daw.h"
#include "ui.h"

static int g_failed;
static int g_checked;

#define CHECK(cond, what)                                                        \
    do {                                                                         \
        ++g_checked;                                                             \
        if (!(cond)) {                                                           \
            ++g_failed;                                                          \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, what);              \
        }                                                                        \
    } while (0)

/* ---- fake platform ------------------------------------------------------------------- */
#define SENT_MAX 256
static uint8_t g_sent[SENT_MAX][32];
static uint32_t g_sent_len[SENT_MAX];
static uint32_t g_sent_count;
static uint8_t g_store[4096];
static uint8_t g_store_fail;

static int fake_midi_send(uint32_t port, const uint8_t *data, uint32_t len)
{
    (void)port;
    if (len == 0 || len > 32 || g_sent_count >= SENT_MAX) {
        return RESONA_ERR_ARG;
    }
    memcpy(g_sent[g_sent_count], data, len);
    g_sent_len[g_sent_count] = len;
    ++g_sent_count;
    return RESONA_OK;
}

static int fake_store_read(uint32_t offset, void *dst, uint32_t len)
{
    if (g_store_fail) {
        return RESONA_ERR_STORAGE;
    }
    if (offset + len > sizeof g_store) {
        return RESONA_ERR_ARG;
    }
    memcpy(dst, g_store + offset, len);
    return RESONA_OK;
}

static int fake_store_write(uint32_t offset, const void *src, uint32_t len)
{
    if (offset + len > sizeof g_store) {
        return RESONA_ERR_ARG;
    }
    memcpy(g_store + offset, src, len);
    return RESONA_OK;
}

static resona_platform g_platform;
static resona_ui g_ui_canvas;
static uint16_t g_fb[320u * 172u];
static uint32_t g_present_full;
static uint32_t g_present_partial;
static uint32_t g_rect_calls;
static uint32_t g_rgb_calls;
static int32_t  g_last_present_x;
static int32_t  g_last_present_y;
static int32_t  g_last_present_w;
static int32_t  g_last_present_h;
static int32_t  g_clear_min_x_in_name_band;

static void ui_metrics_reset(void)
{
    g_present_full = 0u;
    g_present_partial = 0u;
    g_rect_calls = 0u;
    g_rgb_calls = 0u;
    g_last_present_x = 0;
    g_last_present_y = 0;
    g_last_present_w = 0;
    g_last_present_h = 0;
    g_clear_min_x_in_name_band = 320;
}

static int fake_format(char *out, uint32_t cap, const char *fmt, ...)
{
    va_list ap;
    int r;

    if (!out || cap == 0u) {
        return 0;
    }
    va_start(ap, fmt);
    r = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return r;
}

static void fake_ui_clear(void *ctx, uint16_t color)
{
    (void)ctx;
    (void)color;
    ++g_rect_calls;
}

static void fake_ui_rect(void *ctx, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color)
{
    (void)ctx;
    ++g_rect_calls;
    if (color == 0x0841u && y >= 22 && y <= 46 && w >= 64 && h >= 18) {
        if (x < g_clear_min_x_in_name_band) {
            g_clear_min_x_in_name_band = x;
        }
    }
}

static void fake_ui_text(void *ctx, int32_t x, int32_t y, uint32_t scale, uint16_t color,
                         const char *s)
{
    (void)ctx;
    (void)x;
    (void)y;
    (void)scale;
    (void)color;
    (void)s;
}

static resona_ui *fake_screen_begin(uint16_t **pixels, uint32_t *stride_px)
{
    if (pixels) {
        *pixels = g_fb;
    }
    if (stride_px) {
        *stride_px = 320u;
    }
    return &g_ui_canvas;
}

static void fake_screen_present(int32_t x, int32_t y, int32_t w, int32_t h)
{
    g_last_present_x = x;
    g_last_present_y = y;
    g_last_present_w = w;
    g_last_present_h = h;
    if (x == 0 && y == 0 && w == 320 && h == 172) {
        ++g_present_full;
    } else {
        ++g_present_partial;
    }
}

static int fake_rgb_set(const resona_rgb_config *cfg)
{
    (void)cfg;
    ++g_rgb_calls;
    return RESONA_OK;
}

static const resona_platform *fake_platform(void)
{
    memset(&g_platform, 0, sizeof g_platform);
    memset(&g_ui_canvas, 0, sizeof g_ui_canvas);
    g_ui_canvas.width = 320u;
    g_ui_canvas.height = 172u;
    g_ui_canvas.clear = fake_ui_clear;
    g_ui_canvas.rect = fake_ui_rect;
    g_ui_canvas.text = fake_ui_text;

    g_platform.version = RESONA_PLATFORM_VERSION;
    g_platform.size = (uint32_t)sizeof g_platform;
    g_platform.midi_send = fake_midi_send;
    g_platform.app_store_read = fake_store_read;
    g_platform.app_store_write = fake_store_write;
    g_platform.format = fake_format;
    g_platform.screen_begin = fake_screen_begin;
    g_platform.screen_present = fake_screen_present;
    g_platform.rgb_set = fake_rgb_set;
    return &g_platform;
}

static void sent_reset(void)
{
    g_sent_count = 0;
}

static int sent_has(uint8_t a, uint8_t b, uint8_t c)
{
    uint32_t i;
    for (i = 0; i < g_sent_count; ++i) {
        if (g_sent_len[i] == 3 && g_sent[i][0] == a && g_sent[i][1] == b && g_sent[i][2] == c) {
            return 1;
        }
    }
    return 0;
}

static int sent_count_of(uint8_t a, uint8_t b, uint8_t c)
{
    uint32_t i;
    int n = 0;
    for (i = 0; i < g_sent_count; ++i) {
        if (g_sent_len[i] == 3 && g_sent[i][0] == a && g_sent[i][1] == b && g_sent[i][2] == c) {
            ++n;
        }
    }
    return n;
}

static void feed_midi(resona_app_event *ev, const uint8_t *data, uint32_t len, uint32_t t)
{
    memset(ev, 0, sizeof *ev);
    ev->kind = RESONA_APP_EV_MIDI;
    ev->time_ms = t;
    ev->u.midi.port = RESONA_MIDI_USB;
    ev->u.midi.len = len;
    ev->u.midi.data = data;
    daw_event(ev);
}

static void feed_key(resona_app_event *ev, uint32_t key, uint32_t down, uint32_t t)
{
    memset(ev, 0, sizeof *ev);
    ev->kind = RESONA_APP_EV_KEY;
    ev->time_ms = t;
    ev->u.key.key = key;
    ev->u.key.down = down;
    daw_event(ev);
}

/* ---- mcu ------------------------------------------------------------------------------ */
static void test_mcu(void)
{
    mcu_in m;
    uint8_t buf[3];
    const uint8_t pb[3] = {0xE3, 0x00, 0x40};
    const uint8_t meter[2] = {0xD2, 0x0A};
    const uint8_t meter_packed[2] = {0xD0, 0x25};
    const uint8_t led_on[3] = {0x90, 0x10, 0x7F};
    const uint8_t led_off[3] = {0x80, 0x11, 0x40};
    const uint8_t lcd[] = {0xF0, 0x00, 0x00, 0x66, 0x14, 0x12, 0x07, 'A', 'B', 'C', 0xF7};
    const uint8_t ring[3] = {0xB0, 0x33, 0x2D};

    printf("mcu\n");
    CHECK(mcu_parse(pb, 3, &m) == 1 && m.kind == MCU_IN_FADER && m.strip == 3 && m.fader == 8192,
          "pitch bend -> fader 3 = 8192");
    CHECK(mcu_parse(meter, 2, &m) == 1 && m.kind == MCU_IN_METER && m.strip == 2 &&
              (m.value & 0x0F) == 10,
          "channel pressure -> meter strip 2 level 10");
    CHECK(mcu_parse(meter_packed, 2, &m) == 1 && m.kind == MCU_IN_METER && m.strip == 2 &&
              (m.value & 0x0F) == 5,
          "nibble-packed meter -> strip 2 level 5");
    CHECK(mcu_parse(led_on, 3, &m) == 1 && m.kind == MCU_IN_LED && m.id == 0x10 &&
              m.strip == 0 && m.value == 0x7F,
          "note on 0x10 -> mute LED of strip 0");
    CHECK(mcu_parse(led_off, 3, &m) == 1 && m.value == 0, "note off -> LED off");
    CHECK(mcu_parse(lcd, sizeof lcd, &m) == 1 && m.kind == MCU_IN_LCD && m.lcd_pos == 7 &&
              m.lcd_len == 3 && m.lcd[0] == 'A',
          "lcd sysex -> pos/len/pointer");
    CHECK(mcu_parse(ring, 3, &m) == 1 && m.kind == MCU_IN_VPOT_RING && m.strip == 3 &&
              m.value == 0x2D,
          "cc 0x30..0x37 -> vpot ring");
    CHECK(mcu_parse((const uint8_t *)"\xF0\x7D\x4E\x43\x10\xF7", 6, &m) == 0,
          "platform reserved sysex is ignored");

    CHECK(mcu_build_fader(2, 8192, buf) == 3 && buf[0] == 0xE2 && buf[1] == 0x00 && buf[2] == 0x40,
          "build fader");
    CHECK(mcu_build_vpot(0, 3, buf) == 3 && buf[0] == 0xB0 && buf[1] == 0x10 && buf[2] == 3,
          "vpot clockwise");
    CHECK(mcu_build_vpot(0, -3, buf) == 3 && buf[2] == (0x40 | 3), "vpot counter-clockwise");
    CHECK(mcu_build_vpot(0, 0, buf) == 0, "vpot zero sends nothing");
    CHECK(mcu_build_switch(MCU_PLAY, 1, buf) == 3 && buf[1] == MCU_PLAY && buf[2] == 0x7F,
          "build switch");
    CHECK(mcu_build_jog(5, buf) == 3 && buf[0] == 0xB0 && buf[1] == MCU_CC_JOG && buf[2] == 5,
          "build jog");
    CHECK(mcu_build_jog(0, buf) == 0, "jog zero sends nothing");

    /* Audit P1-6: LCD SysEx boundary cases (near end, out-of-range offset, empty payload). */
    {
        uint8_t lcd_tail[64];
        const uint8_t lcd_oob[] = {0xF0, 0x00, 0x00, 0x66, 0x14, 0x12, 200u, 'X', 0xF7};
        const uint8_t lcd_empty[] = {0xF0, 0x00, 0x00, 0x66, 0x14, 0x12, 0x00, 0xF7};
        uint32_t i;
        lcd_tail[0] = 0xF0; lcd_tail[1] = 0x00; lcd_tail[2] = 0x00;
        lcd_tail[3] = 0x66; lcd_tail[4] = 0x14; lcd_tail[5] = 0x12; lcd_tail[6] = 100u;
        for (i = 0u; i < 56u; ++i) {
            lcd_tail[7u + i] = 'Z';
        }
        lcd_tail[63] = 0xF7;
        CHECK(mcu_parse(lcd_tail, 64u, &m) == 1 && m.kind == MCU_IN_LCD && m.lcd_pos == 100u && m.lcd_len == 56u,
              "LCD near-end SysEx (pos=100, len=56) parses without overflow");
        CHECK(mcu_parse(lcd_oob, (uint32_t)sizeof lcd_oob, &m) == 1 && m.lcd_pos == 200u,
              "LCD pos=200 parses safely (clamped by daw apply_lcd)");
        CHECK(mcu_parse(lcd_empty, (uint32_t)sizeof lcd_empty, &m) == 0,
              "LCD len=8 (0 chars) is safely rejected");
    }
}

/* ---- store ---------------------------------------------------------------------------- */
static void test_store(void)
{
    daw_config a;
    daw_config b;
    int i;

    printf("store\n");
    memset(g_store, 0, sizeof g_store);
    daw_config_defaults(&a);
    CHECK(daw_store_load(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP, &b) == -1,
          "empty store -> load fails");

    a.touch_hold_ms = 350;
    a.coalesce_ms = 8;
    for (i = 0; i < 20; ++i) {
        a.lcd_reverse = (uint8_t)(i & 1);
        a.unity_14bit = (uint16_t)(12000 + i);
        CHECK(daw_store_save(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP, &a) == 0,
              "save succeeds");
        CHECK(daw_store_load(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP, &b) == 0,
              "load succeeds");
        CHECK(b.touch_hold_ms == a.touch_hold_ms && b.unity_14bit == a.unity_14bit &&
                  b.lcd_reverse == a.lcd_reverse,
              "round trip keeps the config");
    }
    g_store[DAW_STORE_OFFSET] ^= 0xFF; /* break the magic */
    CHECK(daw_store_load(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP, &b) == -1,
          "foreign magic -> load fails");
    g_store[DAW_STORE_OFFSET] ^= 0xFF;
    g_store[DAW_STORE_OFFSET + 12] ^= 0xFF; /* payload crc byte */
    CHECK(daw_store_load(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP, &b) == -1,
          "corrupt payload -> load fails");
}

/* ---- gesture -------------------------------------------------------------------------- */
static void test_gesture(void)
{
    gesture_state gs;
    gesture g;
    resona_app_event ev;

    printf("gesture\n");
    memset(&ev, 0, sizeof ev);
    gesture_reset(&gs);

    memset(&ev, 0, sizeof ev);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 0;
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_CLICK && g.encoder == 0,
          "plain click -> G_CLICK");

    /* A free turn must not eat the next click. The desktop preview sends turns without any
     * EV_KEY at all, and real turns between clicks must behave the same. */
    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 0;
    ev.u.input.kind = RESONA_EVENT_TURN;
    ev.u.input.value = 1;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_TURN && g.held == 0,
          "a free turn is a plain turn");
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_CLICK,
          "a free turn does not swallow the next click");

    /* And nothing leaks from that turn into a later press. */
    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 0;
    ev.u.input.kind = RESONA_EVENT_TURN;
    ev.u.input.value = 4;
    gesture_feed(&gs, &ev, &g);
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 0;
    ev.u.key.down = 1;
    gesture_feed(&gs, &ev, &g);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_CLICK,
          "a press after a free turn still clicks");

    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 0;
    ev.u.key.down = 1;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_HOLD_BEGIN, "press -> G_HOLD_BEGIN");
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 0;
    ev.u.input.kind = RESONA_EVENT_TURN;
    ev.u.input.value = 2;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_HOLD_TURN && g.value == 2,
          "turn while held -> G_HOLD_TURN");
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 0, "R1: the click of a turned press is swallowed");
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 0;
    ev.u.key.down = 0;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_HOLD_END, "release -> G_HOLD_END");

    /* R3 + R2 on a real gesture: hold E1, hold E2, turn E2 (a held turn), then LONG. */
    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 0;
    ev.u.key.down = 1;
    gesture_feed(&gs, &ev, &g);
    ev.u.key.key = 1;
    gesture_feed(&gs, &ev, &g);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 1;
    ev.u.input.kind = RESONA_EVENT_TURN;
    ev.u.input.value = 1;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_HOLD_TURN && g.encoder == 1 &&
              g.held == 1,
          "R3: turning the other knob reports the held modifier");
    ev.u.input.kind = RESONA_EVENT_LONG;
    CHECK(gesture_feed(&gs, &ev, &g) == 0, "R2: long after a turn is swallowed");

    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 1;
    ev.u.input.kind = RESONA_EVENT_LONG;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_LONG && g.encoder == 1,
          "quiet long press -> G_LONG");

    /* A LONG with no EV_KEY behind it still counts: the desktop preview cannot send keys,
     * and swallowing it there would make long-press pages impossible to try. */
    gesture_reset(&gs);
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_LONG,
          "long press without a key event is kept (preview path)");

    /* Hold E1 + Click E2 must swallow E1's own release click/long so letting go never
     * fires a stray E1 action (fixes Solo/Mute combo bleed). */
    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 0;
    ev.u.key.down = 1;
    gesture_feed(&gs, &ev, &g);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 1;
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_CLICK && g.encoder == 1 && g.held == 1,
          "hold E1 + click E2 emits held click");
    ev.u.input.input = 0;
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 0, "releasing E1 after combo click swallows stray E1 click");

    /* Hold E2 + Turn E1 emits held turn on E1 (rewind/forward) and swallows E2's click. */
    gesture_reset(&gs);
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 1;
    ev.u.key.down = 1;
    gesture_feed(&gs, &ev, &g);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 0;
    ev.u.input.kind = RESONA_EVENT_TURN;
    ev.u.input.value = -1;
    CHECK(gesture_feed(&gs, &ev, &g) == 1 && g.kind == G_TURN && g.encoder == 0 &&
              g.held == 1 && g.value == -1,
          "hold E2 + turn E1 emits held turn for rewind");
    ev.u.input.input = 1;
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 0, "releasing E2 after rewind swallows stray play/stop click");

    /* Footswitches / keys >= 2 must be ignored instead of aliasing onto E1/E2 via (& 1u). */
    gesture_reset(&gs);
    memset(&ev, 0, sizeof ev);
    ev.kind = RESONA_APP_EV_KEY;
    ev.u.key.key = 2u;
    ev.u.key.down = 1u;
    CHECK(gesture_feed(&gs, &ev, &g) == 0 && gs.down[0] == 0u && gs.down[1] == 0u,
          "footswitch EV_KEY key=2 is ignored and does not alias E1");
    memset(&ev, 0, sizeof ev);
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = 2u;
    ev.u.input.kind = RESONA_EVENT_CLICK;
    CHECK(gesture_feed(&gs, &ev, &g) == 0,
          "footswitch EV_INPUT input=2 is ignored and does not alias E1");
}

/* ---- audit regressions (P0/P1/P2) ----------------------------------------------------- */
static void test_audit_regressions(void)
{
    resona_app_event ev;
    const uint8_t alive[3] = {0x90, MCU_SELECT_BASE, 0x7F};
    const uint8_t solo_on[3] = {0x90, MCU_SOLO_BASE, 0x7F};
    const uint8_t clip_m[2] = {0xD0, MCU_METER_CLIP};

    printf("audit regressions\n");

    /* P0-1: uint32_t now_ms wrap-around across 0xFFFFFFFF for all timers. */
    {
        static const uint32_t kStarts[2] = {0xFFFFFFC0u, 0xFFFFFFFEu};
        uint32_t idx;
        for (idx = 0u; idx < 2u; ++idx) {
            uint32_t base = kStarts[idx];
            daw_init(fake_platform(), 0, 0);
            feed_midi(&ev, alive, 3u, base);
            sent_reset();

            /* Rewind 55 ms */
            daw_rewind(-1);
            CHECK(sent_has(0x90, MCU_REWIND, 0x7F), "wrap: rewind engages");
            sent_reset();
            daw_frame(1);
            CHECK(!sent_has(0x90, MCU_REWIND, 0x00), "wrap: rewind does not release at +1 ms");
            daw_frame(54);
            CHECK(sent_has(0x90, MCU_REWIND, 0x00), "wrap: rewind releases at +55 ms");

            /* Select 120 ms + Probe 65 ms */
            daw_init(fake_platform(), 0, 0);
            feed_midi(&ev, alive, 3u, base);
            sent_reset();
            daw_select_strip(2u);
            daw_frame(1);
            CHECK(!sent_has(0x90, (uint8_t)(MCU_SELECT_BASE + 2u), 0x7F),
                  "wrap: select does not fire at +1 ms");
            daw_frame(119);
            CHECK(sent_has(0x90, (uint8_t)(MCU_SELECT_BASE + 2u), 0x7F),
                  "wrap: select fires at +120 ms");
            CHECK(sent_has(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 2u), 0x7F),
                  "wrap: select starts 65 ms probe");
            sent_reset();
            daw_frame(1);
            CHECK(!sent_has(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 2u), 0x00),
                  "wrap: probe does not end at +1 ms");
            daw_frame(64);
            CHECK(sent_has(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 2u), 0x00),
                  "wrap: probe ends cleanly at +65 ms");

            /* Clip 1000 ms */
            daw_init(fake_platform(), 0, 0);
            feed_midi(&ev, clip_m, 2u, base);
            CHECK((daw_view_get()->strip[0].flags & DAW_CLIP) != 0u, "wrap: clip latched");
            daw_frame(1);
            CHECK((daw_view_get()->strip[0].flags & DAW_CLIP) != 0u, "wrap: clip holds at +1 ms");
            daw_frame(999);
            CHECK((daw_view_get()->strip[0].flags & DAW_CLIP) == 0u, "wrap: clip clears at +1000 ms");

            /* SOLO -> MUTE 85 ms */
            daw_init(fake_platform(), 0, 0);
            feed_midi(&ev, solo_on, 3u, base);
            sent_reset();
            daw_cycle_solo_mute();
            CHECK(sent_has(0x90, MCU_SOLO_BASE, 0x7F), "wrap: SOLO->MUTE clears SOLO");
            sent_reset();
            daw_frame(1);
            CHECK(!sent_has(0x90, MCU_MUTE_BASE, 0x7F), "wrap: pending_mute does not fire at +1 ms");
            daw_frame(84);
            CHECK(sent_has(0x90, MCU_MUTE_BASE, 0x7F), "wrap: pending_mute fires at +85 ms");

            /* Fader sync 50 ms guard */
            daw_init(fake_platform(), 0, 0);
            feed_midi(&ev, alive, 3u, base);
            sent_reset();
            daw_fader_turn(1, 0);
            CHECK((daw_view_get()->strip[0].flags & DAW_FADER_KNOWN) == 0u,
                  "wrap: fader sync arms 50 ms probe");
            daw_frame(1);
            daw_fader_turn(1, 0);
            CHECK((daw_view_get()->strip[0].flags & DAW_FADER_KNOWN) == 0u,
                  "wrap: fader sync still waiting at +1 ms");
            daw_frame(49);
            daw_fader_turn(1, 0);
            CHECK((daw_view_get()->strip[0].flags & DAW_FADER_KNOWN) != 0u,
                  "wrap: fader sync unlocks cleanly at +50 ms");
        }
    }

    /* P1-1: Rapid double-click E1 within 85 ms settles to NORMAL instead of re-entering SOLO. */
    {
        daw_init(fake_platform(), 0, 0);
        feed_midi(&ev, solo_on, 3u, 1000u);
        sent_reset();
        daw_cycle_solo_mute();
        CHECK(sent_has(0x90, MCU_SOLO_BASE, 0x7F), "double-click E1: click 1 clears SOLO");
        sent_reset();
        daw_frame(40);
        daw_cycle_solo_mute();
        CHECK(g_sent_count == 0u, "double-click E1: click 2 cancels pending MUTE without re-sending SOLO");
        daw_frame(200);
        CHECK(g_sent_count == 0u, "double-click E1: no deferred MUTE sent after cancellation");
        CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == 0u,
              "double-click E1: final state is NORMAL");
    }

    /* P1-2: USB disconnect & Go-Offline drop all pending timers and never send stale MIDI. */
    {
        const uint8_t offline[] = {0xF0, 0x00, 0x00, 0x66, 0x14, 0x0F, 0x7F, 0xF7};
        /* Case A: USB disconnect */
        daw_init(fake_platform(), 0, 0);
        feed_midi(&ev, solo_on, 3u, 2000u);
        daw_cycle_solo_mute(); /* arms pending_mute */
        daw_rewind(-1);        /* arms rew_note */
        daw_select_strip(1u);  /* arms select_pending */
        sent_reset();
        memset(&ev, 0, sizeof ev);
        ev.kind = RESONA_APP_EV_CHANGED;
        ev.time_ms = 2010u;
        ev.u.changed.what = RESONA_CHANGED_USB;
        ev.u.changed.index = 0u;
        daw_event(&ev);
        daw_frame(250);
        CHECK(g_sent_count == 0u, "USB disconnect: zero stale MIDI sent after disconnect");
        CHECK((daw_view_get()->strip[0].flags & DAW_MUTE) == 0u,
              "USB disconnect: no fake DAW_MUTE flag set");
        CHECK(daw_view_get()->link == DAW_LINK_NO_HOST, "USB disconnect: link is NO_HOST");

        /* Case B: Go-Offline SysEx */
        daw_init(fake_platform(), 0, 0);
        feed_midi(&ev, solo_on, 3u, 3000u);
        daw_fader_turn(1, 0);  /* arms probe */
        daw_cycle_solo_mute(); /* arms pending_mute */
        sent_reset();
        feed_midi(&ev, offline, (uint32_t)sizeof offline, 3010u);
        daw_frame(250);
        CHECK(g_sent_count == 0u, "Go-Offline: zero stale MIDI sent after offline");
        CHECK((daw_view_get()->strip[0].flags & DAW_MUTE) == 0u,
              "Go-Offline: no fake DAW_MUTE flag set");
    }

    /* P1-3 & P1-6: Fast-path dirty region isolation + UI partial present + non-dB filtering. */
    {
        ui_state ui;
        const uint8_t pb0[3] = {0xE0, 0x00, 0x40};
        const uint8_t fp8_name9[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x00, 0x00,
            'V', 'o', 'c', 'a', 'l', 'L', 'e', 'a', 'd', 0xF7 /* 9 chars at 3x scale -> x=172 */
        };
        const uint8_t fp8_pan[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, 'L', '5', '0', 0xF7
        };
        const uint8_t fp8_ver[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, '1', '.', '2', '.', '3', 0xF7
        };
        const uint8_t fp8_huge[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, '-', '1', '5', '0', '0', 0xF7
        };
        const uint8_t fp8_plus12[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, '+', '1', '2', '.', '0', 0xF7
        };
        const uint8_t fp8_negoo[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, '-', 'o', 'o', 0xF7
        };
        uint16_t before_strips;
        uint16_t before_fader;
        uint16_t saved_fader;
        int step;

        daw_init(fake_platform(), 0, 0);
        CHECK(ui_init(&ui, fake_platform()) == RESONA_OK, "ui_init succeeds");
        feed_midi(&ev, fp8_name9, (uint32_t)sizeof fp8_name9, 4000u);
        feed_midi(&ev, pb0, 3u, 4001u);

        /* Reject Pan "L50", timecode "1.2.3", out-of-range "-1500"; accept "+12.0" and "-oo". */
        saved_fader = daw_view_get()->strip[0].fader;
        feed_midi(&ev, fp8_pan, (uint32_t)sizeof fp8_pan, 4002u);
        CHECK(daw_view_get()->strip[0].fader == saved_fader, "parse_db: rejects Pan L50");
        feed_midi(&ev, fp8_ver, (uint32_t)sizeof fp8_ver, 4003u);
        CHECK(daw_view_get()->strip[0].fader == saved_fader, "parse_db: rejects 1.2.3");
        feed_midi(&ev, fp8_huge, (uint32_t)sizeof fp8_huge, 4004u);
        CHECK(daw_view_get()->strip[0].fader == saved_fader, "parse_db: rejects -1500");
        feed_midi(&ev, fp8_plus12, (uint32_t)sizeof fp8_plus12, 4005u);
        CHECK(daw_view_get()->strip[0].fader == 16383u, "parse_db: accepts +12.0 (clamped to max)");
        feed_midi(&ev, fp8_negoo, (uint32_t)sizeof fp8_negoo, 4006u);
        CHECK(daw_view_get()->strip[0].fader == 0u, "parse_db: accepts -oo -> 0");

        /* Restore mid-scale fader and verify dirty regions & UI partial-rect fast path. */
        feed_midi(&ev, pb0, 3u, 4010u);
        ui_metrics_reset();
        ui_frame(&ui, 16u);
        CHECK(g_present_full == 1u && g_present_partial == 0u, "UI initial frame is full present");

        /* First fader turn enters ACTIVE touch (bumps STATUS + FADER -> 1 full frame). */
        daw_fader_turn(1, 0);
        ui_frame(&ui, 16u);
        ui_metrics_reset();

        /* Subsequent fader turns while ACTIVE must bump ONLY FADER (never STRIPS) and hit fast path. */
        before_strips = daw_view_get()->region_seq[DAW_REGION_STRIPS];
        before_fader  = daw_view_get()->region_seq[DAW_REGION_FADER];
        for (step = 0; step < 8; ++step) {
            daw_frame(40u);
            daw_fader_turn(1, 0);
            ui_frame(&ui, 40u);
        }
        CHECK(daw_view_get()->region_seq[DAW_REGION_FADER] > before_fader,
              "fast path: fader turns bump DAW_REGION_FADER");
        CHECK(daw_view_get()->region_seq[DAW_REGION_STRIPS] == before_strips,
              "fast path: fader turns do NOT bump DAW_REGION_STRIPS");
        CHECK(g_present_partial == 8u && g_present_full == 0u,
              "fast path: all 8 fader updates use partial screen_present");
        CHECK(g_clear_min_x_in_name_band >= 186,
              "fast path: clear rect x >= 186 never clips 9-char 3x track name");
    }

    /* Cubase MIDI Remote bridge: 0x14 exact 14-bit SysEx fader + line 3 exact dB string. */
    {
        const uint8_t sysex_fader[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x14, 0x00, 0x00, 0x65, 0xF7 /* 12928 (Cubase 0.0 dB) */
        };
        const uint8_t sysex_db3[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x03, 0x00, '0', '.', '0', ' ', 'd', 'B', 0xF7
        };
        daw_init(fake_platform(), 0, 0);
        feed_midi(&ev, sysex_fader, (uint32_t)sizeof sysex_fader, 6000u);
        CHECK((daw_view_get()->strip[0].flags & DAW_FADER_KNOWN) != 0u,
              "Cubase bridge 0x14 SysEx marks fader synced");
        CHECK(daw_view_get()->strip[0].fader == 12928u,
              "Cubase bridge 0x14 SysEx adopts exact 14-bit value");
        feed_midi(&ev, sysex_db3, (uint32_t)sizeof sysex_db3, 6001u);
        CHECK(strcmp(daw_view_get()->strip[0].value, "0.0 dB") == 0,
              "Cubase bridge line 3 sets exact host dB string");
        CHECK(daw_view_get()->strip[0].fader == 12928u,
              "Cubase bridge line 3 preserves exact 14-bit fader value");
    }

    /* Footswitch EV_KEY key=2 in daw_event must not set fine_active. */
    {
        daw_init(fake_platform(), 0, 0);
        feed_key(&ev, 2u, 1u, 5000u);
        CHECK(daw_view_get()->fine_active == 0u, "daw_event ignores footswitch key=2");
    }
}

/* ---- daw surface ---------------------------------------------------------------------- */
static char *lcd_msg(uint8_t *buf, uint8_t pos, const char *text, uint8_t n)
{
    uint8_t i;
    buf[0] = 0xF0;
    buf[1] = 0x00;
    buf[2] = 0x00;
    buf[3] = 0x66;
    buf[4] = 0x14;
    buf[5] = 0x12;
    buf[6] = pos;
    for (i = 0; i < n; ++i) {
        buf[7 + i] = (uint8_t)text[i];
    }
    buf[7 + n] = 0xF7;
    return (char *)buf;
}

static void test_daw(void)
{
    resona_app_event ev;
    const daw_view *v;
    uint8_t msg[64];
    uint8_t fader[3];
    uint8_t play[3] = {0x90, MCU_PLAY, 0x7F};
    uint8_t stop[3] = {0x90, MCU_PLAY, 0x00};
    uint8_t mute_led[3] = {0x90, MCU_MUTE_BASE, 0x7F};
    uint8_t meter[2];
    uint32_t t = 0;

    printf("daw surface\n");
    memset(g_store, 0, sizeof g_store);
    daw_init(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP);
    v = daw_view_get();
    CHECK(v->link == DAW_LINK_NONE, "no host yet");
    CHECK(v->focused == 0 && v->touch == 0, "starts on strip 0, not touching");

    /* Track names arrive as one LCD message for the whole upper row. */
    lcd_msg(msg, 0, "KICKIN BASS   PAD     LEAD  VOX   FX    BUS   MSTR  ", 56);
    feed_midi(&ev, msg, 7 + 56 + 1, t);
    CHECK(strncmp(v->strip[0].name, "KICKIN ", 7) == 0, "strip 0 name from LCD");
    CHECK(strncmp(v->strip[1].name, "BASS   ", 7) == 0, "strip 1 name from LCD");
    CHECK(v->bank_known == 1, "bank known after LCD");
    CHECK(v->link == DAW_LINK_OK, "host is alive");

    /* A cross-boundary update must not be dropped. */
    lcd_msg(msg, 53, "9ABCDEFG", 8);
    feed_midi(&ev, msg, 7 + 8 + 1, t);
    CHECK(v->lcd_row[0][53] == '9' && v->lcd_row[0][55] == 'B',
          "partial LCD keeps its offsets");
    CHECK(v->lcd_row[1][0] == 'C', "a segment that crosses the row boundary spills over");

    /* LCD row 1 dB text syncs 14-bit fader even when Pitch Bend RX is unavailable, while
     * Pan strings like "<C>" or "L50" must never be misparsed as volume dB. */
    {
        uint8_t lcd_pan[64];
        uint8_t lcd_db[64];
        lcd_msg(lcd_pan, 56 + 7, "<C> L50", 7);
        feed_midi(&ev, lcd_pan, 7 + 7 + 1, t);
        CHECK((daw_view_get()->strip[1].flags & DAW_FADER_KNOWN) == 0, "Pan text never spoofs fader sync");
        lcd_msg(lcd_db, 56 + 7, "-10.0dB", 7);
        feed_midi(&ev, lcd_db, 7 + 7 + 1, t);
        CHECK((daw_view_get()->strip[1].flags & DAW_FADER_KNOWN) != 0, "LCD row 1 dB marks strip synced");
        CHECK(daw_view_get()->strip[1].fader == 8192, "LCD -10.0 dB maps cleanly to 8192");
    }

    /* Fader and meter. */
    fader[0] = 0xE2;
    fader[1] = 0x00;
    fader[2] = 0x40;
    feed_midi(&ev, fader, 3, t);
    CHECK(v->strip[2].fader == 8192, "host fader");
    meter[0] = 0xD0;
    meter[1] = 0x0C;
    feed_midi(&ev, meter, 2, t);
    CHECK(v->strip[0].meter == 12, "meter attack is instant");
    daw_frame(120);
    CHECK(daw_view_get()->strip[0].meter == 11, "meter decays one step per 120 ms");
    meter[1] = 0x0E;
    feed_midi(&ev, meter, 2, t);
    CHECK((daw_view_get()->strip[0].flags & DAW_CLIP) != 0, "clip latches");

    /* LEDs drive the view. */
    feed_midi(&ev, mute_led, 3, t);
    CHECK((daw_view_get()->strip[0].flags & DAW_MUTE) != 0, "mute LED");
    feed_midi(&ev, play, 3, t);
    CHECK((daw_view_get()->transport & DAW_TP_PLAY) != 0, "play LED");

    /* Write automation must be refused while the transport rolls. */
    sent_reset();
    CHECK(daw_auto_mode(DAW_AUTO_WRITE) == 0, "WRITE refused while playing");
    CHECK(g_sent_count == 0, "refusal sends nothing");
    {
        uint8_t rec_led[3] = {0x90, MCU_RECORD, 0x7F};
        feed_midi(&ev, rec_led, 3, t);
        CHECK(daw_auto_mode(DAW_AUTO_WRITE) == 0, "WRITE refused while recording");
        rec_led[2] = 0x00;
        feed_midi(&ev, rec_led, 3, t);
    }
    feed_midi(&ev, stop, 3, t);
    CHECK(daw_auto_mode(DAW_AUTO_WRITE) == 1, "WRITE allowed when stopped");
    CHECK(sent_has(0x90, MCU_AUTO_WRITE, 0x7F), "WRITE key sent");

    /* Fader turn: unsynced strip runs a 65 ms Touch-Hold probe on select settle, then
     * releases Touch-Off once live fader arrives or probe expires; never blasts 0 dB. */
    sent_reset();
    daw_select_strip(3);
    daw_frame(130); /* select settles -> starts 65 ms Touch-Hold probe */
    CHECK(sent_has(0x90, (uint8_t)(MCU_SELECT_BASE + 3), 0x7F), "strip selection is sent after settling");
    CHECK(sent_has(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x7F), "unsynced select starts touch-hold probe");
    sent_reset();
    daw_fader_turn(1, 0);
    CHECK(!sent_has(0xE3, (uint8_t)(12288 & 0x7F), (uint8_t)(12288 >> 7)),
          "unsynced first turn never sends fabricated 0 dB pitch bend");
    /* DAW echoes Strip 3's real live fader (0 dB = 12288 -> 0xE3 0x00 0x60). */
    {
        uint8_t f3[3] = {0xE3, 0x00, 0x60};
        feed_midi(&ev, f3, 3, t + 140u);
    }
    daw_frame(10); /* probe sees fader_known == 1 and releases Touch-Off */
    CHECK(sent_has(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x00), "probe releases touch-off once synced");
    CHECK(v->strip[3].fader == 12288, "strip 3 adopts real DAW level before moving");
    sent_reset();
    daw_fader_turn(1, 0);
    CHECK(sent_has(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x7F), "fader turn touches first");
    CHECK(v->strip[3].fader > 12288, "fader increments from real DAW level, not -144 dB");
    CHECK(sent_has(0xE3, (uint8_t)((v->strip[3].fader) & 0x7F), (uint8_t)(v->strip[3].fader >> 7)),
          "fader move goes out on channel 4");
    CHECK(daw_view_get()->touch == DAW_TOUCH_STATE_ACTIVITY, "a plain turn is an activity touch");
    CHECK(sent_count_of(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x7F) == 1,
          "touch on is sent exactly once");
    CHECK(sent_count_of(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x00) == 0,
          "touch on does not release itself in the same breath");
    CHECK(sent_count_of(0x80, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x40) == 0,
          "touch is a held switch, not a momentary button");
    /* Fast consecutive turn (dt = 20 ms) accelerates beyond slow base step (160 LSB). */
    {
        uint16_t before = v->strip[3].fader;
        daw_frame(20);
        daw_fader_turn(1, 0);
        CHECK((uint32_t)(v->strip[3].fader - before) >= 720u, "time-based velocity accelerates fast turns");
    }
    daw_frame(500); /* past touch_hold_ms */
    CHECK(daw_view_get()->touch == DAW_TOUCH_STATE_OFF, "activity touch releases by itself");
    CHECK(sent_count_of(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x00) == 1,
          "exactly one touch off is sent");

    /* Clutch: hold the knob while turning, release ends the window. */
    feed_key(&ev, 1, 1, t);
    CHECK(daw_view_get()->fine_active == 1, "fine badge follows the modifier key");
    sent_reset();
    daw_fader_turn(1, 0);
    CHECK(daw_view_get()->touch == DAW_TOUCH_STATE_CLUTCH, "press-and-turn becomes clutch");
    CHECK(sent_count_of(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x7F) == 1,
          "clutch sends one touch on");
    daw_frame(800);
    CHECK(daw_view_get()->touch == DAW_TOUCH_STATE_CLUTCH, "clutch does not time out");
    feed_key(&ev, 1, 0, t);
    CHECK(daw_view_get()->touch == DAW_TOUCH_STATE_OFF, "releasing the knob ends the write window");
    CHECK(sent_count_of(0x90, (uint8_t)(MCU_FADER_TOUCH_BASE + 3), 0x00) == 1,
          "releasing the knob sends one touch off");

    /* Bank paging clears stale names and remembers the offset. */
    sent_reset();
    daw_bank(1);
    CHECK(sent_has(0x90, MCU_BANK_RIGHT, 0x7F), "bank right is sent");
    CHECK(daw_bank_offset() == 8, "bank offset counts by 8");
    CHECK(daw_view_get()->focused == 0, "bank right lands on strip 0");
    CHECK(daw_view_get()->bank_known == 0, "names are unknown until the host answers");
    CHECK(daw_view_get()->strip[0].name[0] == ' ', "stale names are cleared");

    /* Toggle, 3-state Solo->Mute->Normal cycle, and vpot.
     * Note: strip 0 was muted earlier in this test, so this toggle returns it to normal. */
    sent_reset();
    daw_toggle(DAW_MUTE);
    CHECK(sent_has(0x90, MCU_MUTE_BASE, 0x7F), "mute toggles for the focused strip");
    CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == 0u, "strip 0 starts normal");
    sent_reset();
    daw_cycle_solo_mute();
    CHECK(sent_has(0x90, MCU_SOLO_BASE, 0x7F) && !sent_has(0x90, MCU_MUTE_BASE, 0x7F),
          "cycle 1: NORMAL -> SOLO sends only SOLO");
    CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == DAW_SOLO,
          "cycle 1 state is pure SOLO");
    sent_reset();
    daw_cycle_solo_mute();
    CHECK(sent_has(0x90, MCU_SOLO_BASE, 0x7F) && !sent_has(0x90, MCU_MUTE_BASE, 0x7F),
          "cycle 2: SOLO -> MUTE clears SOLO first");
    daw_frame(90);
    CHECK(sent_has(0x90, MCU_MUTE_BASE, 0x7F),
          "cycle 2: MUTE follows 85 ms after SOLO clear when host did not auto-mute");
    CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == DAW_MUTE,
          "cycle 2 state is pure MUTE");
    sent_reset();
    daw_cycle_solo_mute();
    CHECK(sent_has(0x90, MCU_MUTE_BASE, 0x7F) && !sent_has(0x90, MCU_SOLO_BASE, 0x7F),
          "cycle 3: MUTE -> NORMAL clears only MUTE");
    CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == 0u,
          "cycle 3 state returns to NORMAL");
    /* Implicit solo-mute case (another track in the DAW is Soloed): host replies MUTE=127
     * immediately after SOLO=0; Box must cancel deferred MUTE so it never toggles Mute back off! */
    {
        uint8_t s_on[3] = {0x90, MCU_SOLO_BASE, 0x7F};
        uint8_t s_off[3] = {0x80, MCU_SOLO_BASE, 0x00};
        uint8_t m_on[3] = {0x90, MCU_MUTE_BASE, 0x7F};
        feed_midi(&ev, s_on, 3, t + 450u);
        sent_reset();
        daw_cycle_solo_mute();
        CHECK(sent_has(0x90, MCU_SOLO_BASE, 0x7F), "implicit solo-mute: sends SOLO off");
        sent_reset();
        feed_midi(&ev, s_off, 3, t + 480u);
        feed_midi(&ev, m_on, 3, t + 481u); /* Studio One auto-mutes because another track is Soloed */
        daw_frame(100);
        CHECK(!sent_has(0x90, MCU_MUTE_BASE, 0x7F),
              "implicit solo-mute: cancels deferred MUTE so track stays cleanly muted");
        CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == DAW_MUTE,
              "implicit solo-mute: final state is pure MUTE");
        /* Clear back to normal before next test */
        feed_midi(&ev, s_off, 3, t + 490u);
        {
            uint8_t m_off[3] = {0x80, MCU_MUTE_BASE, 0x00};
            feed_midi(&ev, m_off, 3, t + 491u);
        }
    }
    /* If DAW somehow has both SOLO and MUTE lit, cycling clears SOLO cleanly to pure MUTE. */
    {
        uint8_t s_on[3] = {0x90, MCU_SOLO_BASE, 0x7F};
        uint8_t m_on[3] = {0x90, MCU_MUTE_BASE, 0x7F};
        feed_midi(&ev, s_on, 3, t + 500u);
        feed_midi(&ev, m_on, 3, t + 501u);
        sent_reset();
        daw_cycle_solo_mute();
        CHECK(sent_has(0x90, MCU_SOLO_BASE, 0x7F) && !sent_has(0x90, MCU_MUTE_BASE, 0x7F),
              "both lit -> clears SOLO only, lands cleanly on pure MUTE");
        CHECK((daw_view_get()->strip[0].flags & (DAW_SOLO | DAW_MUTE)) == DAW_MUTE,
              "both lit -> pure MUTE");
    }
    sent_reset();
    daw_jog(3, 0);
    CHECK(sent_has(0xB0, MCU_CC_JOG, 3), "jog clockwise on CC 0x3C");
    sent_reset();
    daw_jog(-2, 0);
    CHECK(sent_has(0xB0, MCU_CC_JOG, (uint8_t)(0x40 | 2)), "jog counter-clockwise");
    sent_reset();
    daw_vpot_turn(-2, 0);
    CHECK(sent_has(0xB0, MCU_CC_VPOT_BASE, (uint8_t)(0x40 | 2)), "vpot sends a relative step");
    sent_reset();
    daw_vpot_turn(5, 1);
    CHECK(sent_has(0xB0, MCU_CC_VPOT_BASE, 1), "fine vpot is one step");

    /* Link idle behavior: MCU hosts do not send keepalives while stopped, so silence
     * transitions to steady idle (DAW_LINK_STALE), not false-alarm NO HOST; explicit
     * Go-Offline SysEx transitions to DAW_LINK_NO_HOST. */
    daw_frame(4000);
    CHECK(daw_view_get()->link == DAW_LINK_STALE, "idle silence stays connected (MCU IDLE)");

    /* MCU Device Query handshake reply + Go-Offline transition. */
    {
        resona_app_event hev;
        const uint8_t query[] = {0xF0, 0x00, 0x00, 0x66, 0x14, 0x00, 0xF7};
        const uint8_t offline[] = {0xF0, 0x00, 0x00, 0x66, 0x14, 0x0F, 0x7F, 0xF7};
        sent_reset();
        feed_midi(&hev, query, (uint32_t)sizeof query, 20000u);
        CHECK(g_sent_count == 1 && g_sent_len[0] == 18 && g_sent[0][5] == 0x01, "MCU device query answered");
        CHECK(daw_view_get()->link == DAW_LINK_OK, "handshake refreshes link to OK");
        feed_midi(&hev, offline, (uint32_t)sizeof offline, 20100u);
        CHECK(daw_view_get()->link == DAW_LINK_NO_HOST, "explicit Go-Offline sets NO HOST");
    }

    /* PreSonus FaderPort 8 native protocol auto-detect, RGB channel filtering, and
     * mouse auto-bank follow (real captured Fender Studio Pro Track 9 packets). */
    {
        const uint8_t fp8_name9[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x00, 0x00,
            'F', 'r', 'd', 'y', 'V', '_', 'N', 't', 'A', 'l', 0xF7
        };
        const uint8_t fp8_num9[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x01, 0x00, '9', 0xF7
        };
        const uint8_t fp8_rgb_ch1[3] = {0x91, 0x18, 0x47}; /* RGB color: must be ignored */
        const uint8_t fp8_sel0[3] = {0x90, 0x18, 0x7F};
        const uint8_t fp8_db9[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, '-', '1', '2', '.', '5', 0xF7
        };
        const uint8_t fp8_pan9[] = {
            0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x00, 0x02, 0x00, '<', 'C', '>', 0xF7
        };
        mcu_in pm;

        CHECK(mcu_parse(fp8_rgb_ch1, 3, &pm) == 0, "FP8 RGB channel 0x91 is never misparsed as Select LED");
        feed_midi(&ev, fp8_name9, (uint32_t)sizeof fp8_name9, 25000u);
        feed_midi(&ev, fp8_num9, (uint32_t)sizeof fp8_num9, 25001u);
        feed_midi(&ev, fp8_sel0, 3u, 25002u);
        feed_midi(&ev, fp8_db9, (uint32_t)sizeof fp8_db9, 25003u);
        CHECK(daw_view_get()->proto == DAW_PROTO_FP8, "FP8 SysEx auto-switches protocol to FP8");
        CHECK(strcmp(daw_view_get()->strip[0].name, "FrdyV_NtAl") == 0, "FP8 10-char track name parsed");
        CHECK(daw_view_get()->strip[0].track_num == 9u, "FP8 authoritative track number 9 parsed");
        CHECK(daw_bank_offset() == 8, "FP8 track 9 syncs bank offset to 8");
        CHECK((daw_view_get()->strip[0].flags & DAW_FADER_KNOWN) != 0, "FP8 line 2 dB marks fader synced");
        {
            uint16_t synced_fader = daw_view_get()->strip[0].fader;
            feed_midi(&ev, fp8_pan9, (uint32_t)sizeof fp8_pan9, 25050u);
            CHECK(daw_view_get()->strip[0].fader == synced_fader,
                  "FP8 pan text <C> never clobbers synced volume level");
        }
        /* Initial dB arriving BEFORE initial track_num (0 -> 8) must never wipe fader_known. */
        {
            const uint8_t fp8_db8[] = {
                0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x07, 0x02, 0x00, '-', '3', '3', '.', '7', 0xF7
            };
            const uint8_t fp8_num8[] = {
                0xF0, 0x00, 0x01, 0x06, 0x02, 0x12, 0x07, 0x01, 0x00, '8', 0xF7
            };
            feed_midi(&ev, fp8_db8, (uint32_t)sizeof fp8_db8, 25100u);
            feed_midi(&ev, fp8_num8, (uint32_t)sizeof fp8_num8, 25101u);
            CHECK((daw_view_get()->strip[7].flags & DAW_FADER_KNOWN) != 0,
                  "FP8 initial track number (0 -> 8) keeps just-received dB synced");
        }
        /* First off-bank click engages Bank (0x39) -> 25 ms -> Encoder Push (0x53);
         * subsequent jumps (e.g. Track 17 -> Track 1) keep Bank lit and send ONLY 0x53! */
        {
            const uint8_t fp8_sel0_off[3] = {0x80, 0x18, 0x00};
            const uint8_t fp8_sel4_on[3]  = {0x90, 0x1C, 0x7F};
            const uint8_t fp8_sel4_off[3] = {0x80, 0x1C, 0x00};
            sent_reset();
            feed_midi(&ev, fp8_sel0_off, 3u, 25200u);
            daw_frame(20);
            CHECK(sent_has(0x90, FP8_NAV_BANK, 0x7F) && !sent_has(0x90, FP8_NAV_ENC_PUSH, 0x7F),
                  "FP8 auto-follow stage 1 engages Bank mode (0x39) first");
            daw_frame(30);
            CHECK(sent_has(0x90, FP8_NAV_ENC_PUSH, 0x7F),
                  "FP8 auto-follow stage 2 sends Encoder Push (0x53) 25 ms later");
            /* Simulate arriving on Track 17 (Strip 4), then jumping back to Track 1. */
            feed_midi(&ev, fp8_sel4_on, 3u, 25300u);
            sent_reset();
            feed_midi(&ev, fp8_sel4_off, 3u, 25350u);
            daw_frame(20);
            CHECK(!sent_has(0x90, FP8_NAV_BANK, 0x7F) && sent_has(0x90, FP8_NAV_ENC_PUSH, 0x7F),
                  "FP8 jump back to Bank 1 sends ONLY 0x53 without toggling Bank 0x39 off");
        }
        /* FP8 jog activates Scroll mode (0x38) before sending CC 0x3C so timeline scrubs cleanly. */
        {
            sent_reset();
            daw_jog(-1, 0);
            CHECK(sent_has(0x90, FP8_NAV_SCROLL, 0x7F) && sent_has(0xB0, MCU_CC_JOG, (uint8_t)(0x40 | 1)),
                  "FP8 jog engages Scroll mode (0x38) before CC 0x3C");
        }
        /* Dedicated transport rewind/fast-forward uses 0x5B / 0x5C (never touches tracks/banks). */
        {
            sent_reset();
            daw_rewind(-1);
            CHECK(sent_has(0x90, MCU_REWIND, 0x7F) && !sent_has(0xB0, MCU_CC_JOG, 0x41),
                  "rewind sends dedicated 0x5B note on, never CC 0x3C");
            sent_reset();
            daw_rewind(1);
            CHECK(sent_has(0x90, MCU_REWIND, 0x00) && sent_has(0x90, MCU_FAST_FWD, 0x7F),
                  "reversing direction releases 0x5B and engages 0x5C immediately");
            sent_reset();
            daw_frame(60);
            CHECK(sent_has(0x90, MCU_FAST_FWD, 0x00), "timed release turns 0x5C off cleanly");
        }
    }

    /* Config survives a reboot through the store. */
    {
        daw_config cfg = *daw_config_get();
        cfg.touch_hold_ms = 333;
        cfg.coalesce_ms = 8;
        CHECK(daw_config_set(&cfg) == 1, "config set");
        daw_frame(1200); /* debounced save */
    }
    daw_init(fake_platform(), DAW_STORE_OFFSET, DAW_STORE_CAP);
    CHECK(daw_config_get()->touch_hold_ms == 333, "config survives re-init");
    CHECK(daw_config_get()->coalesce_ms == 8, "coalescing window survives re-init");
}

/* ---- trace fixtures: every message must parse into something we handle ----------------- */
static void test_traces(const char *dir)
{
    static const char *names[2] = {"studio_one.jsonl", "cubase.jsonl"};
    int file;

    printf("traces\n");
    for (file = 0; file < 2; ++file) {
        char path[512];
        FILE *f;
        char line[512];
        int parsed = 0;
        int lcd = 0;
        int meters = 0;
        int leds = 0;

        snprintf(path, sizeof path, "%s/%s", dir, names[file]);
        f = fopen(path, "r");
        CHECK(f != NULL, path);
        if (!f) {
            continue;
        }
        while (fgets(line, (int)sizeof line, f)) {
            const char *at = strstr(line, "\"midi\"");
            uint8_t bytes[64];
            uint32_t count = 0;
            mcu_in m;
            if (!at) {
                continue;
            }
            at = strchr(at, ':');
            if (!at) {
                continue;
            }
            ++at;
            while (*at && count < sizeof bytes) {
                char *end;
                long v;
                while (*at == ' ' || *at == '"') {
                    ++at;
                }
                if (!((*at >= '0' && *at <= '9') || (*at >= 'a' && *at <= 'f'))) {
                    break;
                }
                v = strtol(at, &end, 16);
                if (end == at) {
                    break;
                }
                bytes[count++] = (uint8_t)v;
                at = end;
            }
            if (count == 0) {
                continue;
            }
            CHECK(count <= 256, "message fits the platform limit");
            if (mcu_parse(bytes, count, &m)) {
                ++parsed;
                if (m.kind == MCU_IN_LCD) {
                    ++lcd;
                } else if (m.kind == MCU_IN_METER) {
                    ++meters;
                } else if (m.kind == MCU_IN_LED) {
                    ++leds;
                }
            } else {
                printf("  %s: unparsed message (%u bytes)\n", names[file], (unsigned)count);
                CHECK(0, "every fixture message parses");
            }
        }
        fclose(f);
        printf("  %s: %d messages (%d lcd, %d meter, %d led)\n", names[file], parsed, lcd, meters, leds);
        CHECK(parsed > 20, "fixture is not empty");
        CHECK(meters > 0, "fixture covers meters");
        CHECK(leds > 0, "fixture covers switches");
        CHECK(lcd > 0, "fixture covers the LCD");
    }
}

int main(int argc, char **argv)
{
    printf("TOiRE-FADE core tests\n");
    test_mcu();
    test_store();
    test_gesture();
    test_daw();
    test_audit_regressions();
    test_traces(argc > 1 ? argv[1] : "tools/bench/traces");
    printf("\n%d checks, %d failed\n", g_checked, g_failed);
    return g_failed == 0 ? 0 : 1;
}
