/* mcu.h -- Mackie Control message codec.  No platform calls, no libc: this file builds
 * and runs on a PC as-is, which is where its tests live (tools/tests).
 */
#ifndef TOIRE_MCU_H
#define TOIRE_MCU_H

#include <stdint.h>

#include "mcu_map.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MCU_IN_NONE = 0,
    MCU_IN_LCD,
    MCU_IN_FADER,
    MCU_IN_METER,
    MCU_IN_LED,
    MCU_IN_VPOT_RING,
    MCU_IN_FP8_TEXT,
    MCU_IN_FP8_MODE
} mcu_in_kind;

typedef struct {
    uint8_t kind;         /* mcu_in_kind */
    uint8_t id;           /* LED: the raw note 0x00..0x7F; otherwise 0 */
    uint8_t strip;        /* 0..7, or MCU_NO_STRIP when the message has none */
    uint8_t value;        /* LED velocity / meter byte / ring byte, raw */
    uint16_t fader;       /* 14-bit, MCU_IN_FADER only */
    uint8_t lcd_pos;      /* LCD: offset into the 112-character buffer */
    uint8_t lcd_len;      /* LCD: bytes in this segment */
    const uint8_t *lcd;   /* LCD: points into the caller's buffer, valid during the call only */
} mcu_in;

/* Parse one incoming message.  Returns 1 when it is something we act on, 0 otherwise.
 * Anything unrecognised is dropped at zero cost: the platform delivers whatever the host
 * sends, including traffic that is none of our business. */
int mcu_parse(const uint8_t *data, uint32_t len, mcu_in *out);

/* Build one outgoing message into out[].  Returns the byte count (0 = nothing to send,
 * which happens for a zero V-Pot delta).  out must hold at least 3 bytes. */
uint32_t mcu_build_fader(uint8_t strip, uint16_t value14, uint8_t out[3]);
uint32_t mcu_build_switch(uint8_t note, uint8_t down, uint8_t out[3]);
uint32_t mcu_build_vpot(uint8_t strip, int32_t detents, uint8_t out[3]);
uint32_t mcu_build_jog(int32_t detents, uint8_t out[3]);

/* Map a 0..16383 fader value to the nearest 7-bit value, for displays and tests. */
uint8_t mcu_fader_7bit(uint16_t value14);

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_MCU_H */
