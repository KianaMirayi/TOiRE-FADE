/* daw.h -- the DAW surface state and the commands that change it.
 *
 * ui/ reads daw_view and calls daw_*; it never touches this module's internals and never
 * draws here.  daw/ never draws.  Contract: docs/design/keymap-and-contracts.md (v1).
 */
#ifndef TOIRE_DAW_H
#define TOIRE_DAW_H

#include <stdint.h>

#include <resona/platform.h>

#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Per-strip flags. */
enum {
    DAW_MUTE = 1u << 0,
    DAW_SOLO = 1u << 1,
    DAW_REC = 1u << 2,
    DAW_SELECT = 1u << 3,
    DAW_CLIP = 1u << 4,
    DAW_SIGNAL = 1u << 5,
    DAW_FADER_KNOWN = 1u << 6
};

/* Automation mode of the focused channel, as reported by the host's LEDs. */
enum {
    DAW_AUTO_UNKNOWN = 0,
    DAW_AUTO_READ = 1,
    DAW_AUTO_WRITE = 2,
    DAW_AUTO_TRIM = 3,
    DAW_AUTO_TOUCH = 4,
    DAW_AUTO_LATCH = 5
};

/* Transport bits, as reported by the host's LEDs. */
enum {
    DAW_TP_PLAY = 1u << 0,
    DAW_TP_STOP = 1u << 1,
    DAW_TP_REC = 1u << 2,
    DAW_TP_CYCLE = 1u << 3,
    DAW_TP_CLICK = 1u << 4
};

enum { DAW_LINK_NONE = 0, DAW_LINK_OK, DAW_LINK_STALE, DAW_LINK_NO_HOST };
enum { DAW_PROTO_MCU = 0, DAW_PROTO_FP8 = 1 };

/* The touch STATE of the surface.  Not the same thing as config.h's touch MODE: activity is
 * a real, visible state (1), so it must never share the value that means "off". */
enum { DAW_TOUCH_STATE_OFF = 0, DAW_TOUCH_STATE_ACTIVITY = 1, DAW_TOUCH_STATE_CLUTCH = 2 };

typedef struct {
    char     name[12];   /* Track name: 7 chars (MCU) or up to 10 chars (PreSonus FP8) */
    char     value[8];   /* LCD row 1 / FP8 value line (e.g. "-12.5") */
    uint16_t track_num;  /* Authoritative 1-based global track number when host reports it (FP8), else 0 */
    uint16_t fader;      /* 0..16383 */
    uint8_t  meter;      /* decayed locally, 0..12 */
    uint8_t  peak;       /* peak hold, 0..12 */
    uint8_t  vpot_ring;  /* CC 0x30..0x37, raw */
    uint8_t  flags;      /* DAW_* */
} daw_strip;

/* Regions are counted, not flagged: each one has a sequence number that only ever grows,
 * so ui/ compares it against what it drew last time.  Nobody has to "clear" anything and
 * two modules cannot eat each other's dirty bits. */
enum {
    DAW_REGION_STRIPS = 0,
    DAW_REGION_FADER,
    DAW_REGION_METER,
    DAW_REGION_HEADER,
    DAW_REGION_STATUS,
    DAW_REGION_COUNT
};

typedef struct {
    daw_strip strip[8];
    char      lcd_row[2][56];             /* the raw screen, so a value can span columns */
    uint16_t  region_seq[DAW_REGION_COUNT];
    uint8_t   focused;
    uint8_t   bank_known;
    uint8_t   transport;                  /* DAW_TP_* */
    uint8_t   auto_mode;                  /* DAW_AUTO_* */
    uint8_t   assign_mode;                /* 0x28..0x2D of the last assignment LED */
    uint8_t   touch;                      /* DAW_TOUCH_STATE_* */
    uint8_t   fine_active;
    uint8_t   link;                       /* DAW_LINK_* */
    uint8_t   proto;                      /* DAW_PROTO_MCU or DAW_PROTO_FP8 (auto-detected) */
    uint32_t  generation;
} daw_view;

void daw_init(const resona_platform *P, uint32_t store_offset, uint32_t store_cap);
void daw_event(const resona_app_event *ev);   /* MIDI and keys; constant time, no drawing */
void daw_frame(uint32_t ms);                  /* decay, coalescing, watchdog, persistence */
const daw_view *daw_view_get(void);

/* Commands from the pages.  They change state and queue MIDI; drawing happens in ui/. */
void daw_select_strip(uint8_t index);
void daw_bank(int8_t direction);
void daw_fader_turn(int32_t detents, int fine);
void daw_fader_unity(void);
void daw_touch_begin(void);
void daw_touch_end(void);
int  daw_toggle(uint8_t what);       /* DAW_MUTE / DAW_SOLO / DAW_REC; 0 = refused */
void daw_cycle_solo_mute(void);      /* focused strip: NORMAL -> SOLO -> MUTE -> NORMAL */
int  daw_auto_mode(uint8_t mode);    /* refused while the transport rolls and mode is WRITE */
void daw_transport(uint8_t note);
void daw_vpot_turn(int32_t detents, int fine);
void daw_vpot_push(uint8_t strip);
void daw_jog(int32_t detents, int fine);   /* CC 0x3C, relative */
void daw_rewind(int32_t detents);          /* dedicated transport 0x5B (CCW) / 0x5C (CW) */
void daw_assign(uint8_t which);

/* Additive (v1.1): how many whole banks the surface has moved since it connected.
 * The DAW never tells us absolute track numbers, so this is the only honest "where am I". */
int32_t daw_bank_offset(void);

const daw_config *daw_config_get(void);
int daw_config_set(const daw_config *cfg);

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_DAW_H */
