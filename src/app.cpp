// app.cpp -- TOiRE-FADE standalone Box App shell (resona_app_get entry point).
//
// Wires daw/ (protocol + state + store + watchdog), gesture/ (R1-R3 classifier),
// and ui/ (single-page 320x172 RGB565 console renderer with region_seq partial present).
#include <resona/platform.h>

#include "daw/daw.h"
#include "daw/gesture.h"
#include "daw/store.h"
#include "ui/ui.h"

namespace {

struct AppState {
    const resona_platform *P;
    gesture_state gs;
    ui_state ui;
};

int init(void *state, const resona_platform *platform)
{
    AppState *s = static_cast<AppState *>(state);
    const daw_config *cfg;

    s->P = platform;
    /* Disable DOUBLE on both encoders to eliminate 250 ms click latency (keymap §2.1 R4). */
    platform->input_config(RESONA_INPUT_SELECTOR, 0u);
    platform->input_config(RESONA_INPUT_CUSTOMIZE, 0u);

    gesture_reset(&s->gs);
    daw_init(platform, DAW_STORE_OFFSET, DAW_STORE_CAP);

    cfg = daw_config_get();
    if (cfg && platform->screen_brightness) {
        platform->screen_brightness(cfg->brightness);
    }

    if (ui_init(&s->ui, platform) != RESONA_OK) {
        return RESONA_ERR_ARG;
    }
    platform->log("TOiRE-FADE initialized (MCU DAW controller)");
    return RESONA_OK;
}

void event(void *state, const resona_app_event *ev)
{
    AppState *s = static_cast<AppState *>(state);
    gesture g;

    /* Feed raw events (MIDI, KEY, CHANGED) to daw/ first; strictly O(1), no drawing. */
    daw_event(ev);

    /* Classify encoder gestures (R1-R3) and route to the UI. */
    if (gesture_feed(&s->gs, ev, &g)) {
        ui_gesture(&s->ui, &g);
    }
}

void frame(void *state, uint32_t ms)
{
    AppState *s = static_cast<AppState *>(state);

    daw_frame(ms);
    ui_frame(&s->ui, ms);
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION,
    sizeof(resona_app),
    RESONA_APP_ID,
    RESONA_APP_NAME,
    RESONA_APP_VERSION,
    sizeof(AppState),
    8192u,
    init,
    event,
    frame,
};

} // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}
