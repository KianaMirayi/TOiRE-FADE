/* ui_theme.h -- RGB565 studio console palette and clipped drawing helpers for TOiRE-FADE.
 *
 * Uses the App-owned 5x8 ASCII 32..126 bitmap font (src/generated/ui_font.h) so lowercase
 * DAW track names and dB readouts render crisply without depending on LVGL or firmware fonts.
 */
#ifndef TOIRE_UI_THEME_H
#define TOIRE_UI_THEME_H

#include <stdint.h>

#include <resona/font.h>
#include <resona/module.h>
#include <resona/ui.h>

#include "../generated/ui_font.h"

/* ---- Studio Console Palette (RGB565) ------------------------------------------------- */
#define COL_BG          RESONA_RGB(10, 12, 16)
#define COL_HEADER      RESONA_RGB(16, 20, 28)
#define COL_SURFACE     RESONA_RGB(20, 24, 34)
#define COL_SURFACE_HI  RESONA_RGB(30, 38, 52)
#define COL_SLOT        RESONA_RGB(14, 17, 24)
#define COL_BORDER      RESONA_RGB(48, 58, 76)
#define COL_BORDER_HI   RESONA_RGB(96, 118, 150)

#define COL_TEXT        RESONA_RGB(240, 244, 248)
#define COL_TEXT_DIM    RESONA_RGB(130, 144, 166)
#define COL_TEXT_MUTE   RESONA_RGB(78, 88, 108)
#define COL_DARK_TEXT   RESONA_RGB(12, 14, 18)

#define COL_CYAN        RESONA_RGB(46, 214, 224)
#define COL_CYAN_DIM    RESONA_RGB(18, 86, 96)
#define COL_AMBER       RESONA_RGB(255, 184, 48)
#define COL_AMBER_DIM   RESONA_RGB(96, 66, 18)
#define COL_RED         RESONA_RGB(244, 56, 68)
#define COL_RED_DIM     RESONA_RGB(92, 22, 28)
#define COL_MAGENTA     RESONA_RGB(248, 64, 148)
#define COL_GREEN       RESONA_RGB(52, 224, 118)
#define COL_GREEN_DIM   RESONA_RGB(18, 82, 44)
#define COL_YELLOW      RESONA_RGB(250, 214, 56)
#define COL_PURPLE      RESONA_RGB(174, 114, 255)
#define COL_BLUE        RESONA_RGB(72, 152, 255)
#define COL_WHITE       RESONA_RGB(255, 255, 255)

#define UI_W 320
#define UI_H 172

/* ---- Low-level Drawing Helpers ------------------------------------------------------- */

static inline void ui_fill(const resona_ui *ui, int32_t x, int32_t y,
                           int32_t w, int32_t h, uint16_t color)
{
    if (w > 0 && h > 0) {
        ui->rect(ui->ctx, x, y, w, h, color);
    }
}

static inline void ui_frame_rect(const resona_ui *ui, int32_t x, int32_t y,
                                 int32_t w, int32_t h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    ui->rect(ui->ctx, x, y, w, 1, color);
    ui->rect(ui->ctx, x, y + h - 1, w, 1, color);
    ui->rect(ui->ctx, x, y, 1, h, color);
    ui->rect(ui->ctx, x + w - 1, y, 1, h, color);
}

static inline void ui_panel(const resona_ui *ui, int32_t x, int32_t y,
                            int32_t w, int32_t h, uint16_t fill, uint16_t border)
{
    ui_fill(ui, x, y, w, h, fill);
    ui_frame_rect(ui, x, y, w, h, border);
}

static inline void ui_text(const resona_ui *ui, int32_t x, int32_t y,
                           uint32_t scale, uint16_t color, const char *s)
{
    if (!s || !s[0]) {
        return;
    }
    resona_ui_text_font(ui, x, y, scale, color, s, &kUiFont5x8);
}

static inline int32_t ui_text_width(uint32_t scale, const char *s)
{
    int32_t n = 0;
    if (!s) {
        return 0;
    }
    while (s[n]) {
        ++n;
    }
    if (n == 0) {
        return 0;
    }
    return n * (int32_t)(6u * scale) - (int32_t)scale;
}

static inline void ui_text_right(const resona_ui *ui, int32_t right_x, int32_t y,
                                 uint32_t scale, uint16_t color, const char *s)
{
    int32_t w = ui_text_width(scale, s);
    ui_text(ui, right_x - w, y, scale, color, s);
}

static inline void ui_text_center(const resona_ui *ui, int32_t cx, int32_t y,
                                  uint32_t scale, uint16_t color, const char *s)
{
    int32_t w = ui_text_width(scale, s);
    ui_text(ui, cx - w / 2, y, scale, color, s);
}

static inline void ui_pill(const resona_ui *ui, int32_t x, int32_t y,
                           int32_t w, int32_t h, uint16_t bg, uint16_t border,
                           uint16_t fg, const char *label)
{
    ui_fill(ui, x + 1, y, w - 2, h, bg);
    ui_fill(ui, x, y + 1, w, h - 2, bg);
    if (border != bg) {
        ui_fill(ui, x + 1, y, w - 2, 1, border);
        ui_fill(ui, x + 1, y + h - 1, w - 2, 1, border);
        ui_fill(ui, x, y + 1, 1, h - 2, border);
        ui_fill(ui, x + w - 1, y + 1, 1, h - 2, border);
    }
    ui_text_center(ui, x + w / 2, y + (h - 7) / 2, 1, fg, label);
}

/* Copy a trimmed substring (no leading/trailing spaces) into out[cap]. */
static inline void ui_trim_copy(char *out, uint32_t cap, const char *src, uint32_t max_in)
{
    uint32_t len = 0u;
    uint32_t start = 0u;
    uint32_t end = 0u;
    uint32_t i;

    if (!out || cap == 0u) {
        return;
    }
    if (!src) {
        out[0] = '\0';
        return;
    }
    while (len < max_in && src[len] != '\0') {
        ++len;
    }
    while (start < len && (src[start] == ' ' || src[start] == '\t')) {
        ++start;
    }
    end = len;
    while (end > start && (src[end - 1u] == ' ' || src[end - 1u] == '\t')) {
        --end;
    }
    i = 0u;
    while (start + i < end && i + 1u < cap) {
        char c = src[start + i];
        out[i] = (c >= 32 && c < 127) ? c : ' ';
        ++i;
    }
    out[i] = '\0';
}

#endif /* TOIRE_UI_THEME_H */
