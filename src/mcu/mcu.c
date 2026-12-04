/* mcu.c -- Mackie Control message codec.  See mcu.h. */
#include "mcu.h"

static int is_switch_note(uint8_t note, uint8_t base)
{
    return note >= base && note < (uint8_t)(base + MCU_STRIPS);
}

int mcu_parse(const uint8_t *data, uint32_t len, mcu_in *out)
{
    uint8_t status;

    if (!data || !out || len < 2u) {
        return 0;
    }
    out->kind = MCU_IN_NONE;
    out->id = 0u;
    out->strip = MCU_NO_STRIP;
    out->value = 0u;
    out->fader = 0u;
    out->lcd_pos = 0u;
    out->lcd_len = 0u;
    out->lcd = 0;

    /* ---- SysEx: MCU LCD or PreSonus FaderPort 8/16 scribble strip ---------------- */
    if (data[0] == 0xF0u && data[len - 1u] == 0xF7u) {
        /* MCU LCD: F0 00 00 66 <device> 12 <pos> <chars...> F7 */
        if (len >= 9u && data[1] == 0x00u && data[2] == 0x00u && data[3] == 0x66u &&
            data[5] == MCU_LCD_CMD) {
            uint32_t chars = len - 8u; /* minus F0..pos (7) and the trailing F7 */
            if (chars > MCU_LCD_CHARS) {
                chars = MCU_LCD_CHARS;
            }
            out->kind = MCU_IN_LCD;
            out->lcd_pos = data[6];
            out->lcd_len = (uint8_t)chars;
            out->lcd = data + 7u;
            return 1;
        }
        /* PreSonus FaderPort 8/16 native scribble strip & TOiRE-FADE DAW bridge:
         *   Text : F0 00 01 06 <02|16> 12 <strip> <line> <flags> <chars...> F7
         *   Mode : F0 00 01 06 <02|16> 13 <strip> <mode> F7
         *   Fader: F0 00 01 06 <02|16> 14 <strip> <lsb7> <msb7> F7 (bypasses FW 1.05 0xE0 RX drop) */
        if (len >= 9u && data[1] == 0x00u && data[2] == 0x01u && data[3] == 0x06u &&
            (data[4] == 0x02u || data[4] == 0x16u)) {
            if (data[5] == 0x12u && len >= 10u && data[6] < MCU_STRIPS) {
                uint32_t chars = len - 10u;
                if (chars > 32u) {
                    chars = 32u;
                }
                out->kind = MCU_IN_FP8_TEXT;
                out->strip = data[6];
                out->id = data[7];     /* line 0..3 */
                out->value = data[8];  /* alignment/invert flags */
                out->lcd_len = (uint8_t)chars;
                out->lcd = (chars > 0u) ? (data + 9u) : 0;
                return 1;
            }
            if (data[5] == 0x13u && data[6] < MCU_STRIPS) {
                out->kind = MCU_IN_FP8_MODE;
                out->strip = data[6];
                out->value = data[7];
                return 1;
            }
            if (data[5] == 0x14u && len == 10u && data[6] < MCU_STRIPS &&
                data[7] < 0x80u && data[8] < 0x80u) {
                out->kind = MCU_IN_FADER;
                out->strip = data[6];
                out->fader = (uint16_t)((uint16_t)data[7] | ((uint16_t)data[8] << 7));
                return 1;
            }
        }
        return 0;
    }

    status = (uint8_t)(data[0] & 0xF0u);

    /* ---- 14-bit fader ------------------------------------------------------------- */
    if (status == 0xE0u && len >= 3u) {
        out->kind = MCU_IN_FADER;
        out->strip = (uint8_t)(data[0] & 0x0Fu);
        out->fader = (uint16_t)((uint16_t)data[1] | ((uint16_t)data[2] << 7));
        return 1;
    }

    /* ---- level meter: channel pressure carries strip and level --------------------
     * Two encodings are in the wild and they cannot be confused: a bare level is 0x00..0x0F,
     * while the nibble form packs the strip in the high nibble, so anything >= 0x10 is that.
     * tools/probe page 5 says which one a given DAW uses. */
    if (status == 0xD0u) {
        out->kind = MCU_IN_METER;
        out->strip = (uint8_t)(data[0] & 0x0Fu);
        out->value = data[1];
        if (data[1] >= 0x10u) {
            uint8_t packed_strip = (uint8_t)(data[1] >> 4);
            if (packed_strip < MCU_STRIPS) {
                out->strip = packed_strip;
            }
        }
        return 1;
    }

    /* ---- switches, both directions (MIDI channel 1 only: ignore FP8 0x91..0x93 RGB LEDs) */
    if ((data[0] == 0x90u || data[0] == 0x80u) && len >= 3u) {
        uint8_t velocity = (data[0] == 0x80u) ? 0u : data[2];
        if (velocity == 0u) {
            out->value = 0u;
        } else {
            out->value = velocity;
        }
        out->kind = MCU_IN_LED;
        out->id = data[1];
        out->strip = MCU_NO_STRIP;
        if (is_switch_note(data[1], MCU_REC_BASE)) {
            out->strip = (uint8_t)(data[1] - MCU_REC_BASE);
        } else if (is_switch_note(data[1], MCU_SOLO_BASE)) {
            out->strip = (uint8_t)(data[1] - MCU_SOLO_BASE);
        } else if (is_switch_note(data[1], MCU_MUTE_BASE)) {
            out->strip = (uint8_t)(data[1] - MCU_MUTE_BASE);
        } else if (is_switch_note(data[1], MCU_SELECT_BASE)) {
            out->strip = (uint8_t)(data[1] - MCU_SELECT_BASE);
        } else if (is_switch_note(data[1], MCU_VPOT_BASE)) {
            out->strip = (uint8_t)(data[1] - MCU_VPOT_BASE);
        }
        return 1;
    }

    /* ---- V-Pot LED ring ---------------------------------------------------------- */
    if (status == 0xB0u && len >= 3u) {
        uint8_t cc = data[1];
        if (cc >= MCU_CC_VPOT_RING_BASE &&
            cc < (uint8_t)(MCU_CC_VPOT_RING_BASE + MCU_STRIPS)) {
            out->kind = MCU_IN_VPOT_RING;
            out->strip = (uint8_t)(cc - MCU_CC_VPOT_RING_BASE);
            out->value = data[2];
            return 1;
        }
    }
    return 0;
}

uint32_t mcu_build_fader(uint8_t strip, uint16_t value14, uint8_t out[3])
{
    if (strip >= MCU_STRIPS) {
        return 0u;
    }
    if (value14 > 16383u) {
        value14 = 16383u;
    }
    out[0] = (uint8_t)(0xE0u | (strip & 0x0Fu));
    out[1] = (uint8_t)(value14 & 0x7Fu);
    out[2] = (uint8_t)((value14 >> 7) & 0x7Fu);
    return 3u;
}

uint32_t mcu_build_switch(uint8_t note, uint8_t down, uint8_t out[3])
{
    out[0] = 0x90u;
    out[1] = (uint8_t)(note & 0x7Fu);
    out[2] = down ? 0x7Fu : 0x00u;
    return 3u;
}

uint32_t mcu_build_vpot(uint8_t strip, int32_t detents, uint8_t out[3])
{
    uint8_t value;
    int32_t steps;

    if (strip >= MCU_STRIPS || detents == 0) {
        return 0u;
    }
    if (detents > 0) {
        steps = detents > (int32_t)MCU_VPOT_STEPS ? (int32_t)MCU_VPOT_STEPS : detents;
        value = (uint8_t)steps;
    } else {
        steps = -detents;
        steps = steps > (int32_t)MCU_VPOT_STEPS ? (int32_t)MCU_VPOT_STEPS : steps;
        value = (uint8_t)(MCU_VPOT_CCW | (uint8_t)steps);
    }
    out[0] = (uint8_t)(0xB0u | (strip & 0x0Fu));
    out[1] = (uint8_t)(MCU_CC_VPOT_BASE + strip);
    out[2] = value;
    return 3u;
}

uint32_t mcu_build_jog(int32_t detents, uint8_t out[3])
{
    uint8_t value;
    int32_t steps;

    if (detents == 0) {
        return 0u;
    }
    if (detents > 0) {
        steps = detents > (int32_t)MCU_VPOT_STEPS ? (int32_t)MCU_VPOT_STEPS : detents;
        value = (uint8_t)steps;
    } else {
        steps = -detents;
        steps = steps > (int32_t)MCU_VPOT_STEPS ? (int32_t)MCU_VPOT_STEPS : steps;
        value = (uint8_t)(MCU_VPOT_CCW | (uint8_t)steps);
    }
    out[0] = 0xB0u;
    out[1] = MCU_CC_JOG;
    out[2] = value;
    return 3u;
}

uint8_t mcu_fader_7bit(uint16_t value14)
{
    if (value14 > 16383u) {
        value14 = 16383u;
    }
    return (uint8_t)(value14 >> 7);
}
