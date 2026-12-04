/* gesture.h -- turns the platform's input stream into the gestures the pages route.
 *
 * Rules (docs/design/keymap-and-contracts.md §2):
 *   R1 a turn during a press swallows that press's CLICK and LONG;
 *   R2 LONG only counts when nothing turned during the hold;
 *   R3 a modifier gesture is only valid while its key is still down.
 * No globals: the caller owns the state, so tests and the app can reset it at will.
 */
#ifndef TOIRE_GESTURE_H
#define TOIRE_GESTURE_H

#include <stdint.h>

#include <resona/platform.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    G_NONE = 0,
    G_TURN,
    G_CLICK,
    G_LONG,
    G_HOLD_TURN,
    G_HOLD_BEGIN,
    G_HOLD_END
} gesture_kind;

typedef struct {
    uint8_t kind;      /* gesture_kind */
    uint8_t encoder;   /* 0 = SELECTOR, 1 = CUSTOMIZE */
    uint8_t held;      /* 1 when the other encoder was down at this moment */
    int32_t value;     /* TURN: detents */
} gesture;

typedef struct {
    uint8_t down[2];   /* is this encoder pressed right now */
    uint8_t turns[2];  /* detents seen during the current press */
    uint8_t swallow[2];/* this press's CLICK/LONG is void */
} gesture_state;

void gesture_reset(gesture_state *gs);

/* Returns 1 and fills *out when this event produced a gesture for the pages. */
int gesture_feed(gesture_state *gs, const resona_app_event *ev, gesture *out);

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_GESTURE_H */
