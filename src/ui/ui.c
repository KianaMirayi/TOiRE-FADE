/* ui.c -- TOiRE-FADE single-page 320x172 RGB565 console UI and gesture router.
 *
 * Pure, conflict-free mouse + two-encoder mixing console (zero modes/menus):
 *   - Track selection is handled by the user's mouse in the DAW.
 *   - E1 (SELECTOR):
 *       Turn  : Rewind (CCW) / Forward (CW) via MCU/FP8 Jog
 *       Click : cycle SOLO -> MUTE -> NORMAL
 *       Long  : toggle Loop / Cycle (0x56)
 *   - E2 (CUSTOMIZE):
 *       Turn  : adjust fader (velocity-accelerated normally; 0.1 dB step in FINE mode)
 *       Click : Play / Stop (0 ms latency)
 *       Long  : toggle FINE (0.1 dB) precision mode
 */
#include "ui.h"

#include <resona/font.h>
#include <resona/rgb.h>
#include <resona/ui.h>

#include "../mcu/mcu_map.h"
#include "ui_theme.h"

/* ---- Constants ----------------------------------------------------------------------- */

#define TOAST_DURATION_MS  1100u
#define SCRUB_BADGE_MS      400u

/* ---- Small Utility Helpers ----------------------------------------------------------- */

static void copy_str(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!dst || cap == 0u) {
        return;
    }
    if (src) {
        while (src[i] && i + 1u < cap) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static int ui_time_reached(uint32_t now, uint32_t due)
{
    return (int32_t)(now - due) >= 0;
}

static void show_toast(ui_state *st, const char *msg, uint8_t alert)
{
    copy_str(st->toast_text, sizeof(st->toast_text), msg);
    st->toast_alert = alert;
    st->toast_active = 1u;
    st->toast_until = st->now_ms + TOAST_DURATION_MS;
    st->full_dirty = 1u;
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static int looks_like_db(const char *s)
{
    uint32_t i = 0u;
    int has_dig = 0;
    int has_dot = 0;

    if (!s || s[0] == '\0') {
        return 0;
    }
    if (s[i] == '-' || s[i] == '+') {
        ++i;
    }
    if ((s[i] == 'i' || s[i] == 'I') &&
        (s[i + 1u] == 'n' || s[i + 1u] == 'N') &&
        (s[i + 2u] == 'f' || s[i + 2u] == 'F')) {
        return 1;
    }
    if ((s[i] == 'o' || s[i] == 'O') && (s[i + 1u] == 'o' || s[i + 1u] == 'O')) {
        return 1;
    }
    if (s[i] < '0' || s[i] > '9') {
        return 0;
    }
    while (s[i]) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            has_dig = 1;
            ++i;
        } else if (c == '.' && !has_dot) {
            has_dot = 1;
            ++i;
        } else if (c == ' ') {
            ++i;
        } else if ((c == 'd' || c == 'D') && (s[i + 1u] == 'b' || s[i + 1u] == 'B')) {
            i += 2u;
            while (s[i] == ' ') {
                ++i;
            }
            return (s[i] == '\0' && has_dig) ? 1 : 0;
        } else {
            return 0;
        }
    }
    return (has_dig && has_dot) ? 1 : 0;
}

static int is_alnum_ch(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/* Extract a compact dB token (e.g. "-6.0 dB", "+1.5dB", "-inf dB") from a 56-char LCD row. */
static int extract_db_from_row(const char row[56], char *out, uint32_t cap)
{
    char full[57];
    uint32_t i = 0u;

    ui_trim_copy(full, sizeof(full), row, 56u);
    if (full[0] == '\0') {
        return 0;
    }
    while (full[i]) {
        char c = full[i];
        char next = full[i + 1u];
        int boundary = (i == 0u || !is_alnum_ch(full[i - 1u]));
        int is_num = boundary &&
                     (((c == '-' || c == '+') &&
                       ((next >= '0' && next <= '9') || next == 'i' || next == 'I' ||
                        next == 'o' || next == 'O')) ||
                      (c >= '0' && c <= '9'));
        if (is_num) {
            uint32_t start = i;
            uint32_t end = i;
            while (full[end] && (end - start) < 10u) {
                char e = full[end];
                if ((e >= '0' && e <= '9') || e == '.' || e == '-' || e == '+' ||
                    e == ' ' || e == 'd' || e == 'B' || e == 'D' || e == 'b' ||
                    e == 'i' || e == 'n' || e == 'f' || e == 'I' || e == 'N' || e == 'F' ||
                    e == 'o' || e == 'O') {
                    ++end;
                } else {
                    break;
                }
            }
            ui_trim_copy(out, cap, full + start, end - start);
            if (looks_like_db(out)) {
                return 1;
            }
            i = end;
            continue;
        }
        ++i;
    }
    return 0;
}

/* Standard MCU 14-bit fader taper (0..16383) -> tenths of a dB, anchored at cfg->unity_14bit = 0.0 dB. */
static int32_t mcu_fader_to_tenth_db(uint16_t raw, uint16_t unity_cfg)
{
    int32_t u = (int32_t)(unity_cfg >= 8192u && unity_cfg < 16383u ? unity_cfg : 12288u);
    int32_t v = (int32_t)raw;

    if (v <= 16) {
        return -9999; /* -inf */
    }
    if (v >= u) {
        int32_t span = 16383 - u;
        return span > 0 ? ((v - u) * 100 + span / 2) / span : 0; /* 0.0 .. +10.0 dB */
    }
    if (v >= 8192) {
        int32_t span = u - 8192;
        return span > 0 ? -((u - v) * 100 + span / 2) / span : -100; /* -10.0 .. 0.0 dB */
    }
    if (v >= 6144) {
        return -100 - ((8192 - v) * 100 + 1024) / 2048; /* -20.0 .. -10.0 dB */
    }
    if (v >= 4096) {
        return -200 - ((6144 - v) * 100 + 1024) / 2048; /* -30.0 .. -20.0 dB */
    }
    if (v >= 2048) {
        return -300 - ((4096 - v) * 180 + 1024) / 2048; /* -48.0 .. -30.0 dB */
    }
    return -480 - ((2048 - v) * 420 + 1024) / 2048; /* -90.0 .. -48.0 dB */
}

static void format_level_text(const resona_platform *P, const daw_view *v,
                              const daw_config *cfg, char *out, uint32_t cap)
{
    uint8_t f = v->focused & 7u;
    uint16_t raw = v->strip[f].fader;
    uint8_t known = (v->strip[f].flags & DAW_FADER_KNOWN) ? 1u : 0u;
    char daw_txt[16];

    daw_txt[0] = '\0';
    if (cfg->db_source == DAW_DB_DAW) {
        ui_trim_copy(daw_txt, sizeof(daw_txt), v->strip[f].value, 7u);
        if (looks_like_db(daw_txt)) {
            copy_str(out, cap, daw_txt);
            return;
        }
        if (daw_txt[0] != '\0' || v->touch != DAW_TOUCH_STATE_OFF) {
            if (extract_db_from_row(v->lcd_row[1], daw_txt, sizeof(daw_txt))) {
                copy_str(out, cap, daw_txt);
                return;
            }
        }
    }

    if (!known) {
        copy_str(out, cap, "--- dB");
        return;
    }

    if (cfg->db_source == DAW_DB_OFF) {
        uint32_t pct = ((uint32_t)raw * 100u + 8191u) / 16383u;
        P->format(out, cap, "%u%%", (unsigned)pct);
        return;
    }

    {
        int32_t tenths = mcu_fader_to_tenth_db(raw, cfg->unity_14bit);
        if (tenths <= -900) {
            copy_str(out, cap, "-inf dB");
        } else if (tenths >= 0) {
            if (tenths == 0) {
                copy_str(out, cap, "0.0 dB");
            } else {
                P->format(out, cap, "+%d.%d dB", (int)(tenths / 10), (int)(tenths % 10));
            }
        } else {
            int32_t mag = -tenths;
            P->format(out, cap, "-%d.%d dB", (int)(mag / 10), (int)(mag % 10));
        }
    }
}

static int32_t strip_track_num(const daw_view *v, uint8_t strip)
{
    int32_t base;

    if (strip < 8u && v->strip[strip].track_num > 0u) {
        return (int32_t)v->strip[strip].track_num;
    }
    base = daw_bank_offset();
    if (base < 0) {
        base = 0;
    }
    return base + (int32_t)strip + 1;
}

static void format_track_name(const resona_platform *P, const daw_view *v,
                              uint8_t strip, char *out, uint32_t cap)
{
    ui_trim_copy(out, cap, v->strip[strip].name, 11u);
    if (out[0] == '\0') {
        int32_t num = strip_track_num(v, strip);
        if (num >= 1 && num <= 999) {
            P->format(out, cap, "Trk %d", (int)num);
        } else {
            P->format(out, cap, "Ch %u", (unsigned)(strip + 1u));
        }
    }
}

static const char *auto_mode_label(uint8_t mode)
{
    switch (mode) {
    case DAW_AUTO_READ:  return "READ";
    case DAW_AUTO_WRITE: return "WRITE";
    case DAW_AUTO_TRIM:  return "TRIM";
    case DAW_AUTO_TOUCH: return "TOUCH";
    case DAW_AUTO_LATCH: return "LATCH";
    default:             return "AUTO";
    }
}

static uint16_t auto_mode_color(uint8_t mode)
{
    switch (mode) {
    case DAW_AUTO_READ:  return COL_GREEN;
    case DAW_AUTO_WRITE: return COL_RED;
    case DAW_AUTO_TRIM:  return COL_AMBER;
    case DAW_AUTO_TOUCH: return COL_PURPLE;
    case DAW_AUTO_LATCH: return COL_BLUE;
    default:             return COL_TEXT_DIM;
    }
}

/* ---- RGB Status Light Sync ----------------------------------------------------------- */

enum {
    RGB_ST_UNSET = 0,
    RGB_ST_NO_HOST,
    RGB_ST_WRITE_TOUCH,
    RGB_ST_REC,
    RGB_ST_FINE,
    RGB_ST_SOLO,
    RGB_ST_PLAY,
    RGB_ST_IDLE
};

static void update_rgb(ui_state *st, const daw_view *v)
{
    uint8_t want;
    resona_rgb_config c;

    if (!st->P || !st->P->rgb_set) {
        return;
    }
    if (v->link == DAW_LINK_NO_HOST) {
        want = RGB_ST_NO_HOST;
    } else if (v->touch != 0u) {
        want = RGB_ST_WRITE_TOUCH;
    } else if ((v->transport & DAW_TP_REC) != 0u) {
        want = RGB_ST_REC;
    } else if (st->fine_mode) {
        want = RGB_ST_FINE;
    } else if ((v->strip[v->focused & 7u].flags & DAW_SOLO) != 0u) {
        want = RGB_ST_SOLO;
    } else if ((v->transport & DAW_TP_PLAY) != 0u) {
        want = RGB_ST_PLAY;
    } else {
        want = RGB_ST_IDLE;
    }

    if (want == st->last_rgb_state) {
        return;
    }
    st->last_rgb_state = want;

    switch (want) {
    case RGB_ST_NO_HOST:
        c = resona_rgb_solid(255u, 150u, 20u, 96u);
        c.animation = RESONA_RGB_BREATHE;
        c.period_ms = 2000u;
        break;
    case RGB_ST_WRITE_TOUCH:
        c = resona_rgb_solid(36u, 232u, 110u, 190u); /* calm studio green while adjusting fader */
        break;
    case RGB_ST_REC:
        c = resona_rgb_solid(255u, 24u, 24u, 200u);
        c.animation = RESONA_RGB_BREATHE;
        c.period_ms = 700u;
        break;
    case RGB_ST_FINE:
        c = resona_rgb_solid(255u, 190u, 36u, 140u); /* warm amber in FINE 0.1 dB mode */
        break;
    case RGB_ST_SOLO:
        c = resona_rgb_solid(255u, 190u, 24u, 150u);
        break;
    case RGB_ST_PLAY:
        c = resona_rgb_solid(36u, 224u, 96u, 130u);
        break;
    default:
        c = resona_rgb_solid(36u, 185u, 210u, 72u);
        break;
    }
    st->P->rgb_set(&c);
}

/* ---- Gesture Routing ----------------------------------------------------------------- */

static void trigger_rewind(ui_state *st, int32_t delta)
{
    if (delta == 0) {
        return;
    }
    daw_rewind(delta);
    st->scrub_dir = (delta < 0) ? -1 : 1;
    st->scrub_active = 1u;
    st->scrub_until = st->now_ms + SCRUB_BADGE_MS;
    st->full_dirty = 1u;
}

void ui_gesture(ui_state *st, const gesture *g)
{
    const daw_view *v;

    if (!st || !g || g->kind == G_NONE) {
        return;
    }
    v = daw_view_get();

    if (g->kind == G_HOLD_END && g->encoder == 1u) {
        daw_touch_end();
        return;
    }
    if (g->kind == G_HOLD_BEGIN || g->kind == G_HOLD_END) {
        return;
    }

    if (g->encoder == 0u) {
        /* E1 (SELECTOR): Turn = Rewind/Forward, Click = SOLO->MUTE->NORMAL, Long = Loop */
        if (g->kind == G_TURN || g->kind == G_HOLD_TURN) {
            trigger_rewind(st, g->value);
        } else if (g->kind == G_CLICK) {
            daw_cycle_solo_mute();
        } else if (g->kind == G_LONG) {
            daw_transport(MCU_CYCLE);
            show_toast(st, (daw_view_get()->transport & DAW_TP_CYCLE) ? "LOOP ON" : "LOOP OFF", 0u);
        }
    } else {
        /* E2 (CUSTOMIZE): Turn = Fader (accel or 0.1 dB fine), Click = Play/Stop, Long = Fine toggle */
        if (g->kind == G_TURN || g->kind == G_HOLD_TURN) {
            daw_fader_turn(g->value, st->fine_mode ? 1 : 0);
        } else if (g->kind == G_CLICK) {
            daw_transport((v->transport & DAW_TP_PLAY) ? MCU_STOP : MCU_PLAY);
        } else if (g->kind == G_LONG) {
            st->fine_mode = st->fine_mode ? 0u : 1u;
            st->full_dirty = 1u;
        }
    }
}

/* ---- Rendering: Header & Footer ------------------------------------------------------ */

static void draw_header(const ui_state *st, const resona_ui *ui, const daw_view *v)
{
    char buf[20];
    int32_t trk;
    uint16_t link_col;
    uint8_t scrubbing = (st->scrub_active && st->scrub_dir != 0 &&
                         !ui_time_reached(st->now_ms, st->scrub_until)) ? 1u : 0u;

    ui_fill(ui, 0, 0, UI_W, 21, COL_HEADER);
    ui_fill(ui, 0, 21, UI_W, 1, COL_BORDER);

    /* Left badge: FADER (normal) or FINE (amber highlight) */
    if (st->fine_mode) {
        ui_pill(ui, 4, 3, 44, 15, COL_AMBER, COL_WHITE, COL_DARK_TEXT, "FINE");
    } else {
        ui_pill(ui, 4, 3, 44, 15, COL_CYAN, COL_CYAN, COL_DARK_TEXT, "FADER");
    }

    /* Global Track Number indicator (#1, #9, #13, #16...) */
    trk = strip_track_num(v, (uint8_t)(v->focused & 7u));
    st->P->format(buf, sizeof(buf), "#%d", (int)trk);
    ui_text(ui, 53, 7, 1, COL_CYAN, buf);

    /* Center: Automation Mode pill + Live action/mode badge */
    {
        uint16_t acol = auto_mode_color(v->auto_mode);
        uint16_t abg = (v->auto_mode == DAW_AUTO_WRITE) ? COL_RED : COL_SURFACE;
        uint16_t afg = (v->auto_mode == DAW_AUTO_WRITE) ? COL_WHITE : acol;
        ui_pill(ui, 90, 3, 42, 15, abg, acol, afg, auto_mode_label(v->auto_mode));
    }

    if (scrubbing) {
        ui_pill(ui, 136, 3, 52, 15, COL_CYAN, COL_WHITE, COL_DARK_TEXT,
                st->scrub_dir < 0 ? "<< REW" : "FF >>");
    } else if (v->touch != DAW_TOUCH_STATE_OFF) {
        const char *tlabel = st->fine_mode ? "FINE 0.1" : "ACTIVE";
        ui_pill(ui, 136, 3, 56, 15, COL_GREEN, COL_WHITE, COL_DARK_TEXT, tlabel);
    } else if (st->fine_mode) {
        ui_pill(ui, 136, 3, 52, 15, COL_AMBER_DIM, COL_AMBER, COL_AMBER, "0.1 dB");
    } else if ((v->transport & DAW_TP_CYCLE) != 0u) {
        ui_pill(ui, 136, 3, 44, 15, COL_CYAN_DIM, COL_CYAN, COL_CYAN, "LOOP");
    }

    /* Right: Transport state + Link indicator */
    if ((v->transport & DAW_TP_REC) != 0u) {
        ui_pill(ui, 210, 3, 30, 15, COL_RED, COL_RED, COL_WHITE, "REC");
    } else if ((v->transport & DAW_TP_PLAY) != 0u) {
        ui_pill(ui, 210, 3, 30, 15, COL_GREEN_DIM, COL_GREEN, COL_GREEN, "PLY");
    } else {
        ui_pill(ui, 210, 3, 30, 15, COL_SURFACE, COL_BORDER, COL_TEXT_MUTE, "STP");
    }

    if (v->link == DAW_LINK_OK) {
        link_col = COL_GREEN;
        ui_pill(ui, 244, 3, 72, 15, COL_SURFACE, link_col, link_col,
                v->proto == DAW_PROTO_FP8 ? "FP8 LIVE" : "MCU LIVE");
    } else if (v->link == DAW_LINK_STALE) {
        link_col = COL_CYAN;
        ui_pill(ui, 244, 3, 72, 15, COL_SURFACE, link_col, link_col,
                v->proto == DAW_PROTO_FP8 ? "FP8 IDLE" : "MCU IDLE");
    } else if (v->link == DAW_LINK_NO_HOST) {
        link_col = COL_RED;
        ui_pill(ui, 244, 3, 72, 15, COL_RED_DIM, link_col, COL_WHITE, "NO HOST");
    } else {
        ui_pill(ui, 244, 3, 72, 15, COL_SURFACE, COL_BORDER, COL_TEXT_DIM, "WAIT DAW");
    }
}

static void draw_footer(const resona_ui *ui, const char *hint, uint16_t text_col)
{
    ui_fill(ui, 0, 154, UI_W, 1, COL_BORDER);
    ui_fill(ui, 0, 155, UI_W, 17, COL_HEADER);
    ui_text(ui, 6, 160, 1, text_col, hint);
}

/* ---- Rendering: FADER Console -------------------------------------------------------- */

static int32_t fader_val_to_x(uint16_t raw, int32_t sx, int32_t sw)
{
    return sx + (int32_t)((uint32_t)raw * (uint32_t)(sw - 1) / 16383u);
}

static uint16_t db_tenths_to_raw(int32_t tenths, uint16_t unity_cfg)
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
    return (uint16_t)clamp_i32(raw, 0, 16383);
}

static void draw_fader_bay(const ui_state *st, const resona_ui *ui,
                           const daw_view *v, const daw_config *cfg)
{
    uint8_t f = v->focused & 7u;
    uint16_t raw = v->strip[f].fader;
    uint8_t known = (v->strip[f].flags & DAW_FADER_KNOWN) ? 1u : 0u;
    uint8_t touching = (v->touch != DAW_TOUCH_STATE_OFF) ? 1u : 0u;
    uint8_t scrubbing = (st->scrub_active && st->scrub_dir != 0 &&
                         !ui_time_reached(st->now_ms, st->scrub_until)) ? 1u : 0u;
    uint16_t unity_raw = (cfg->unity_14bit >= 8192u && cfg->unity_14bit < 16383u)
                             ? cfg->unity_14bit : 12288u;
    int32_t tx = 8, ty = 81, tw = 304, th = 69;
    int32_t sx = 18, sy = 107, sw = 284, sh = 19;
    int32_t unity_x = fader_val_to_x(unity_raw, sx, sw);
    int32_t cap_cx  = fader_val_to_x(raw, sx + 7, sw - 14);
    int32_t knob_x  = cap_cx - 7;

    /* Calm studio green while adjusting; warm amber accent in FINE mode */
    uint16_t border_col = touching ? COL_GREEN
                                   : (st->fine_mode
                                          ? COL_AMBER
                                          : (known ? COL_BORDER : COL_AMBER_DIM));
    uint16_t fill_col   = touching ? COL_GREEN
                                   : (st->fine_mode
                                          ? COL_AMBER
                                          : (known ? COL_CYAN : COL_TEXT_MUTE));
    uint16_t cap_col    = touching ? COL_GREEN : (known ? COL_TEXT : COL_TEXT_DIM);

    /* Mixing-standard 3 dB scale graduations (-oo, -36 .. +9 in exact 3 dB increments) */
    static const int16_t kTicksDb[17] = {
        -999, -360, -300, -240, -210, -180, -150, -120, -90, -60, -30, 0, 30, 60, 90, 100, -999
    };
    static const char *const kTickLabels[16] = {
        "-oo", "-36", 0, "-24", 0, 0, 0, "-12", 0, "-6", "-3", "0", "+3", "+6", "+9", 0
    };
    uint8_t m;

    ui_panel(ui, tx, ty, tw, th, COL_SURFACE, border_col);

    /* Top 3 dB scale labels + major & minor ticks (y=86..104) and mirror ticks below (y=129..133) */
    for (m = 0u; m < 16u; ++m) {
        uint16_t mraw = db_tenths_to_raw((int32_t)kTicksDb[m], unity_raw);
        int32_t mx = fader_val_to_x(mraw, sx, sw);
        uint8_t is_unity = (kTicksDb[m] == 0);
        uint8_t is_major = (kTickLabels[m] != 0);
        uint8_t is_hot   = (kTicksDb[m] >= 90);
        uint16_t tcol = is_unity ? COL_AMBER
                                 : (is_hot ? COL_AMBER
                                           : (kTicksDb[m] >= -120 ? COL_TEXT_DIM : COL_TEXT_MUTE));

        if (is_major) {
            if (m == 0u) {
                ui_text(ui, sx - 2, 86, 1, tcol, kTickLabels[m]);
            } else if (m == 14u) {
                ui_text_right(ui, sx + sw + 3, 86, 1, tcol, kTickLabels[m]);
            } else {
                ui_text_center(ui, mx, 86, 1, tcol, kTickLabels[m]);
            }
            ui_fill(ui, mx, is_unity ? 96 : 98, is_unity ? 2 : 1, is_unity ? 8 : 6, tcol);
            ui_fill(ui, mx, 129, is_unity ? 2 : 1, is_unity ? 5 : 4, tcol);
        } else {
            ui_fill(ui, mx, 100, 1, 4, COL_BORDER_HI);
            ui_fill(ui, mx, 129, 1, 2, COL_BORDER);
        }
    }

    /* Recessed track groove */
    ui_panel(ui, sx, sy, sw, sh, COL_SLOT, COL_BORDER);

    /* Active level bar from left edge up to fader cap center */
    if (cap_cx > sx + 2) {
        ui_fill(ui, sx + 2, sy + 4, cap_cx - (sx + 2), sh - 8, fill_col);
    }

    /* Glowing 0 dB unity hairline inside groove */
    ui_fill(ui, unity_x, sy + 1, 2, sh - 2, COL_AMBER);

    /* Tall studio metallic fader cap with center pointer aligned to 3 dB ruler */
    ui_panel(ui, knob_x, sy - 4, 14, sh + 8, cap_col, COL_BG);
    ui_fill(ui, knob_x + 6, sy - 3, 2, sh + 6, touching ? COL_WHITE : COL_BG);

    /* Bottom status line inside fader bay (y=138) */
    ui_text(ui, 16, 138, 1, COL_TEXT_MUTE, "3 dB / STEP");
    if (scrubbing) {
        ui_text_right(ui, 304, 138, 1, COL_CYAN,
                      st->scrub_dir < 0 ? "<< REWIND" : "FORWARD >>");
    } else if (touching) {
        ui_text_right(ui, 304, 138, 1, COL_GREEN,
                      st->fine_mode ? "FINE (0.1 dB)" : "ADJUSTING");
    } else if (st->fine_mode) {
        ui_text_right(ui, 304, 138, 1, COL_AMBER, "FINE MODE (0.1 dB)");
    } else if (!known) {
        ui_text_right(ui, 304, 138, 1, COL_AMBER, "SYNCING LEVEL...");
    } else {
        ui_text_right(ui, 304, 138, 1, COL_TEXT_DIM, "UNITY = 0.0 dB");
    }
}

static void draw_page_fader(const ui_state *st, const resona_ui *ui,
                            const daw_view *v, const daw_config *cfg)
{
    uint8_t f = v->focused & 7u;
    uint8_t flags = v->strip[f].flags;
    uint8_t loop_on = (v->transport & DAW_TP_CYCLE) ? 1u : 0u;
    int32_t first_trk = strip_track_num(v, 0u);
    int32_t last_trk = strip_track_num(v, 7u);
    int32_t cur_trk = strip_track_num(v, f);
    char name[16];
    char level[20];
    char trk_tag[20];
    uint8_t i;
    uint32_t name_len = 0u;

    ui_fill(ui, 0, 22, UI_W, 132, COL_BG);

    /* Hero Track Name (3x scale for <= 9 chars, 2x scale for 10+ chars so level never overlaps) */
    format_track_name(st->P, v, f, name, sizeof(name));
    while (name[name_len]) {
        ++name_len;
    }
    if (name_len <= 9u) {
        ui_text(ui, 10, 24, 3, COL_TEXT, name);
    } else {
        ui_text(ui, 10, 27, 2, COL_TEXT, name);
    }

    /* Level / dB Readout (right-aligned, 2x scale, calm studio green while adjusting) */
    format_level_text(st->P, v, cfg, level, sizeof(level));
    ui_text_right(ui, 310, 27, 2,
                  (v->touch != DAW_TOUCH_STATE_OFF)
                      ? COL_GREEN
                      : (st->fine_mode
                             ? COL_AMBER
                             : ((flags & DAW_FADER_KNOWN) ? COL_CYAN : COL_AMBER)),
                  level);

    /* Global Track Number directly underneath the Track Name (e.g. TRK 1, TRK 9, TRK 16) */
    st->P->format(trk_tag, sizeof(trk_tag), "TRK %d", (int)cur_trk);
    ui_text(ui, 10, 49, 1, COL_CYAN, trk_tag);
    st->P->format(trk_tag, sizeof(trk_tag), "BANK %d (%d-%d)",
                  (int)((first_trk - 1) / 8 + 1), (int)first_trk, (int)last_trk);
    ui_text_right(ui, 310, 49, 1, COL_TEXT_MUTE, trk_tag);

    /* MUTE / SOLO / LOOP Studio Console Indicators (y=61..77) */
    ui_pill(ui, 8, 61, 38, 16,
            (flags & DAW_MUTE) ? COL_RED : COL_SURFACE,
            (flags & DAW_MUTE) ? COL_RED : COL_BORDER,
            (flags & DAW_MUTE) ? COL_WHITE : COL_TEXT_DIM,
            "MUTE");
    ui_pill(ui, 50, 61, 38, 16,
            (flags & DAW_SOLO) ? COL_AMBER : COL_SURFACE,
            (flags & DAW_SOLO) ? COL_AMBER : COL_BORDER,
            (flags & DAW_SOLO) ? COL_DARK_TEXT : COL_TEXT_DIM,
            "SOLO");
    ui_pill(ui, 92, 61, 38, 16,
            loop_on ? COL_CYAN : COL_SURFACE,
            loop_on ? COL_WHITE : COL_BORDER,
            loop_on ? COL_DARK_TEXT : COL_TEXT_DIM,
            "LOOP");

    /* 8-Strip Bank Overview Mini Bar showing real global track numbers (1..8, 9..16, ...) */
    for (i = 0u; i < 8u; ++i) {
        int32_t bx = 136 + (int32_t)i * 22;
        uint8_t sf = v->strip[i].flags;
        uint8_t is_f = (i == f);
        uint16_t bg = is_f ? COL_SURFACE_HI : COL_SURFACE;
        uint16_t bd = is_f ? COL_CYAN : COL_BORDER;
        char idx_s[5];

        st->P->format(idx_s, sizeof(idx_s), "%d", (int)strip_track_num(v, i));
        ui_panel(ui, bx, 61, 20, 16, bg, bd);
        ui_text_center(ui, bx + 10, 64, 1, is_f ? COL_CYAN : COL_TEXT_DIM, idx_s);
        if (sf & DAW_MUTE) {
            ui_fill(ui, bx + 2, 74, 4, 2, COL_RED);
        }
        if (sf & DAW_SOLO) {
            ui_fill(ui, bx + 8, 74, 4, 2, COL_AMBER);
        }
        if (sf & DAW_REC) {
            ui_fill(ui, bx + 14, 74, 4, 2, COL_MAGENTA);
        }
    }

    draw_fader_bay(st, ui, v, cfg);

    if (st->fine_mode) {
        draw_footer(ui, "FINE (0.1dB): E1=Rew/S-M/Loop  L2=Exit", COL_AMBER);
    } else {
        draw_footer(ui, "E1:Rew/S-M/L:Loop  E2:Fade/Play/L:Fine", COL_TEXT_DIM);
    }
}

static void draw_toast(const ui_state *st, const resona_ui *ui)
{
    if (st->toast_active && !ui_time_reached(st->now_ms, st->toast_until) &&
        st->toast_text[0] != '\0') {
        int32_t tw = ui_text_width(1, st->toast_text) + 20;
        if (tw < 88) {
            tw = 88;
        }
        if (tw > 280) {
            tw = 280;
        }
        ui_pill(ui, 160 - tw / 2, 134, tw, 17,
                st->toast_alert ? COL_RED : COL_CYAN_DIM,
                st->toast_alert ? COL_WHITE : COL_CYAN,
                COL_WHITE,
                st->toast_text);
    }
}

/* ---- Public Lifecycle ---------------------------------------------------------------- */

int ui_init(ui_state *st, const resona_platform *P)
{
    uint8_t i;

    if (!st || !P) {
        return RESONA_ERR_ARG;
    }
    if (!resona_font_valid(&kUiFont5x8)) {
        return RESONA_ERR_ARG;
    }
    st->P = P;
    st->fine_mode = 0u;
    st->prev_focused = 0u;
    st->scrub_dir = 0;
    st->scrub_active = 0u;
    st->scrub_until = 0u;
    st->now_ms = 0u;
    st->toast_active = 0u;
    st->toast_until = 0u;
    st->toast_alert = 0u;
    st->toast_text[0] = '\0';
    for (i = 0u; i < DAW_REGION_COUNT; ++i) {
        st->last_seq[i] = 0xFFFFu;
    }
    st->full_dirty = 1u;
    st->last_rgb_state = RGB_ST_UNSET;
    return RESONA_OK;
}

void ui_force_redraw(ui_state *st)
{
    if (st) {
        st->full_dirty = 1u;
    }
}

void ui_frame(ui_state *st, uint32_t ms)
{
    const daw_view *v;
    const daw_config *cfg;
    uint16_t *px;
    uint32_t stride;
    resona_ui *ui;
    uint8_t changed[DAW_REGION_COUNT];
    uint8_t any_changed = 0u;
    uint8_t i;

    if (!st || !st->P) {
        return;
    }
    st->now_ms += ms;

    /* Expire timed toast & scrub badge */
    if (st->toast_active && ui_time_reached(st->now_ms, st->toast_until)) {
        st->toast_active = 0u;
        st->toast_until = 0u;
        st->toast_text[0] = '\0';
        st->full_dirty = 1u;
    }
    if (st->scrub_active && ui_time_reached(st->now_ms, st->scrub_until)) {
        st->scrub_dir = 0;
        st->scrub_active = 0u;
        st->scrub_until = 0u;
        st->full_dirty = 1u;
    }

    v = daw_view_get();
    cfg = daw_config_get();
    update_rgb(st, v);

    if (v->focused != st->prev_focused) {
        st->prev_focused = v->focused;
        st->full_dirty = 1u;
    }

    for (i = 0u; i < DAW_REGION_COUNT; ++i) {
        changed[i] = (v->region_seq[i] != st->last_seq[i]) ? 1u : 0u;
        if (changed[i]) {
            any_changed = 1u;
        }
    }

    /* Ignore meter-only ticks (peak meter removed for clean dB fader bay) */
    if (!st->full_dirty &&
        changed[DAW_REGION_METER] && !changed[DAW_REGION_FADER] &&
        !changed[DAW_REGION_STRIPS] && !changed[DAW_REGION_HEADER] && !changed[DAW_REGION_STATUS]) {
        st->last_seq[DAW_REGION_METER] = v->region_seq[DAW_REGION_METER];
        return;
    }

    if (!st->full_dirty && !any_changed) {
        return;
    }

    ui = st->P->screen_begin(&px, &stride);
    if (!ui) {
        return;
    }

    /* Fast path: partial dirty-rect update when only fader moves */
    if (!st->full_dirty && !st->toast_active &&
        changed[DAW_REGION_FADER] && !changed[DAW_REGION_STRIPS] &&
        !changed[DAW_REGION_HEADER] && !changed[DAW_REGION_STATUS]) {
        char level[20];
        uint8_t flags = v->strip[v->focused & 7u].flags;
        draw_fader_bay(st, ui, v, cfg);
        /* Keep clear rect at x >= 186 so a 9-char 3x track name (ends at x=172) is never clipped */
        ui_fill(ui, 186, 24, 128, 22, COL_BG);
        format_level_text(st->P, v, cfg, level, sizeof(level));
        ui_text_right(ui, 310, 27, 2,
                      (v->touch != DAW_TOUCH_STATE_OFF)
                          ? COL_GREEN
                          : (st->fine_mode
                                 ? COL_AMBER
                                 : ((flags & DAW_FADER_KNOWN) ? COL_CYAN : COL_AMBER)),
                      level);
        st->P->screen_present(8, 24, 306, 128);
        st->last_seq[DAW_REGION_FADER] = v->region_seq[DAW_REGION_FADER];
        st->last_seq[DAW_REGION_METER] = v->region_seq[DAW_REGION_METER];
        return;
    }

    /* Full frame redraw */
    draw_header(st, ui, v);
    draw_page_fader(st, ui, v, cfg);
    if (st->toast_active && !ui_time_reached(st->now_ms, st->toast_until)) {
        draw_toast(st, ui);
    }

    st->P->screen_present(0, 0, UI_W, UI_H);
    for (i = 0u; i < DAW_REGION_COUNT; ++i) {
        st->last_seq[i] = v->region_seq[i];
    }
    st->full_dirty = 0u;
}
