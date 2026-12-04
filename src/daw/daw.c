/* daw.c -- the DAW surface.  See daw.h and docs/design/keymap-and-contracts.md (v1).
 *
 * Everything here runs per event or per frame, so every path is bounded and short: parsing,
 * a few comparisons, at most one MIDI message out.  Nothing draws, nothing waits.
 */
#include "daw.h"

#include <resona/platform.h>

#include "../mcu/mcu.h"
#include "store.h"

#define LCD_ROWS 2u
#define LCD_COLS 56u
#define LCD_CHARS (LCD_ROWS * LCD_COLS)

#define FINE_STEP 20

#define LINK_STALE_MS 1500u
#define LINK_LOST_MS 3000u
#define METER_DECAY_MS 120u
#define PEAK_DECAY_MS 850u
#define CLIP_HOLD_MS 1000u
#define SELECT_SETTLE_MS 120u
#define SELECT_ECHO_MS 200u
#define FADER_SYNC_WAIT_MS 160u
#define CONFIG_SAVE_MS 1000u

typedef struct {
    const resona_platform *P;

    daw_view view;
    daw_config cfg;

    char     lcd[LCD_ROWS][LCD_COLS];
    uint16_t fader_pending[8];
    uint32_t clip_until[8];
    uint32_t fader_sync_until[8];

    uint32_t now_ms;
    uint32_t last_rx_ms;
    uint32_t touch_turn_ms;
    uint32_t last_fader_turn_ms;
    uint32_t last_send_ms;
    uint32_t select_due_ms;
    uint32_t select_sent_ms;
    uint32_t config_dirty_ms;

    uint32_t store_offset;
    uint32_t store_cap;

    int32_t bank_offset;
    uint16_t decay_acc;
    uint16_t peak_acc;

    /* Non-blocking 65 ms Touch-Hold probe to read live dB from LCD row 1 on select/bank */
    uint32_t probe_off_ms;
    uint8_t  probe_active;
    uint8_t  probe_strip;

    /* Dedicated transport Rewind (0x5B) / Fast-Forward (0x5C) timed hold */
    uint32_t rew_off_ms;
    uint8_t  rew_note;

    /* Staggered SOLO->MUTE transition (40 ms gap so DAW finishes clearing SOLO before MUTE) */
    uint32_t pending_mute_due_ms;
    uint8_t  pending_mute_active;
    uint8_t  pending_mute_strip;

    /* PreSonus FaderPort 8 native helpers: auto-scroll selected track into view & Bank LED state */
    uint32_t fp8_follow_due_ms;
    uint8_t  fp8_follow_armed;
    uint8_t  fp8_follow_pending;
    uint8_t  fp8_bank_led;
    uint8_t  fp8_scroll_active;

    uint8_t fader_known[8];
    uint8_t fader_sync_armed[8];
    uint8_t last_fader_turn_valid;
    uint8_t pending_mask;
    uint8_t heard;
    uint8_t mcu_dev;
    uint8_t init_sync_step;
    uint8_t key_down[2];
    uint8_t touch_strip;
    uint8_t select_pending;
    uint8_t config_dirty;
    uint8_t out_port;
    uint8_t name_cache[8][8];
    uint8_t value_cache[8][8];
} daw_t;

static daw_t g;

static void daw_link_down(void);

/* ---- small helpers ------------------------------------------------------------------- */

/* Wrap-around safe deadline check for 32-bit millisecond counters. */
static int time_reached(uint32_t now, uint32_t due)
{
    return (int32_t)(now - due) >= 0;
}

static void zero(void *p, uint32_t n)
{
    uint8_t *b = (uint8_t *)p;
    uint32_t i;
    for (i = 0; i < n; ++i) {
        b[i] = 0u;
    }
}

static void bump(uint8_t region)
{
    if (region < DAW_REGION_COUNT) {
        g.view.region_seq[region] = (uint16_t)(g.view.region_seq[region] + 1u);
    }
    g.view.generation = g.view.generation + 1u;
}

static uint16_t clampu16(int32_t v, int32_t lo, int32_t hi, uint16_t fallback)
{
    if (v < lo || v > hi) {
        return fallback;
    }
    return (uint16_t)v;
}

void daw_config_defaults(daw_config *cfg)
{
    if (!cfg) {
        return;
    }
    cfg->touch_mode = DAW_TOUCH_ACTIVITY;
    cfg->touch_hold_ms = 400u;
    cfg->accel = DAW_ACCEL_THREE;
    cfg->db_source = DAW_DB_DAW;
    cfg->bank_edge = 1u;
    cfg->midi_port = DAW_PORT_FOLLOW;
    cfg->brightness = 80u;
    cfg->coalesce_ms = 16u;
    cfg->lcd_reverse = 0u;
    cfg->unity_14bit = 12288u;
}

static void config_sanitize(daw_config *cfg)
{
    if (cfg->touch_mode > DAW_TOUCH_BOTH) {
        cfg->touch_mode = DAW_TOUCH_ACTIVITY;
    }
    cfg->touch_hold_ms = clampu16((int32_t)cfg->touch_hold_ms, 100, 2000, 400u);
    if (cfg->accel > DAW_ACCEL_TWO) {
        cfg->accel = DAW_ACCEL_THREE;
    }
    if (cfg->db_source > DAW_DB_OFF) {
        cfg->db_source = DAW_DB_DAW;
    }
    if (cfg->bank_edge > 1u) {
        cfg->bank_edge = 1u;
    }
    if (cfg->midi_port > DAW_PORT_FOLLOW) {
        cfg->midi_port = DAW_PORT_FOLLOW;
    }
    cfg->brightness = (uint8_t)clampu16((int32_t)cfg->brightness, 10, 100, 80u);
    cfg->coalesce_ms = (uint8_t)clampu16((int32_t)cfg->coalesce_ms, 4, 16, 16u);
    if (cfg->lcd_reverse > 1u) {
        cfg->lcd_reverse = 0u;
    }
    cfg->unity_14bit = clampu16((int32_t)cfg->unity_14bit, 0, 16383, 12288u);
}

static uint8_t output_port(void)
{
    if (g.cfg.midi_port == DAW_PORT_FOLLOW) {
        return g.out_port;
    }
    return g.cfg.midi_port;
}

static void send_bytes(const uint8_t *data, uint32_t len)
{
    if (!g.P || !g.P->midi_send || len == 0u) {
        return;
    }
    g.P->midi_send(output_port(), data, len);
}

/* A momentary button: press and release, as the MCU buttons are. */
static void send_switch(uint8_t note)
{
    uint8_t buf[3];
    uint32_t n;

    n = mcu_build_switch(note, 1u, buf);
    send_bytes(buf, n);
    n = mcu_build_switch(note, 0u, buf);
    send_bytes(buf, n);
}

/* A held switch (fader touch): one state, no release.  Sending both halves here would make
 * the DAW see a touch that begins and ends in the same millisecond, and nothing would be
 * written to the automation. */
static void send_switch_state(uint8_t note, uint8_t down)
{
    uint8_t buf[3];
    uint32_t n = mcu_build_switch(note, down, buf);
    send_bytes(buf, n);
}

/* ---- state updates ------------------------------------------------------------------- */

static void refresh_link(void)
{
    uint8_t link;

    if (!g.heard) {
        link = (g.view.link == DAW_LINK_NO_HOST) ? DAW_LINK_NO_HOST : DAW_LINK_NONE;
    } else {
        /* MCU hosts do not send heartbeat packets while stopped/idle.  After LINK_STALE_MS
         * of silence we show steady MCU IDLE (DAW_LINK_STALE) rather than false-alarming
         * NO HOST; only explicit host offline SysEx or USB disconnect triggers NO HOST. */
        uint32_t age = g.now_ms - g.last_rx_ms;
        link = (age < LINK_LOST_MS) ? DAW_LINK_OK : DAW_LINK_STALE;
    }
    if (link != g.view.link) {
        g.view.link = link;
        bump(DAW_REGION_STATUS);
    }
}

/* Respond to Mackie Control / Logic Control SysEx handshake queries so Studio One, Cubase,
 * and Logic complete surface enumeration cleanly.  Returns 1 if handled. */
static int handle_mcu_handshake(const uint8_t *data, uint32_t len)
{
    uint8_t dev;
    if (!data || len < 7u || data[0] != 0xF0u || data[len - 1u] != 0xF7u) {
        return 0;
    }
    if (data[1] != 0x00u || data[2] != 0x00u || data[3] != 0x66u) {
        return 0;
    }
    dev = data[4];
    if (dev == 0x10u || dev == 0x14u || dev == 0x15u) {
        g.mcu_dev = dev;
    }
    if (data[5] == 0x00u) {
        /* Device Query -> Host Connection Reply (7-byte serial + 4-byte challenge) */
        uint8_t reply[18] = {
            0xF0u, 0x00u, 0x00u, 0x66u, dev, 0x01u,
            'T', 'O', 'I', 'R', 'E', '0', '1',
            0x01u, 0x02u, 0x03u, 0x04u, 0xF7u
        };
        send_bytes(reply, sizeof(reply));
        if (g.init_sync_step == 0u) {
            g.init_sync_step = 1u; /* enable DAW meters & fetch live faders */
        }
        return 1;
    }
    if (data[5] == 0x02u) {
        /* Host Connection Confirmation -> Reply */
        uint8_t reply[14] = {
            0xF0u, 0x00u, 0x00u, 0x66u, dev, 0x03u,
            'T', 'O', 'I', 'R', 'E', '0', '1', 0xF7u
        };
        send_bytes(reply, sizeof(reply));
        return 1;
    }
    if (data[5] == 0x13u) {
        /* Firmware Version Request -> Reply "V1.00" */
        uint8_t reply[12] = {
            0xF0u, 0x00u, 0x00u, 0x66u, dev, 0x14u,
            'V', '1', '.', '0', '0', 0xF7u
        };
        send_bytes(reply, sizeof(reply));
        return 1;
    }
    if (data[5] == 0x0Fu && len >= 8u && data[6] == 0x7Fu) {
        /* Go Offline */
        daw_link_down();
        return 1;
    }
    return 0;
}

static void set_flag(uint8_t strip, uint8_t flag, uint8_t on)
{
    uint8_t before;

    if (strip >= 8u) {
        return;
    }
    before = g.view.strip[strip].flags;
    if (on) {
        g.view.strip[strip].flags = (uint8_t)(before | flag);
    } else {
        g.view.strip[strip].flags = (uint8_t)(before & (uint8_t)~flag);
    }
    if (g.view.strip[strip].flags != before) {
        bump(DAW_REGION_STRIPS);
    }
}

static void derive_names(void)
{
    uint8_t s;
    uint8_t changed = 0u;

    for (s = 0u; s < 8u; ++s) {
        uint8_t i;
        uint8_t name[8];
        uint8_t value[8];

        for (i = 0u; i < 7u; ++i) {
            name[i] = (uint8_t)g.lcd[0][(uint32_t)s * 7u + i];
            value[i] = (uint8_t)g.lcd[1][(uint32_t)s * 7u + i];
        }
        name[7] = 0u;
        value[7] = 0u;
        for (i = 0u; i < 8u; ++i) {
            g.view.strip[s].name[i] = (char)name[i];
            g.view.strip[s].value[i] = (char)value[i];
            if (name[i] != g.name_cache[s][i] || value[i] != g.value_cache[s][i]) {
                changed = 1u;
            }
            g.name_cache[s][i] = name[i];
            g.value_cache[s][i] = value[i];
        }
        g.view.strip[s].name[8] = '\0';
        g.view.strip[s].name[9] = '\0';
        g.view.strip[s].name[10] = '\0';
        g.view.strip[s].name[11] = '\0';
    }
    if (changed) {
        bump(DAW_REGION_STRIPS);
    }
}

/* Parse a dB value in tenths (e.g. "-6.0 dB" -> -60, "+2.5" -> +25, "-inf" -> -9999).
 * Strictly requires "-inf"/"-oo", "dB", or a decimal point (X.Y) so Pan ("L50", "<C>")
 * and track numbers ("808", "Ch 1") are never misparsed as volume levels. */
static int parse_db_tenths(const char *s, uint32_t len, int32_t *out_tenths)
{
    uint32_t i = 0u;
    int32_t sign = 1;
    int32_t whole = 0;
    int32_t frac = 0;
    uint8_t has_digits = 0u;
    uint8_t has_dot = 0u;
    uint8_t has_db = 0u;

    if (!s || len == 0u || !out_tenths) {
        return 0;
    }
    for (i = 0u; i + 2u < len; ++i) {
        char a = s[i], b = s[i + 1u], c = s[i + 2u];
        if ((a == 'i' || a == 'I') && (b == 'n' || b == 'N') && (c == 'f' || c == 'F')) {
            *out_tenths = -9999;
            return 1;
        }
        if (a == '-' && b == 'o' && c == 'o') {
            *out_tenths = -9999;
            return 1;
        }
    }
    for (i = 0u; i + 1u < len; ++i) {
        if ((s[i] == 'd' || s[i] == 'D') && (s[i + 1u] == 'b' || s[i + 1u] == 'B')) {
            has_db = 1u;
            break;
        }
    }
    /* Scan for first signed or unsigned number token */
    i = 0u;
    while (i < len) {
        char c = s[i];
        if ((c == '-' || c == '+') && i + 1u < len && s[i + 1u] >= '0' && s[i + 1u] <= '9') {
            sign = (c == '-') ? -1 : 1;
            ++i;
            break;
        }
        if (c >= '0' && c <= '9') {
            break;
        }
        ++i;
    }
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        whole = whole * 10 + (s[i] - '0');
        has_digits = 1u;
        ++i;
        if (whole > 200) {
            return 0;
        }
    }
    if (i < len && s[i] == '.') {
        has_dot = 1u;
        ++i;
        if (i < len && s[i] >= '0' && s[i] <= '9') {
            frac = s[i] - '0';
            ++i;
        }
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            ++i;
        }
        if (i < len && s[i] == '.') {
            return 0; /* reject version/timecode tokens like "1.2.3" */
        }
    }
    if (!has_digits || (!has_dot && !has_db)) {
        return 0;
    }
    *out_tenths = sign * (whole * 10 + frac);
    if (*out_tenths > 120 || *out_tenths < -1500) {
        return 0;
    }
    return 1;
}

/* Inverse of the standard 6-segment MCU 14-bit fader taper (tenths of a dB -> 0..16383). */
static uint16_t mcu_tenth_db_to_fader(int32_t tenths, uint16_t unity_cfg)
{
    int32_t u = (int32_t)(unity_cfg >= 8192u && unity_cfg < 16383u ? unity_cfg : 12288u);
    int32_t raw;

    if (tenths <= -900) {
        return 0u;
    }
    if (tenths >= 100) {
        return 16383u;
    }
    if (tenths >= 0) {
        raw = u + (tenths * (16383 - u) + 50) / 100;
    } else if (tenths >= -100) {
        raw = 8192 + ((tenths + 100) * (u - 8192) + 50) / 100;
    } else if (tenths >= -200) {
        raw = 6144 + ((tenths + 200) * 2048 + 50) / 100;
    } else if (tenths >= -300) {
        raw = 4096 + ((tenths + 300) * 2048 + 50) / 100;
    } else if (tenths >= -480) {
        raw = 2048 + ((tenths + 480) * 2048 + 90) / 180;
    } else {
        raw = ((tenths + 900) * 2048 + 210) / 420;
    }
    if (raw < 0) {
        raw = 0;
    }
    if (raw > 16383) {
        raw = 16383;
    }
    return (uint16_t)raw;
}

static void adopt_lcd_fader_db(uint8_t s, int32_t tenths)
{
    uint16_t raw;

    if (s >= 8u) {
        return;
    }
    if (g.fader_known[s] && g.view.touch != DAW_TOUCH_STATE_OFF && s == g.touch_strip) {
        return; /* ignore host echo while we are actively moving this strip */
    }
    raw = mcu_tenth_db_to_fader(tenths, g.cfg.unity_14bit);
    g.fader_known[s] = 1u;
    g.fader_sync_armed[s] = 0u;
    g.fader_sync_until[s] = 0u;
    g.fader_pending[s] = raw;
    set_flag(s, DAW_FADER_KNOWN, 1u);
    if (g.view.strip[s].fader != raw) {
        g.view.strip[s].fader = raw;
        bump(DAW_REGION_FADER);
    }
}

static void apply_lcd(const mcu_in *m)
{
    uint32_t i;
    uint32_t start_pos;
    uint32_t end_pos;

    if (!m->lcd || m->lcd_len == 0u) {
        return;
    }
    start_pos = (uint32_t)m->lcd_pos;
    end_pos = start_pos + m->lcd_len;
    for (i = 0u; i < m->lcd_len; ++i) {
        uint32_t pos = start_pos + i;
        uint8_t ch = g.cfg.lcd_reverse ? m->lcd[m->lcd_len - 1u - i] : m->lcd[i];

        if (pos >= LCD_CHARS) {
            break;
        }
        if (ch < 0x20u || ch > 0x7Eu) {
            ch = ' ';
        }
        g.lcd[pos / LCD_COLS][pos % LCD_COLS] = (char)ch;
    }
    for (i = 0u; i < LCD_COLS; ++i) {
        g.view.lcd_row[0][i] = g.lcd[0][i];
        g.view.lcd_row[1][i] = g.lcd[1][i];
    }
    g.view.bank_known = 1u;
    derive_names();

    /* Firmware 1.05 delivers SysEx (0xF0) reliably even when Pitch Bend RX (0xE0) is not
     * forwarded: extract live dB values written onto LCD row 1 to keep 14-bit fader state
     * synced with Studio One / Cubase without ever guessing. */
    if (end_pos > LCD_COLS) {
        uint8_t s;
        uint8_t any_col = 0u;
        for (s = 0u; s < 8u; ++s) {
            uint32_t c_lo = LCD_COLS + (uint32_t)s * 7u;
            uint32_t c_hi = c_lo + 7u;
            if (end_pos > c_lo && start_pos < c_hi) {
                int32_t tenths;
                if (parse_db_tenths(&g.lcd[1][(uint32_t)s * 7u], 7u, &tenths)) {
                    adopt_lcd_fader_db(s, tenths);
                    any_col = 1u;
                }
            }
        }
        if (!any_col) {
            uint32_t seg_start = (start_pos > LCD_COLS) ? (start_pos - LCD_COLS) : 0u;
            uint32_t seg_end = (end_pos > LCD_CHARS) ? LCD_COLS : (end_pos - LCD_COLS);
            int32_t tenths;
            if (seg_end > seg_start &&
                parse_db_tenths(&g.lcd[1][seg_start], seg_end - seg_start, &tenths)) {
                adopt_lcd_fader_db(g.probe_active ? g.probe_strip : g.view.focused, tenths);
            }
        }
    }
    if (g.view.proto != DAW_PROTO_MCU) {
        g.view.proto = DAW_PROTO_MCU;
        bump(DAW_REGION_STATUS);
    }
    bump(DAW_REGION_HEADER);
}

static int parse_track_number(const uint8_t *s, uint32_t len, uint16_t *out_num)
{
    uint32_t i = 0u;
    uint32_t val = 0u;
    uint8_t digits = 0u;

    if (!s || len == 0u || !out_num) {
        return 0;
    }
    while (i < len && s[i] == ' ') {
        ++i;
    }
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        val = val * 10u + (uint32_t)(s[i] - '0');
        digits = 1u;
        ++i;
        if (val > 999u) {
            return 0;
        }
    }
    while (i < len && s[i] == ' ') {
        ++i;
    }
    if (!digits || i != len || val == 0u) {
        return 0;
    }
    *out_num = (uint16_t)val;
    return 1;
}

/* PreSonus FaderPort 8/16 native scribble strip (F0 00 01 06 <02|16> 12 <strip> <line> <flags> <text> F7):
 *   line 0: track name (up to 10 chars, empty clears)
 *   line 1: authoritative 1-based global track number ("9".."16") or parameter label ("Volume")
 *   line 2: live dB value ("-12.5", "-33.7", "-inf") or Pan ("<C>"); only valid dB updates fader */
static void apply_fp8_text(const mcu_in *m)
{
    uint8_t s = m->strip;
    uint8_t line = m->id;

    if (s >= 8u) {
        return;
    }
    if (g.view.proto != DAW_PROTO_FP8) {
        g.view.proto = DAW_PROTO_FP8;
        bump(DAW_REGION_STATUS);
    }
    g.view.bank_known = 1u;

    if (line == 0u) {
        char nm[12];
        uint32_t i;
        uint32_t n = m->lcd_len;
        uint8_t diff = 0u;
        if (n > 11u) {
            n = 11u;
        }
        for (i = 0u; i < n; ++i) {
            uint8_t ch = m->lcd ? m->lcd[i] : (uint8_t)' ';
            if (ch < 0x20u || ch > 0x7Eu) {
                ch = ' ';
            }
            nm[i] = (char)ch;
        }
        nm[n] = '\0';
        for (i = 0u; i < 12u; ++i) {
            char want = (i <= n) ? nm[i] : '\0';
            if (g.view.strip[s].name[i] != want) {
                g.view.strip[s].name[i] = want;
                diff = 1u;
            }
        }
        if (diff) {
            if (g.view.touch == DAW_TOUCH_STATE_ACTIVITY && s == g.touch_strip) {
                daw_touch_end();
            }
            bump(DAW_REGION_STRIPS);
            bump(DAW_REGION_HEADER);
        }
    } else if (line == 1u) {
        uint16_t num = 0u;
        if (m->lcd && m->lcd_len > 0u && parse_track_number(m->lcd, m->lcd_len, &num)) {
            uint16_t old_num = g.view.strip[s].track_num;
            if (old_num != num) {
                g.view.strip[s].track_num = num;
                /* Only drop fader_known when a strip genuinely changes from one track to another;
                 * never erase live dB that arrived right before initial track_num (old_num == 0). */
                if (old_num != 0u) {
                    g.fader_known[s] = 0u;
                    g.fader_sync_armed[s] = 0u;
                    g.fader_sync_until[s] = 0u;
                    g.view.strip[s].value[0] = '\0';
                    set_flag(s, DAW_FADER_KNOWN, 0u);
                }
                if (s == 0u && num >= 1u) {
                    g.bank_offset = (int32_t)(num - 1u);
                }
                bump(DAW_REGION_STRIPS);
                bump(DAW_REGION_HEADER);
            }
        } else if (m->lcd_len == 0u && g.view.strip[s].track_num != 0u) {
            g.view.strip[s].track_num = 0u;
            bump(DAW_REGION_STRIPS);
            bump(DAW_REGION_HEADER);
        }
    } else if (line == 2u) {
        int32_t tenths = 0;
        if (m->lcd && m->lcd_len > 0u &&
            parse_db_tenths((const char *)m->lcd, m->lcd_len, &tenths)) {
            /* Keep strip.value empty in FP8 so calibrated dB renders smoothly with " dB" unit */
            if (g.view.strip[s].value[0] != '\0') {
                g.view.strip[s].value[0] = '\0';
                bump(DAW_REGION_FADER);
            }
            adopt_lcd_fader_db(s, tenths);
        }
    } else if (line == 3u) {
        /* Exact host-formatted dB readout (up to 7 ASCII chars, used by Cubase MIDI Remote
         * bridge so screen shows exact host dB without overriding exact 14-bit 0x14 fader). */
        char val[8];
        uint32_t i;
        uint32_t n = m->lcd_len;
        uint8_t diff = 0u;
        if (n > 7u) {
            n = 7u;
        }
        for (i = 0u; i < n; ++i) {
            uint8_t ch = m->lcd ? m->lcd[i] : (uint8_t)' ';
            val[i] = (ch >= 0x20u && ch <= 0x7Eu) ? (char)ch : ' ';
        }
        val[n] = '\0';
        for (i = 0u; i < 8u; ++i) {
            char want = (i <= n) ? val[i] : '\0';
            if (g.view.strip[s].value[i] != want) {
                g.view.strip[s].value[i] = want;
                diff = 1u;
            }
        }
        if (diff) {
            bump(DAW_REGION_FADER);
        }
    }
}

static void handle_led(const mcu_in *m)
{
    uint8_t on = (uint8_t)(m->value != 0u);

    if (m->strip != MCU_NO_STRIP) {
        uint8_t id = m->id;
        uint8_t s = m->strip;

        if (id < MCU_SOLO_BASE) {
            set_flag(s, DAW_REC, on);
        } else if (id < MCU_MUTE_BASE) {
            set_flag(s, DAW_SOLO, on);
        } else if (id < MCU_SELECT_BASE) {
            if (on && g.pending_mute_active && g.pending_mute_strip == s) {
                /* Host already engaged Mute (e.g. implicit mute because another track is Soloed):
                 * cancel deferred Mute toggle so we never accidentally un-mute / re-solo! */
                g.pending_mute_active = 0u;
            }
            set_flag(s, DAW_MUTE, on);
        } else if (id < MCU_VPOT_BASE) {
            set_flag(s, DAW_SELECT, on);
            if (on) {
                g.fp8_follow_armed = 1u;
                g.fp8_follow_pending = 0u;
                /* The host moved its own selection: follow when that strip is on screen. */
                if (!g.select_pending &&
                    (g.now_ms - g.select_sent_ms) > SELECT_ECHO_MS && s != g.view.focused) {
                    g.view.focused = s;
                    bump(DAW_REGION_STRIPS);
                }
            } else if (g.view.proto == DAW_PROTO_FP8 && g.fp8_follow_armed &&
                       !g.select_pending && (g.now_ms - g.select_sent_ms) > SELECT_ECHO_MS) {
                /* If all 8 Select LEDs went dark, the user clicked a track outside the current
                 * 8-strip bank: wait 45 ms and trigger FP8 Bank + Encoder Push to snap into view. */
                uint8_t i;
                uint8_t any_sel = 0u;
                for (i = 0u; i < 8u; ++i) {
                    if ((g.view.strip[i].flags & DAW_SELECT) != 0u) {
                        any_sel = 1u;
                        break;
                    }
                }
                if (!any_sel) {
                    g.fp8_follow_pending = 1u;
                    g.fp8_follow_due_ms = g.now_ms + 15u;
                }
            }
        }
        return;
    }

    switch (m->id) {
    case MCU_PLAY:
        if (on) {
            g.view.transport = (uint8_t)(g.view.transport | DAW_TP_PLAY);
        } else {
            g.view.transport = (uint8_t)(g.view.transport & (uint8_t)~DAW_TP_PLAY);
        }
        bump(DAW_REGION_STATUS);
        break;
    case MCU_STOP:
        if (on) {
            g.view.transport = (uint8_t)(g.view.transport | DAW_TP_STOP);
        } else {
            g.view.transport = (uint8_t)(g.view.transport & (uint8_t)~DAW_TP_STOP);
        }
        bump(DAW_REGION_STATUS);
        break;
    case MCU_RECORD:
        if (on) {
            g.view.transport = (uint8_t)(g.view.transport | DAW_TP_REC);
        } else {
            g.view.transport = (uint8_t)(g.view.transport & (uint8_t)~DAW_TP_REC);
        }
        bump(DAW_REGION_STATUS);
        break;
    case MCU_CYCLE:
        if (on) {
            g.view.transport = (uint8_t)(g.view.transport | DAW_TP_CYCLE);
        } else {
            g.view.transport = (uint8_t)(g.view.transport & (uint8_t)~DAW_TP_CYCLE);
        }
        bump(DAW_REGION_STATUS);
        break;
    case MCU_CLICK:
        if (on) {
            g.view.transport = (uint8_t)(g.view.transport | DAW_TP_CLICK);
        } else {
            g.view.transport = (uint8_t)(g.view.transport & (uint8_t)~DAW_TP_CLICK);
        }
        bump(DAW_REGION_STATUS);
        break;
    case FP8_NAV_BANK:
        g.fp8_bank_led = on;
        if (on) {
            g.fp8_scroll_active = 0u;
        }
        break;
    case FP8_NAV_CHANNEL:
    case FP8_NAV_ZOOM:
    case FP8_NAV_SCROLL:
        if (on) {
            g.fp8_bank_led = 0u;
            g.fp8_scroll_active = (uint8_t)(m->id == FP8_NAV_SCROLL);
        }
        break;
    case MCU_AUTO_READ:
    case MCU_AUTO_WRITE:
    case MCU_AUTO_TRIM:
    case MCU_AUTO_TOUCH:
    case MCU_AUTO_LATCH:
        if (on) {
            uint8_t mode = DAW_AUTO_READ;
            if (m->id == MCU_AUTO_WRITE) {
                mode = DAW_AUTO_WRITE;
            } else if (m->id == MCU_AUTO_TRIM) {
                mode = DAW_AUTO_TRIM;
            } else if (m->id == MCU_AUTO_TOUCH) {
                mode = DAW_AUTO_TOUCH;
            } else if (m->id == MCU_AUTO_LATCH) {
                mode = DAW_AUTO_LATCH;
            }
            if (g.view.auto_mode != mode) {
                g.view.auto_mode = mode;
                bump(DAW_REGION_STATUS);
            }
        }
        break;
    default:
        if (m->id >= MCU_ASSIGN_TRACK && m->id <= MCU_ASSIGN_LAST) {
            if (on && g.view.assign_mode != m->id) {
                g.view.assign_mode = m->id;
                bump(DAW_REGION_STATUS);
            }
        }
        break;
    }
}

static void handle_meter(const mcu_in *m)
{
    uint8_t s = m->strip;
    uint8_t level = (uint8_t)(m->value >= 0x10u ? (m->value & 0x0Fu) : m->value);

    if (s >= 8u) {
        return;
    }
    if (level == MCU_METER_CLEAR) {
        if (g.view.strip[s].meter != 0u || g.view.strip[s].peak != 0u) {
            g.view.strip[s].meter = 0u;
            g.view.strip[s].peak = 0u;
            bump(DAW_REGION_METER);
        }
        return;
    }
    if (level == MCU_METER_CLIP) {
        set_flag(s, DAW_CLIP, 1u);
        g.clip_until[s] = g.now_ms + CLIP_HOLD_MS;
        bump(DAW_REGION_METER);
        return;
    }
    if (level > 12u) {
        level = 12u;
    }
    if (level > g.view.strip[s].meter) {
        g.view.strip[s].meter = level;
        bump(DAW_REGION_METER);
    }
    if (level > g.view.strip[s].peak) {
        g.view.strip[s].peak = level;
    }
}

static void handle_fader(const mcu_in *m)
{
    uint8_t s = m->strip;

    if (s >= 8u) {
        return;
    }
    if (g.fader_known[s] && g.view.touch != DAW_TOUCH_STATE_OFF && s == g.touch_strip) {
        return; /* the host echoing what we just sent: keep our value */
    }
    g.fader_known[s] = 1u;
    g.fader_sync_armed[s] = 0u;
    g.fader_sync_until[s] = 0u;
    g.fader_pending[s] = m->fader;
    set_flag(s, DAW_FADER_KNOWN, 1u);
    if (g.view.strip[s].fader != m->fader) {
        g.view.strip[s].fader = m->fader;
        bump(DAW_REGION_FADER);
    }
}

/* ---- outgoing ------------------------------------------------------------------------ */

static uint32_t accel_step(int32_t detents, uint32_t dt_ms, int fine)
{
    int32_t mag = detents < 0 ? -detents : detents;

    if (fine) {
        return (uint32_t)FINE_STEP;
    }
    if (g.cfg.accel == DAW_ACCEL_OFF) {
        return 160u;
    }
    if (g.cfg.accel == DAW_ACCEL_TWO) {
        return (dt_ms < 55u || mag >= 3) ? 640u : 160u;
    }
    /* Three-tier velocity curve using real inter-detent interval (physical encoders send
     * +/-1 per event, so time between detents is the true turn velocity). */
    if (dt_ms < 25u || mag >= 6) {
        return 1280u;
    }
    if (dt_ms < 55u || mag >= 4) {
        return 720u;
    }
    if (dt_ms < 105u || mag >= 2) {
        return 360u;
    }
    return 160u;
}

static void flush_fader(uint8_t s, int force)
{
    uint8_t buf[3];
    uint32_t n;

    if (((g.pending_mask >> s) & 1u) == 0u) {
        return;
    }
    if (!force && (g.now_ms - g.last_send_ms) < g.cfg.coalesce_ms) {
        return;
    }
    n = mcu_build_fader(s, g.fader_pending[s], buf);
    send_bytes(buf, n);
    g.pending_mask = (uint8_t)(g.pending_mask & (uint8_t)~(1u << s));
    g.last_send_ms = g.now_ms;
}

static void stop_fader_probe(void)
{
    if (!g.probe_active) {
        return;
    }
    send_switch_state((uint8_t)(MCU_FADER_TOUCH_BASE + g.probe_strip), 0u);
    g.probe_active = 0u;
}

static void daw_link_down(void)
{
    uint8_t i;

    /* Link is already down (USB disconnected or host went offline): drop all transient
     * timers and pending switches locally without writing stale MIDI to a dead port. */
    g.view.touch = DAW_TOUCH_STATE_OFF;
    g.probe_active = 0u;
    g.rew_note = 0u;
    g.pending_mute_active = 0u;
    g.fp8_follow_pending = 0u;
    g.fp8_follow_armed = 0u;
    g.fp8_bank_led = 0u;
    g.fp8_scroll_active = 0u;
    g.select_pending = 0u;
    g.pending_mask = 0u;
    g.last_fader_turn_valid = 0u;
    for (i = 0u; i < 8u; ++i) {
        g.fader_sync_armed[i] = 0u;
        g.fader_sync_until[i] = 0u;
    }
    g.heard = 0u;
    g.view.link = DAW_LINK_NO_HOST;
    bump(DAW_REGION_STATUS);
}

static void start_fader_probe(uint8_t strip)
{
    if (strip >= 8u || g.view.touch != DAW_TOUCH_STATE_OFF) {
        return;
    }
    if (g.probe_active) {
        if (g.probe_strip == strip) {
            g.probe_off_ms = g.now_ms + 65u;
            return;
        }
        stop_fader_probe();
    }
    g.probe_active = 1u;
    g.probe_strip = strip;
    g.probe_off_ms = g.now_ms + 65u;
    send_switch_state((uint8_t)(MCU_FADER_TOUCH_BASE + strip), 1u);
}

void daw_touch_begin(void)
{
    uint8_t state;

    if (g.view.touch != DAW_TOUCH_STATE_OFF) {
        return;
    }
    /* Pressing the knob and turning is always a held window: that is the only way to
     * punch into Latch/Write.  DAW_TOUCH_CLUTCH removes the free-running Activity touch. */
    state = g.key_down[1] ? DAW_TOUCH_STATE_CLUTCH : DAW_TOUCH_STATE_ACTIVITY;
    if (state == DAW_TOUCH_STATE_ACTIVITY && g.cfg.touch_mode == DAW_TOUCH_CLUTCH) {
        return;
    }
    g.view.touch = state;
    g.touch_strip = g.view.focused;
    if (g.probe_active && g.probe_strip == g.touch_strip) {
        /* Seamlessly promote the already-active Touch-On probe into live touch. */
        g.probe_active = 0u;
    } else {
        stop_fader_probe();
        send_switch_state((uint8_t)(MCU_FADER_TOUCH_BASE + g.touch_strip), 1u);
    }
    g.touch_turn_ms = g.now_ms;
    bump(DAW_REGION_STATUS);
}

void daw_touch_end(void)
{
    if (g.view.touch == DAW_TOUCH_STATE_OFF) {
        return;
    }
    send_switch_state((uint8_t)(MCU_FADER_TOUCH_BASE + g.touch_strip), 0u);
    g.view.touch = DAW_TOUCH_STATE_OFF;
    bump(DAW_REGION_STATUS);
}

void daw_fader_turn(int32_t detents, int fine)
{
    uint32_t step;
    uint32_t speed;
    uint32_t dt_ms;
    uint8_t s;
    int32_t value;

    if (detents == 0) {
        return;
    }
    s = g.view.focused;

    /* Fast non-blocking sync guard: if the strip hasn't reported live dB yet, kick off
     * a 65 ms Touch-Hold probe and wait at most 50 ms (~1-2 frames, imperceptible).
     * Never lock the knob or blast 0 dB / -144 dB: fall back gently to -12.0 dB if silent. */
    if (!g.fader_known[s] && g.heard) {
        if (!g.fader_sync_armed[s]) {
            start_fader_probe(s);
            g.fader_sync_armed[s] = 1u;
            g.fader_sync_until[s] = g.now_ms + 50u;
            return;
        }
        if (!time_reached(g.now_ms, g.fader_sync_until[s])) {
            return;
        }
        g.fader_sync_armed[s] = 0u;
        g.fader_known[s] = 1u;
        set_flag(s, DAW_FADER_KNOWN, 1u);
        g.fader_pending[s] = mcu_tenth_db_to_fader(-120, g.cfg.unity_14bit); /* safe -12.0 dB */
        g.view.strip[s].fader = g.fader_pending[s];
    }

    if (g.view.touch == DAW_TOUCH_STATE_OFF) {
        daw_touch_begin(); /* begins as Clutch when the knob is held, Activity otherwise */
    } else if (g.view.touch == DAW_TOUCH_STATE_ACTIVITY && g.key_down[1]) {
        g.view.touch = DAW_TOUCH_STATE_CLUTCH; /* pressing mid-turn upgrades to a held window */
        bump(DAW_REGION_STATUS);
    }
    dt_ms = g.last_fader_turn_valid ? (g.now_ms - g.last_fader_turn_ms) : 1000u;
    g.last_fader_turn_ms = g.now_ms;
    g.last_fader_turn_valid = 1u;
    g.touch_turn_ms = g.now_ms;

    speed = (uint32_t)(detents < 0 ? -detents : detents);
    if (speed > 4u) {
        speed = 4u;
    }
    step = accel_step(detents, dt_ms, fine);
    value = (int32_t)g.fader_pending[s] + (detents > 0 ? (int32_t)(step * speed)
                                                       : -(int32_t)(step * speed));
    if (value < 0) {
        value = 0;
    }
    if (value > 16383) {
        value = 16383;
    }
    g.fader_known[s] = 1u;
    g.fader_sync_armed[s] = 0u;
    set_flag(s, DAW_FADER_KNOWN, 1u);
    g.fader_pending[s] = (uint16_t)value;
    g.pending_mask = (uint8_t)(g.pending_mask | (1u << s));
    if (g.view.strip[s].fader != (uint16_t)value) {
        g.view.strip[s].fader = (uint16_t)value;
        bump(DAW_REGION_FADER);
    }
    if ((g.now_ms - g.last_send_ms) >= g.cfg.coalesce_ms) {
        uint8_t buf[3];
        uint32_t n = mcu_build_fader(s, (uint16_t)value, buf);
        send_bytes(buf, n);
        g.pending_mask = (uint8_t)(g.pending_mask & (uint8_t)~(1u << s));
        g.last_send_ms = g.now_ms;
    }
}

void daw_fader_unity(void)
{
    uint8_t s = g.view.focused;

    if (g.view.touch == DAW_TOUCH_STATE_OFF) {
        daw_touch_begin();
    }
    g.fader_known[s] = 1u;
    g.fader_sync_armed[s] = 0u;
    set_flag(s, DAW_FADER_KNOWN, 1u);
    g.fader_pending[s] = g.cfg.unity_14bit;
    g.pending_mask = (uint8_t)(g.pending_mask | (1u << s));
    if (g.view.strip[s].fader != g.cfg.unity_14bit) {
        g.view.strip[s].fader = g.cfg.unity_14bit;
        bump(DAW_REGION_FADER);
    }
    flush_fader(s, 1);
}

void daw_select_strip(uint8_t index)
{
    if (index >= 8u) {
        return;
    }
    if (g.view.focused != index) {
        g.view.focused = index;
        bump(DAW_REGION_STRIPS);
    }
    g.select_pending = 1u;
    g.select_due_ms = g.now_ms + SELECT_SETTLE_MS;
}

void daw_bank(int8_t direction)
{
    uint8_t i;

    if (direction == 0) {
        return;
    }
    stop_fader_probe();
    g.fp8_follow_pending = 0u;
    g.fp8_scroll_active = 0u;
    if (g.view.proto == DAW_PROTO_FP8) {
        /* FP8 Prev (0x2E) / Next (0x2F) bank by 8 only when Bank mode (0x39) is active */
        send_switch(FP8_NAV_BANK);
    }
    send_switch(direction > 0 ? MCU_BANK_RIGHT : MCU_BANK_LEFT);
    g.bank_offset += (int32_t)direction * 8;
    if (g.bank_offset < 0) {
        g.bank_offset = 0;
    }
    g.view.focused = direction > 0 ? 0u : 7u;
    g.view.bank_known = 0u;
    for (i = 0u; i < 8u; ++i) {
        g.fader_known[i] = 0u;
        g.fader_sync_armed[i] = 0u;
        g.fader_sync_until[i] = 0u;
        g.view.strip[i].track_num = 0u;
        g.view.strip[i].flags = (uint8_t)(g.view.strip[i].flags & (uint8_t)~DAW_FADER_KNOWN);
    }
    for (i = 0u; i < LCD_ROWS; ++i) {
        uint8_t c;
        for (c = 0u; c < LCD_COLS; ++c) {
            g.lcd[i][c] = ' ';
            g.view.lcd_row[i][c] = ' ';
        }
    }
    derive_names();
    /* Automatically select & probe the newly landed strip after the DAW finishes paging
     * so entering Bank 2 immediately syncs its real live dB without waiting for E2. */
    g.select_pending = 1u;
    g.select_due_ms = g.now_ms + 140u;
    bump(DAW_REGION_STRIPS);
    bump(DAW_REGION_HEADER);
}

int daw_toggle(uint8_t what)
{
    uint8_t note;

    if (what == DAW_MUTE) {
        note = (uint8_t)(MCU_MUTE_BASE + g.view.focused);
    } else if (what == DAW_SOLO) {
        note = (uint8_t)(MCU_SOLO_BASE + g.view.focused);
    } else if (what == DAW_REC) {
        note = (uint8_t)(MCU_REC_BASE + g.view.focused);
    } else {
        return 0;
    }
    send_switch(note);
    set_flag(g.view.focused, what, (uint8_t)((g.view.strip[g.view.focused].flags & what) == 0u));
    return 1;
}

void daw_cycle_solo_mute(void)
{
    uint8_t s = g.view.focused;
    uint8_t flags = g.view.strip[s].flags;

    /* Rapid double-click during the 85 ms SOLO->MUTE stagger settles directly to NORMAL
     * instead of re-entering SOLO while the deferred MUTE has not fired yet. */
    if (g.pending_mute_active && g.pending_mute_strip == s) {
        g.pending_mute_active = 0u;
        return;
    }
    g.pending_mute_active = 0u;
    if ((flags & DAW_SOLO) != 0u) {
        /* SOLO -> MUTE: clear SOLO immediately, wait 85 ms for host LED echo.
         * If another track is Soloed, Studio One auto-engages Mute (and handle_led cancels
         * pending_mute); otherwise daw_frame sends MUTE cleanly once SOLO has cleared. */
        send_switch((uint8_t)(MCU_SOLO_BASE + s));
        set_flag(s, DAW_SOLO, 0u);
        if ((flags & DAW_MUTE) == 0u) {
            g.pending_mute_active = 1u;
            g.pending_mute_strip = s;
            g.pending_mute_due_ms = g.now_ms + 85u;
        }
    } else if ((flags & DAW_MUTE) != 0u) {
        /* MUTE -> NORMAL */
        send_switch((uint8_t)(MCU_MUTE_BASE + s));
        set_flag(s, DAW_MUTE, 0u);
    } else {
        /* NORMAL -> SOLO */
        send_switch((uint8_t)(MCU_SOLO_BASE + s));
        set_flag(s, DAW_SOLO, 1u);
    }
}

int daw_auto_mode(uint8_t mode)
{
    uint8_t note;

    switch (mode) {
    case DAW_AUTO_READ:
        note = MCU_AUTO_READ;
        break;
    case DAW_AUTO_WRITE:
        if ((g.view.transport & (DAW_TP_PLAY | DAW_TP_REC)) != 0u) {
            return 0; /* never arm Write while the transport rolls or records */
        }
        note = MCU_AUTO_WRITE;
        break;
    case DAW_AUTO_TRIM:
        note = MCU_AUTO_TRIM;
        break;
    case DAW_AUTO_TOUCH:
        note = MCU_AUTO_TOUCH;
        break;
    case DAW_AUTO_LATCH:
        note = MCU_AUTO_LATCH;
        break;
    default:
        return 0;
    }
    send_switch(note);
    g.view.auto_mode = mode;
    bump(DAW_REGION_STATUS);
    return 1;
}

void daw_transport(uint8_t note)
{
    send_switch(note);
    if (note == MCU_CYCLE) {
        g.view.transport = (uint8_t)(g.view.transport ^ DAW_TP_CYCLE);
        bump(DAW_REGION_STATUS);
    }
}

void daw_vpot_turn(int32_t detents, int fine)
{
    uint8_t buf[3];
    uint32_t n;
    int32_t d = detents;

    if (d == 0) {
        return;
    }
    if (fine) {
        d = d > 0 ? 1 : -1;
    }
    n = mcu_build_vpot(g.view.focused, d, buf);
    send_bytes(buf, n);
}

void daw_vpot_push(uint8_t strip)
{
    if (strip >= 8u) {
        return;
    }
    send_switch((uint8_t)(MCU_VPOT_BASE + strip));
}

void daw_jog(int32_t detents, int fine)
{
    uint8_t buf[3];
    uint32_t n;
    int32_t d = detents;

    if (d == 0) {
        return;
    }
    if (fine) {
        d = d > 0 ? 1 : -1;
    }
    /* In PreSonus FaderPort 8 native mode, CC 0x3C scrubs timeline only when Scroll mode is lit */
    if (g.view.proto == DAW_PROTO_FP8 && !g.fp8_scroll_active) {
        send_switch(FP8_NAV_SCROLL);
        g.fp8_scroll_active = 1u;
    }
    n = mcu_build_jog(d, buf);
    send_bytes(buf, n);
}

void daw_rewind(int32_t detents)
{
    uint8_t want;

    if (detents == 0) {
        return;
    }
    want = (detents < 0) ? MCU_REWIND : MCU_FAST_FWD;
    if (g.rew_note != 0u && g.rew_note != want) {
        send_switch_state(g.rew_note, 0u);
        g.rew_note = 0u;
    }
    if (g.rew_note == 0u) {
        send_switch_state(want, 1u);
        g.rew_note = want;
    }
    g.rew_off_ms = g.now_ms + 55u;
}

void daw_assign(uint8_t which)
{
    if (which < MCU_ASSIGN_TRACK || which > MCU_ASSIGN_LAST) {
        return;
    }
    send_switch(which);
    g.view.assign_mode = which;
    bump(DAW_REGION_STATUS);
}

int32_t daw_bank_offset(void)
{
    return g.bank_offset;
}

const daw_view *daw_view_get(void)
{
    return &g.view;
}

const daw_config *daw_config_get(void)
{
    return &g.cfg;
}

int daw_config_set(const daw_config *cfg)
{
    if (!cfg) {
        return 0;
    }
    g.cfg = *cfg;
    config_sanitize(&g.cfg);
    g.config_dirty = 1u;
    g.config_dirty_ms = g.now_ms;
    bump(DAW_REGION_STATUS);
    return 1;
}

/* ---- lifecycle ----------------------------------------------------------------------- */

void daw_init(const resona_platform *P, uint32_t store_offset, uint32_t store_cap)
{
    uint8_t i;

    zero(&g, (uint32_t)sizeof g);
    g.P = P;
    g.store_offset = store_offset;
    g.store_cap = store_cap;
    daw_config_defaults(&g.cfg);
    if (store_cap >= (uint32_t)sizeof(store_head) + (uint32_t)sizeof(daw_config)) {
        daw_config loaded;
        if (daw_store_load(P, store_offset, store_cap, &loaded) == 0) {
            g.cfg = loaded;
            config_sanitize(&g.cfg);
        }
    }
    for (i = 0u; i < DAW_REGION_COUNT; ++i) {
        g.view.region_seq[i] = 1u;
    }
    g.view.generation = 1u;
    g.view.link = DAW_LINK_NONE;
    g.view.focused = 0u;
    g.mcu_dev = 0x14u; /* default Mackie Control Pro; auto-tracks host SysEx device byte */
    for (i = 0u; i < 8u; ++i) {
        uint8_t c;
        g.fader_pending[i] = g.cfg.unity_14bit;
        g.view.strip[i].fader = g.cfg.unity_14bit;
        g.view.strip[i].flags = 0u;
        for (c = 0u; c < LCD_COLS; ++c) {
            g.lcd[0][c] = ' ';
            g.lcd[1][c] = ' ';
            g.view.lcd_row[0][c] = ' ';
            g.view.lcd_row[1][c] = ' ';
        }
    }
}

void daw_event(const resona_app_event *ev)
{
    if (!g.P || !ev) {
        return;
    }
    if ((int32_t)(ev->time_ms - g.now_ms) > 0) {
        g.now_ms = ev->time_ms;
    }

    switch (ev->kind) {
    case RESONA_APP_EV_MIDI: {
        mcu_in m;
        g.out_port = (uint8_t)ev->u.midi.port;
        if (ev->u.midi.len >= 5u && ev->u.midi.data &&
            ev->u.midi.data[0] == 0xF0u && ev->u.midi.data[1] == 0x00u &&
            ev->u.midi.data[2] == 0x00u && ev->u.midi.data[3] == 0x66u) {
            uint8_t d = ev->u.midi.data[4];
            if (d == 0x10u || d == 0x14u || d == 0x15u) {
                g.mcu_dev = d;
            }
        }
        if (handle_mcu_handshake(ev->u.midi.data, ev->u.midi.len)) {
            if (ev->u.midi.len >= 6u && ev->u.midi.data[5] != 0x0Fu) {
                g.heard = 1u;
                g.last_rx_ms = g.now_ms;
                refresh_link();
            }
            break;
        }
        if (mcu_parse(ev->u.midi.data, ev->u.midi.len, &m)) {
            /* Only genuine MCU messages mark the host link live (ignore stray CC 123/121). */
            g.heard = 1u;
            g.last_rx_ms = g.now_ms;
            switch (m.kind) {
            case MCU_IN_LCD:
                apply_lcd(&m);
                break;
            case MCU_IN_FP8_TEXT:
                apply_fp8_text(&m);
                break;
            case MCU_IN_FP8_MODE:
                if (g.view.proto != DAW_PROTO_FP8) {
                    g.view.proto = DAW_PROTO_FP8;
                    bump(DAW_REGION_STATUS);
                }
                break;
            case MCU_IN_FADER:
                handle_fader(&m);
                break;
            case MCU_IN_METER:
                handle_meter(&m);
                break;
            case MCU_IN_LED:
                handle_led(&m);
                break;
            case MCU_IN_VPOT_RING:
                if (m.strip < 8u && g.view.strip[m.strip].vpot_ring != m.value) {
                    g.view.strip[m.strip].vpot_ring = m.value;
                    bump(DAW_REGION_STRIPS);
                }
                break;
            default:
                break;
            }
            refresh_link();
        }
        break;
    }
    case RESONA_APP_EV_KEY: {
        uint8_t k;
        if (ev->u.key.key >= 2u) {
            break;
        }
        k = ev->u.key.key;
        g.key_down[k] = ev->u.key.down ? 1u : 0u;
        g.view.fine_active = (uint8_t)(g.key_down[0] || g.key_down[1]);
        bump(DAW_REGION_STATUS);
        if (!ev->u.key.down && k == 1u && g.view.touch == DAW_TOUCH_STATE_CLUTCH) {
            daw_touch_end(); /* letting go of the knob ends the write window */
        }
        break;
    }
    case RESONA_APP_EV_CHANGED:
        if (ev->u.changed.what == RESONA_CHANGED_USB && ev->u.changed.index == 0u) {
            daw_link_down();
        }
        break;
    default:
        break;
    }
}

void daw_frame(uint32_t ms)
{
    uint8_t s;
    uint8_t dirty_meter = 0u;

    if (!g.P) {
        return;
    }
    g.now_ms += ms;
    refresh_link();

    /* Level meters: the host sends a level, we let it fall. */
    g.decay_acc = (uint16_t)(g.decay_acc + ms);
    while (g.decay_acc >= METER_DECAY_MS) {
        g.decay_acc = (uint16_t)(g.decay_acc - METER_DECAY_MS);
        for (s = 0u; s < 8u; ++s) {
            if (g.view.strip[s].meter > 0u) {
                g.view.strip[s].meter--;
                dirty_meter = 1u;
            }
        }
    }
    g.peak_acc = (uint16_t)(g.peak_acc + ms);
    while (g.peak_acc >= PEAK_DECAY_MS) {
        g.peak_acc = (uint16_t)(g.peak_acc - PEAK_DECAY_MS);
        for (s = 0u; s < 8u; ++s) {
            if (g.view.strip[s].peak > 0u) {
                g.view.strip[s].peak--;
            }
        }
    }
    for (s = 0u; s < 8u; ++s) {
        if ((g.view.strip[s].flags & DAW_CLIP) != 0u && time_reached(g.now_ms, g.clip_until[s])) {
            set_flag(s, DAW_CLIP, 0u);
        }
    }
    if (dirty_meter) {
        bump(DAW_REGION_METER);
    }

    if (g.view.touch == DAW_TOUCH_STATE_ACTIVITY &&
        (g.now_ms - g.touch_turn_ms) >= g.cfg.touch_hold_ms) {
        daw_touch_end();
    }

    for (s = 0u; s < 8u; ++s) {
        flush_fader(s, 0);
    }

    if (g.probe_active &&
        (time_reached(g.now_ms, g.probe_off_ms) || g.fader_known[g.probe_strip])) {
        stop_fader_probe();
    }

    if (g.rew_note != 0u && time_reached(g.now_ms, g.rew_off_ms)) {
        send_switch_state(g.rew_note, 0u);
        g.rew_note = 0u;
    }

    if (g.pending_mute_active && time_reached(g.now_ms, g.pending_mute_due_ms)) {
        uint8_t ms_strip = g.pending_mute_strip;
        g.pending_mute_active = 0u;
        if (g.heard && (g.view.strip[ms_strip].flags & DAW_MUTE) == 0u) {
            send_switch((uint8_t)(MCU_MUTE_BASE + ms_strip));
            set_flag(ms_strip, DAW_MUTE, 1u);
        }
    }

    if (g.fp8_follow_pending == 1u && time_reached(g.now_ms, g.fp8_follow_due_ms)) {
        uint8_t any_sel = 0u;
        for (s = 0u; s < 8u; ++s) {
            if ((g.view.strip[s].flags & DAW_SELECT) != 0u) {
                any_sel = 1u;
                break;
            }
        }
        if (!any_sel && g.view.proto == DAW_PROTO_FP8) {
            if (g.fp8_bank_led) {
                /* Bank mode (0x39) is ALREADY lit: do NOT toggle it off; push Encoder (0x53)
                 * directly to snap instantly to any track (1..999, forward or back). */
                g.fp8_follow_pending = 0u;
                g.fp8_follow_armed = 0u;
                send_switch(FP8_NAV_ENC_PUSH);
            } else {
                /* Stage 1: engage Bank mode (0x39), wait 25 ms before Encoder Push */
                send_switch(FP8_NAV_BANK);
                g.fp8_bank_led = 1u;
                g.fp8_scroll_active = 0u;
                g.fp8_follow_pending = 2u;
                g.fp8_follow_due_ms = g.now_ms + 25u;
            }
        } else {
            g.fp8_follow_pending = 0u;
        }
    } else if (g.fp8_follow_pending == 2u && time_reached(g.now_ms, g.fp8_follow_due_ms)) {
        uint8_t any_sel = 0u;
        g.fp8_follow_pending = 0u;
        g.fp8_follow_armed = 0u;
        for (s = 0u; s < 8u; ++s) {
            if ((g.view.strip[s].flags & DAW_SELECT) != 0u) {
                any_sel = 1u;
                break;
            }
        }
        if (!any_sel && g.view.proto == DAW_PROTO_FP8) {
            /* Stage 2: push Session Navigator Encoder (0x53) -> scroll selected track into view */
            send_switch(FP8_NAV_ENC_PUSH);
        }
    }

    if (g.select_pending && time_reached(g.now_ms, g.select_due_ms)) {
        uint8_t f = g.view.focused;
        g.select_pending = 0u;
        g.select_sent_ms = g.now_ms;
        send_switch((uint8_t)(MCU_SELECT_BASE + f));
        if (!g.fader_known[f] && g.heard) {
            /* 65 ms Touch-Hold probe prompts Studio One / Cubase to display live dB on
             * LCD row 1 before the user turns E2 (zero Pitch Bend -> zero automation). */
            start_fader_probe(f);
        }
    }

    if (g.config_dirty && (g.now_ms - g.config_dirty_ms) >= CONFIG_SAVE_MS) {
        if (daw_store_save(g.P, g.store_offset, g.store_cap, &g.cfg) == 0) {
            g.config_dirty = 0u;
        } else {
            g.config_dirty_ms = g.now_ms; /* retry later, never in a loop */
        }
    }
}
