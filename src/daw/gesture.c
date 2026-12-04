/* gesture.c -- see gesture.h. */
#include "gesture.h"

static int32_t abs32(int32_t v)
{
    return v < 0 ? -v : v;
}

static void emit(gesture *out, uint8_t kind, uint8_t encoder, uint8_t held, int32_t value)
{
    out->kind = kind;
    out->encoder = encoder;
    out->held = held;
    out->value = value;
}

void gesture_reset(gesture_state *gs)
{
    if (!gs) {
        return;
    }
    gs->down[0] = 0u;
    gs->down[1] = 0u;
    gs->turns[0] = 0u;
    gs->turns[1] = 0u;
    gs->swallow[0] = 0u;
    gs->swallow[1] = 0u;
}

int gesture_feed(gesture_state *gs, const resona_app_event *ev, gesture *out)
{
    if (!gs || !ev || !out) {
        return 0;
    }
    out->kind = G_NONE;
    out->encoder = 0u;
    out->held = 0u;
    out->value = 0;

    switch (ev->kind) {
    case RESONA_APP_EV_KEY: {
        uint8_t k;
        uint8_t other;

        if (ev->u.key.key >= 2u) {
            return 0;
        }
        k = ev->u.key.key;
        other = (uint8_t)(k ^ 1u);

        if (ev->u.key.down) {
            gs->down[k] = 1u;
            gs->turns[k] = 0u;
            gs->swallow[k] = 0u;
            emit(out, G_HOLD_BEGIN, k, gs->down[other], 0);
            return 1;
        }
        gs->down[k] = 0u;
        emit(out, G_HOLD_END, k, gs->down[other], 0);
        return 1;
    }

    case RESONA_APP_EV_INPUT: {
        uint8_t enc;
        uint8_t other;

        if (ev->u.input.input >= 2u) {
            return 0;
        }
        enc = ev->u.input.input;
        other = (uint8_t)(enc ^ 1u);

        if (ev->u.input.kind == RESONA_EVENT_TURN) {
            int32_t d = ev->u.input.value;
            if (d == 0) {
                return 0;
            }
            /* Only a turn made *while pressed* counts as "this press was a turn".
             * A free turn must never leave a trace, or the next click is swallowed (the
             * desktop preview sends turns without EV_KEY at all). */
            if (gs->down[enc]) {
                gs->turns[enc] = (uint8_t)(gs->turns[enc] + (abs32(d) > 255 ? 255 : abs32(d)));
            }
            /* R1: any turn voids whatever was held at that moment. */
            if (gs->down[0]) {
                gs->swallow[0] = 1u;
            }
            if (gs->down[1]) {
                gs->swallow[1] = 1u;
            }
            emit(out, gs->down[enc] ? G_HOLD_TURN : G_TURN, enc, gs->down[other], d);
            return 1;
        }

        if (ev->u.input.kind == RESONA_EVENT_CLICK) {
            if (gs->swallow[enc]) {
                gs->swallow[enc] = 0u;
                gs->turns[enc] = 0u;
                return 0;
            }
            gs->turns[enc] = 0u;
            /* Any combo click (holding other knob while clicking this one) voids the held
             * knob's own release click/long so letting go never fires a stray action. */
            if (gs->down[other]) {
                gs->swallow[other] = 1u;
            }
            emit(out, G_CLICK, enc, gs->down[other], 1);
            return 1;
        }

        if (ev->u.input.kind == RESONA_EVENT_LONG) {
            if (gs->swallow[enc]) {
                return 0;
            }
            emit(out, G_LONG, enc, gs->down[other], 1);
            return 1;
        }
        return 0;
    }

    default:
        return 0;
    }
}
