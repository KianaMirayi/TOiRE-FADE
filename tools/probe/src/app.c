/* TOiRE-FADE probe: six pages that answer the hardware questions the design cannot.
 *
 * Install it on the box once, do the small action on each page, read the screen (or
 * resona-lab serial for the log), then reinstall the factory app.  Every page writes what it
 * learned to P->log as well, so a serial capture keeps the numbers.
 *
 *   E1 turn  = choose a page (or the note on page 2)
 *   E1 click = page 2: send the candidate note
 *   E2 turn  = page 1: nothing yet; page 6: pick an offset step
 *
 * Page 1 MIDI IN     raw messages as they arrive, with their port
 * Page 2 LED ECHO    does the DAW answer a switch note with an LED?  which velocity?
 * Page 3 LCD RAW     the received 2x56 characters, as they land, plus the segment histogram
 * Page 4 TIMING      EV_KEY / EV_INPUT order and deltas; does LONG also produce a CLICK?
 * Page 5 QUEUE       events per frame, longest gap, frame period
 * Page 6 STORE       write and read back the DAW block at 1024
 */
#include <resona/platform.h>
#include <resona/ui.h>

const resona_platform *P;
uint16_t *g_px;
uint32_t g_stride;

enum { PAGE_MIDI = 0, PAGE_LED, PAGE_LCD, PAGE_TIMING, PAGE_QUEUE, PAGE_STORE, PAGE_COUNT };

typedef struct {
    uint8_t len;
    uint8_t port;
    uint8_t data[12];
} Msg;

typedef struct {
    int page;
    int dirty;

    /* page 1 */
    Msg msg[6];
    uint32_t msg_count;
    uint32_t msg_total;

    /* page 2 */
    int note;
    int led_seen;
    int led_velocity;
    uint32_t led_sent;
    int velocity_hist[4]; /* 0, 1..0x7E, 0x7F, other */
    int led_count;

    /* page 3 */
    char lcd[2][56];
    uint8_t lcd_pos[8];
    uint8_t lcd_len[8];
    uint32_t lcd_count;

    /* page 4 */
    char trace[6][24];
    int trace_next;
    uint32_t last_input_ms;
    int last_kind;
    int click_after_long;

    /* page 5 */
    uint32_t events_this_frame;
    uint32_t events_max;
    uint32_t frame_period_max;
    uint32_t frame_start_ms;
    uint32_t gap_max;
    uint32_t last_event_ms;

    /* page 6 */
    uint32_t store_ok, store_bad;
    int store_state;
} State;

State g;

/* ---- small helpers ------------------------------------------------------------------- */

void hex(char *out, uint32_t cap, const uint8_t *data, uint32_t len)
{
    static const char digits[] = "0123456789ABCDEF";
    uint32_t i, n = 0;

    for (i = 0; i < len && n + 3 < cap; ++i) {
        out[n++] = digits[data[i] >> 4];
        out[n++] = digits[data[i] & 15];
        out[n++] = ' ';
    }
    out[n] = 0;
}

void trace_add(int kind, uint32_t delta)
{
    char line[24];

    P->format(line, sizeof line, "%s %u", kind == RESONA_APP_EV_KEY ? "KEY" : "IN", (unsigned)delta);
    for (uint32_t i = 0; i < sizeof line; ++i) {
        g.trace[g.trace_next][i] = line[i];
        if (!line[i]) {
            break;
        }
    }
    g.trace_next = (g.trace_next + 1) % 6;
}

/* ---- pages --------------------------------------------------------------------------- */

void draw_frame(void)
{
    char line[48];
    resona_ui *ui = P->screen_begin(&g_px, &g_stride);

    ui->clear(ui->ctx, RESONA_RGB(6, 8, 12));
    P->format(line, sizeof line, "PROBE %d/6", g.page + 1);
    ui->text(ui->ctx, 6, 4, 2, RESONA_RGB(0, 220, 255), line);
    ui->text(ui->ctx, 120, 4, 1, RESONA_RGB(120, 130, 150),
             g.page == PAGE_MIDI ? "MIDI IN"
             : g.page == PAGE_LED ? "LED ECHO"
             : g.page == PAGE_LCD ? "LCD RAW"
             : g.page == PAGE_TIMING ? "TIMING"
             : g.page == PAGE_QUEUE ? "QUEUE"
             : "STORE");

    switch (g.page) {
    case PAGE_MIDI: {
        uint32_t i;
        for (i = 0; i < 6; ++i) {
            const Msg *m = &g.msg[(g.msg_count + 6 - 1 - i) % 6];
            char hexline[40];
            if (i >= g.msg_count) {
                break;
            }
            hex(hexline, sizeof hexline, m->data, m->len);
            P->format(line, sizeof line, "%c %s", m->port == 0 ? 'U' : (m->port == 1 ? 'B' : 'I'),
                      hexline);
            ui->text(ui->ctx, 6, 24 + (int32_t)i * 12, 1, RESONA_RGB(230, 230, 240), line);
        }
        P->format(line, sizeof line, "TOTAL %u", (unsigned)g.msg_total);
        ui->text(ui->ctx, 6, 100, 1, RESONA_RGB(120, 200, 120), line);
        break;
    }
    case PAGE_LED:
        P->format(line, sizeof line, "NOTE %02X", g.note);
        ui->text(ui->ctx, 6, 24, 2, RESONA_RGB(255, 200, 80), line);
        P->format(line, sizeof line, "SENT %u  LED %s", (unsigned)g.led_sent,
                  g.led_seen ? "YES" : "NO");
        ui->text(ui->ctx, 6, 52, 1, RESONA_RGB(230, 230, 240), line);
        if (g.led_seen) {
            P->format(line, sizeof line, "VELOCITY %02X", g.led_velocity);
            ui->text(ui->ctx, 6, 68, 1, RESONA_RGB(120, 220, 255), line);
        }
        P->format(line, sizeof line, "VEL 0:%d 1-7E:%d 7F:%d O:%d", g.velocity_hist[0],
                  g.velocity_hist[1], g.velocity_hist[2], g.velocity_hist[3]);
        ui->text(ui->ctx, 6, 84, 1, RESONA_RGB(180, 180, 200), line);
        ui->text(ui->ctx, 6, 100, 1, RESONA_RGB(120, 200, 120), "E1 TURN NOTE  E1 CLICK SEND");
        break;
    case PAGE_LCD: {
        P->format(line, sizeof line, "MSGS %u", (unsigned)g.lcd_count);
        ui->text(ui->ctx, 6, 20, 1, RESONA_RGB(120, 200, 120), line);
        for (int r = 0; r < 2; ++r) {
            char row[57];
            for (int i = 0; i < 56; ++i) {
                row[i] = g.lcd[r][i];
            }
            row[56] = 0;
            ui->text(ui->ctx, 4, 32 + r * 12, 1, RESONA_RGB(230, 230, 240), row);
        }
        for (int i = 0; i < 8; ++i) {
            P->format(line, sizeof line, "%d:%u/%u", i, (unsigned)g.lcd_pos[i],
                      (unsigned)g.lcd_len[i]);
            ui->text(ui->ctx, 6 + (i % 4) * 78, 62 + (i / 4) * 12, 1, RESONA_RGB(160, 160, 180), line);
        }
        break;
    }
    case PAGE_TIMING:
        for (int i = 0; i < 6; ++i) {
            ui->text(ui->ctx, 6, 22 + i * 12, 1, RESONA_RGB(230, 230, 240),
                     g.trace[(g.trace_next + i) % 6]);
        }
        P->format(line, sizeof line, "LONG THEN CLICK: %s", g.click_after_long ? "YES" : "NO");
        ui->text(ui->ctx, 6, 98, 1, g.click_after_long ? RESONA_RGB(255, 120, 120) : RESONA_RGB(120, 200, 120),
                 line);
        break;
    case PAGE_QUEUE:
        P->format(line, sizeof line, "EVT/FRAME MAX %u", (unsigned)g.events_max);
        ui->text(ui->ctx, 6, 24, 1, RESONA_RGB(230, 230, 240), line);
        P->format(line, sizeof line, "GAP MAX %u MS", (unsigned)g.gap_max);
        ui->text(ui->ctx, 6, 38, 1, RESONA_RGB(230, 230, 240), line);
        P->format(line, sizeof line, "FRAME MAX %u MS", (unsigned)g.frame_period_max);
        ui->text(ui->ctx, 6, 52, 1, RESONA_RGB(230, 230, 240), line);
        ui->text(ui->ctx, 6, 76, 1, RESONA_RGB(150, 150, 170), "RUN METERS + BANK SPAM");
        break;
    case PAGE_STORE:
        P->format(line, sizeof line, "OK %u  BAD %u", (unsigned)g.store_ok, (unsigned)g.store_bad);
        ui->text(ui->ctx, 6, 24, 1, RESONA_RGB(230, 230, 240), line);
        P->format(line, sizeof line, "STATE %d", g.store_state);
        ui->text(ui->ctx, 6, 38, 1, RESONA_RGB(230, 230, 240), line);
        ui->text(ui->ctx, 6, 60, 1, RESONA_RGB(150, 150, 170), "E1 CLICK WRITE+READ 1024");
        break;
    default:
        break;
    }
    P->screen_present(0, 0, 0, 0);
    g.dirty = 0;
}

/* ---- store probe --------------------------------------------------------------------- */
typedef struct {
    uint32_t magic;
    uint32_t value;
    uint32_t crc;
} StoreBlock;

void store_roundtrip(void)
{
    StoreBlock w, r;
    w.magic = 0x31444654u;
    w.value = P->millis();
    w.crc = w.magic ^ w.value;
    if (P->app_store_write(1024, &w, sizeof w) != RESONA_OK) {
        ++g.store_bad;
        g.store_state = -1;
        return;
    }
    r.magic = r.value = r.crc = 0;
    if (P->app_store_read(1024, &r, sizeof r) != RESONA_OK) {
        ++g.store_bad;
        g.store_state = -2;
        return;
    }
    if (r.magic == w.magic && r.value == w.value && r.crc == w.crc) {
        ++g.store_ok;
        g.store_state = 1;
    } else {
        ++g.store_bad;
        g.store_state = -3;
    }
}

/* ---- app ----------------------------------------------------------------------------- */

int init(void *state, const resona_platform *platform)
{
    (void)state;
    P = platform;
    P->screen_begin(&g_px, &g_stride);
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 56; ++c) {
            g.lcd[r][c] = ' ';
        }
    }
    g.page = PAGE_MIDI;
    g.note = 0x5E; /* PLAY: the safest note to poke a DAW with */
    g.dirty = 1;
    g.frame_start_ms = P->millis();
    P->log("probe: ready");
    return 0;
}

void event(void *state, const resona_app_event *ev)
{
    (void)state;
    uint32_t now = P->millis();

    ++g.events_this_frame;
    if (g.last_event_ms) {
        uint32_t gap = now - g.last_event_ms;
        if (gap > g.gap_max) {
            g.gap_max = gap;
        }
    }
    g.last_event_ms = now;

    switch (ev->kind) {
    case RESONA_APP_EV_MIDI: {
        Msg *m = &g.msg[g.msg_count % 6];
        uint32_t n = ev->u.midi.len > 12 ? 12 : ev->u.midi.len;

        m->len = (uint8_t)n;
        m->port = (uint8_t)ev->u.midi.port;
        for (uint32_t i = 0; i < n; ++i) {
            m->data[i] = ev->u.midi.data[i];
        }
        ++g.msg_count;
        ++g.msg_total;

        /* page 2: an LED answer to the note we sent */
        if (ev->u.midi.len >= 3 && (ev->u.midi.data[0] & 0xF0) == 0x90 &&
            ev->u.midi.data[1] == (uint8_t)g.note && ev->u.midi.data[2] != 0) {
            g.led_seen = 1;
            g.led_velocity = ev->u.midi.data[2];
            ++g.led_count;
            if (g.led_velocity == 0) {
                ++g.velocity_hist[0];
            } else if (g.led_velocity == 0x7F) {
                ++g.velocity_hist[2];
            } else {
                ++g.velocity_hist[1];
            }
        }

        /* page 3: LCD segments, stored raw */
        if (ev->u.midi.len >= 9 && ev->u.midi.data[0] == 0xF0 && ev->u.midi.data[5] == 0x12) {
            uint32_t pos = ev->u.midi.data[6];
            uint32_t len = ev->u.midi.len - 8;
            for (uint32_t i = 0; i < len; ++i) {
                uint32_t p = pos + i;
                if (p < 112) {
                    g.lcd[p / 56][p % 56] = (char)ev->u.midi.data[7 + i];
                }
            }
            if (g.lcd_count < 8) {
                g.lcd_pos[g.lcd_count] = (uint8_t)pos;
                g.lcd_len[g.lcd_count] = (uint8_t)len;
            }
            ++g.lcd_count;
        }
        g.dirty = 1;
        break;
    }
    case RESONA_APP_EV_KEY:
        trace_add(RESONA_APP_EV_KEY, now - g.last_input_ms);
        g.last_input_ms = now;
        g.dirty = 1;
        break;
    case RESONA_APP_EV_INPUT: {
        uint32_t delta = now - g.last_input_ms;
        g.last_input_ms = now;
        trace_add(RESONA_APP_EV_INPUT, delta);
        if (ev->u.input.kind == RESONA_EVENT_CLICK && g.last_kind == RESONA_EVENT_LONG) {
            g.click_after_long = 1;
            P->log("probe: LONG is followed by a CLICK");
        }
        g.last_kind = (int)ev->u.input.kind;

        if (ev->u.input.kind == RESONA_EVENT_TURN) {
            if (ev->u.input.input == RESONA_INPUT_SELECTOR) {
                int d = ev->u.input.value % PAGE_COUNT;
                g.page = (g.page + d + PAGE_COUNT) % PAGE_COUNT;
            } else if (g.page == PAGE_LED) {
                g.note += ev->u.input.value;
                if (g.note < 0) {
                    g.note = 0;
                }
                if (g.note > 0x7F) {
                    g.note = 0x7F;
                }
            }
        } else if (ev->u.input.kind == RESONA_EVENT_CLICK) {
            if (ev->u.input.input == RESONA_INPUT_SELECTOR) {
                if (g.page == PAGE_LED) {
                    uint8_t on[3] = {0x90, (uint8_t)g.note, 0x7F};
                    uint8_t off[2] = {0x80, (uint8_t)g.note};
                    P->midi_send(RESONA_MIDI_USB, on, 3);
                    P->midi_send(RESONA_MIDI_USB, off, 2);
                    ++g.led_sent;
                    g.led_seen = 0;
                    P->log("probe: sent note");
                } else if (g.page == PAGE_STORE) {
                    store_roundtrip();
                }
            }
        }
        g.dirty = 1;
        break;
    }
    default:
        break;
    }
}

void frame(void *state, uint32_t ms)
{
    (void)state;
    uint32_t now = P->millis();
    uint32_t period = now - g.frame_start_ms;

    if (period > g.frame_period_max) {
        g.frame_period_max = period;
    }
    g.frame_start_ms = now;
    if (g.events_this_frame > g.events_max) {
        g.events_max = g.events_this_frame;
    }
    g.events_this_frame = 0;
    (void)ms;
    if (g.dirty) {
        draw_frame();
    }
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    RESONA_APP_ID, RESONA_APP_NAME, RESONA_APP_VERSION,
    0U, 0U,
    init, event, frame,
};

const resona_app *resona_app_get(void)
{
    return &kApp;
}
