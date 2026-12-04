/* config.h -- the SETUP page's data.  POD, persisted in the app's own 4 KiB store,
 * owned by daw/ and read by ui/.  Changing it never touches protocol state.
 */
#ifndef TOIRE_DAW_CONFIG_H
#define TOIRE_DAW_CONFIG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { DAW_TOUCH_ACTIVITY = 0, DAW_TOUCH_CLUTCH = 1, DAW_TOUCH_BOTH = 2 };
enum { DAW_ACCEL_OFF = 0, DAW_ACCEL_THREE = 1, DAW_ACCEL_TWO = 2 };
enum { DAW_DB_DAW = 0, DAW_DB_LOCAL = 1, DAW_DB_OFF = 2 };
enum { DAW_PORT_USB = 0, DAW_PORT_BLE = 1, DAW_PORT_UART = 2, DAW_PORT_FOLLOW = 3 };

typedef struct {
    uint8_t  touch_mode;     /* DAW_TOUCH_* */
    uint16_t touch_hold_ms;  /* 300..500, activity release delay */
    uint8_t  accel;          /* DAW_ACCEL_* */
    uint8_t  db_source;      /* DAW_DB_* */
    uint8_t  bank_edge;      /* 1 = turning past strip 7/0 pages the bank */
    uint8_t  midi_port;      /* DAW_PORT_*; FOLLOW uses the port the last message came from */
    uint8_t  brightness;     /* 10..100 */
    uint8_t  coalesce_ms;    /* 4..16, one fader message per window */
    uint8_t  lcd_reverse;    /* 0 = forward (default), 1 = reversed; probe page 3 decides */
    uint16_t unity_14bit;    /* fader value used by "0 dB"; calibrated in SETUP */
} daw_config;

/* Defaults for a fresh install. */
void daw_config_defaults(daw_config *cfg);

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_DAW_CONFIG_H */
