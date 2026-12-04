/* mcu_map.h -- every Mackie Control number we use, in one place.
 *
 * Source: Control-Surface 2.1.0 MCU.hpp (a public implementation of the Mackie MCU /
 * Logic Control switch matrix), cross-checked against the Logic Control manual's LCD
 * example.  See docs/design/pass1-architecture.md and keymap-and-contracts.md.
 *
 * Rules: no other file may contain a bare MCU number.  If a DAW disagrees, this file is
 * the single place to fix, and tools/probe page 2 is how we find out.
 */
#ifndef TOIRE_MCU_MAP_H
#define TOIRE_MCU_MAP_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- switches (Note on MIDI channel 1) ------------------------------------------------ */
#define MCU_REC_BASE 0x00u   /* +0..7  record / ready */
#define MCU_SOLO_BASE 0x08u  /* +0..7 */
#define MCU_MUTE_BASE 0x10u  /* +0..7 */
#define MCU_SELECT_BASE 0x18u/* +0..7  "select this track in the DAW" */
#define MCU_VPOT_BASE 0x20u  /* +0..7  V-Pot push */

#define MCU_ASSIGN_TRACK 0x28u
#define MCU_ASSIGN_SEND 0x29u
#define MCU_ASSIGN_PAN 0x2Au
#define MCU_ASSIGN_PLUGIN 0x2Bu
#define MCU_ASSIGN_EQ 0x2Cu
#define MCU_ASSIGN_INSTR 0x2Du
#define MCU_ASSIGN_LAST MCU_ASSIGN_INSTR

#define MCU_BANK_LEFT 0x2Eu
#define MCU_BANK_RIGHT 0x2Fu
#define MCU_CHANNEL_LEFT 0x30u
#define MCU_CHANNEL_RIGHT 0x31u
#define MCU_FLIP 0x32u
#define MCU_GLOBAL_VIEW 0x33u
#define MCU_NAME_VALUE 0x34u
#define MCU_SMPTE_BEATS 0x35u

#define MCU_SHIFT 0x46u
#define MCU_OPTION 0x47u
#define MCU_CONTROL 0x48u
#define MCU_CMD_ALT 0x49u

#define MCU_AUTO_READ 0x4Au    /* Read / Off */
#define MCU_AUTO_WRITE 0x4Bu
#define MCU_AUTO_TRIM 0x4Cu
#define MCU_AUTO_TOUCH 0x4Du
#define MCU_AUTO_LATCH 0x4Eu
#define MCU_GROUP 0x4Fu

#define MCU_SAVE 0x50u
#define MCU_UNDO 0x51u
#define MCU_MARKER 0x54u
#define MCU_NUDGE 0x55u
#define MCU_CYCLE 0x56u
#define MCU_CLICK 0x59u
#define MCU_REWIND 0x5Bu
#define MCU_FAST_FWD 0x5Cu
#define MCU_STOP 0x5Du
#define MCU_PLAY 0x5Eu
#define MCU_RECORD 0x5Fu
#define MCU_UP 0x60u
#define MCU_DOWN 0x61u
#define MCU_LEFT 0x62u
#define MCU_RIGHT 0x63u
#define MCU_ZOOM 0x64u

#define MCU_FADER_TOUCH_BASE 0x68u /* +0..7, 0x70 = master */

/* ---- PreSonus FaderPort 8/16 native Session Navigator switches (MIDI ch 1) ----------- */
#define FP8_NAV_CHANNEL 0x36u      /* 54: Channel mode */
#define FP8_NAV_ZOOM 0x37u         /* 55: Zoom mode */
#define FP8_NAV_SCROLL 0x38u       /* 56: Timeline scroll mode (so CC 0x3C scrubs timeline) */
#define FP8_NAV_BANK 0x39u         /* 57: Bank mode (Prev/Next bank by 8; Encoder Push = scroll selected) */
#define FP8_NAV_ENC_PUSH 0x53u     /* 83: Session Navigator encoder push */

/* ---- continuous ---------------------------------------------------------------- */
#define MCU_CC_VPOT_BASE 0x10u      /* +0..7, RELATIVE: bit6 = direction, bits 0..5 = steps */
#define MCU_CC_VPOT_RING_BASE 0x30u /* +0..7 */
#define MCU_CC_JOG 0x3Cu

#define MCU_VPOT_CW 0x00u           /* direction bit clear = clockwise */
#define MCU_VPOT_CCW 0x40u          /* direction bit set   = counter-clockwise */
#define MCU_VPOT_STEPS 0x3Fu

/* ---- LCD (SysEx) ---------------------------------------------------------------- */
#define MCU_SYSEX_LEN 4u            /* F0 00 00 66 */
#define MCU_LCD_CMD 0x12u
#define MCU_LCD_ROW_CHARS 56u
#define MCU_LCD_CHARS 112u          /* two rows */
#define MCU_STRIP_CHARS 7u

#define MCU_METER_CLIP 0x0Eu
#define MCU_METER_CLEAR 0x0Fu

#define MCU_STRIPS 8u
#define MCU_NO_STRIP 0xFFu

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_MCU_MAP_H */
