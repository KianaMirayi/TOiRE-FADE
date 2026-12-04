/* Linkcheck shell: the smallest app that pulls every TOiRE-FADE core source into an RV32
 * build.  If this links and installs, the real app.cpp can list the same files.
 */
#include <resona/platform.h>
#include <resona/ui.h>

#include "../../src/daw/daw.h"
#include "../../src/daw/gesture.h"
#include "../../src/mcu/mcu.h"
#include "../../src/daw/store.h"

static const resona_platform *P;
static gesture_state gs;
static gesture g_gesture;
static int dirty;
static uint32_t last_generation;

static int init(void *state, const resona_platform *platform)
{
    (void)state;
    P = platform;
    daw_init(P, DAW_STORE_OFFSET, DAW_STORE_CAP);
    gesture_reset(&gs);
    dirty = 1;
    P->log("linkcheck: core linked");
    return 0;
}

static void event(void *state, const resona_app_event *ev)
{
    (void)state;
    daw_event(ev);
    if (gesture_feed(&gs, ev, &g_gesture)) {
        switch (g_gesture.kind) {
        case G_TURN:
        case G_HOLD_TURN:
            if (g_gesture.encoder == 1) {
                daw_fader_turn(g_gesture.value, g_gesture.held);
            } else {
                daw_select_strip((uint8_t)((g_gesture.value + 8) & 7));
            }
            break;
        case G_CLICK:
            if (g_gesture.encoder == 1) {
                daw_toggle(DAW_MUTE);
            } else {
                daw_transport(MCU_PLAY);
            }
            break;
        case G_HOLD_END:
            daw_touch_end();
            break;
        default:
            break;
        }
        dirty = 1;
    }
}

static void frame(void *state, uint32_t ms)
{
    (void)state;
    const daw_view *v;
    uint16_t *px;
    uint32_t stride;
    resona_ui *ui;
    char line[32];

    daw_frame(ms);
    /* The UI's rule: redraw when the view's generation moved. */
    if (daw_view_get()->generation != last_generation) {
        last_generation = daw_view_get()->generation;
        dirty = 1;
    }
    if (!dirty) {
        return;
    }
    dirty = 0;
    v = daw_view_get();
    ui = P->screen_begin(&px, &stride);
    (void)px;
    (void)stride;
    ui->clear(ui->ctx, RESONA_RGB(8, 10, 16));
    P->format(line, sizeof line, "%s %u", v->strip[v->focused].name, (unsigned)v->strip[v->focused].fader);
    ui->text(ui->ctx, 8, 20, 2, RESONA_RGB(230, 230, 240), line);
    P->format(line, sizeof line, "LINK %d AUTO %d", v->link, v->auto_mode);
    ui->text(ui->ctx, 8, 48, 1, RESONA_RGB(120, 220, 255), line);
    P->screen_present(0, 0, 0, 0);
}

static const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    RESONA_APP_ID, RESONA_APP_NAME, RESONA_APP_VERSION,
    0U, 0U,
    init, event, frame,
};

const resona_app *resona_app_get(void)
{
    return &kApp;
}
