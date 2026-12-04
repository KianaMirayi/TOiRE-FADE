/* ui.h -- single-page 320x172 RGB565 console UI and gesture router for TOiRE-FADE.
 *
 * Rules (docs/design/keymap-and-contracts.md §4):
 *   - No bare MCU numbers (only named constants from mcu_map.h).
 *   - Reads only daw_view and daw_config; mutates DAW state only through daw_* commands.
 *   - Uses region_seq[] for partial-rect screen_present() so fader moves stay lightweight.
 *   - Caller owns ui_state (no hidden static globals; ready for standalone and factory-shell).
 */
#ifndef TOIRE_UI_H
#define TOIRE_UI_H

#include <stdint.h>

#include <resona/platform.h>

#include "../daw/daw.h"
#include "../daw/gesture.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const resona_platform *P;

    uint8_t  fine_mode;    /* 0 = velocity-accelerated fader, 1 = 0.1 dB fine step (Long E2) */
    uint8_t  prev_focused;

    /* Timeline rewind/forward visual feedback (E1 turn) */
    int8_t   scrub_dir;
    uint8_t  scrub_active;
    uint32_t scrub_until;

    /* Timers (driven by ui_frame ms) */
    uint32_t now_ms;
    uint8_t  toast_active;
    uint32_t toast_until;
    uint8_t  toast_alert;
    char     toast_text[24];

    /* Partial dirty-rect tracking via daw_view.region_seq[] */
    uint16_t last_seq[DAW_REGION_COUNT];
    uint8_t  full_dirty;
    uint8_t  last_rgb_state;
} ui_state;

/* Returns 0 on success (validates App-owned bitmap font). */
int  ui_init(ui_state *st, const resona_platform *P);

/* Routes a classified gesture to E1 (Rewind/Solo-Mute/Loop) and E2 (Fader/Play/Fine). */
void ui_gesture(ui_state *st, const gesture *g);

/* Animates toasts/scrub badges, updates RGB status light, and draws dirty screen regions. */
void ui_frame(ui_state *st, uint32_t ms);

/* Marks the entire screen dirty (call when entering DAW view from factory-shell). */
void ui_force_redraw(ui_state *st);

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_UI_H */
