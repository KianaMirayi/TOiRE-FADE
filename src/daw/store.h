/* store.h -- the DAW block inside the app's 4 KiB store.
 *
 * The factory app keeps its own settings at offset 0 (a 10-byte struct, magic 'RFA1'), so
 * this block starts at 1024 and is 3072 bytes.  Every block starts with a head that says
 * who owns it: a wrong offset then fails loudly instead of quietly eating the other side.
 */
#ifndef TOIRE_DAW_STORE_H
#define TOIRE_DAW_STORE_H

#include <stdint.h>

#include "config.h"

struct resona_platform;

#ifdef __cplusplus
extern "C" {
#endif

#define DAW_STORE_OFFSET 1024u
#define DAW_STORE_CAP 3072u
#define DAW_STORE_MAGIC 0x31444654u /* 'TFD1' */
#define DAW_STORE_OWNER 0x544F4952u /* 'TOIR' */
#define DAW_STORE_VERSION 1u

typedef struct {
    uint32_t magic;   /* 'TFD1' */
    uint16_t version;
    uint16_t bytes;   /* sizeof(daw_config) when written */
    uint32_t owner;   /* 'TOIR': a wrong offset fails instead of eating the other app's data */
    uint32_t crc;     /* crc32 over the payload as written */
} store_head;

/* Both return 0 on success, -1 when the block is absent/corrupt/foreign and cfg is left
 * untouched.  The caller is expected to fall back to defaults. */
int daw_store_load(const struct resona_platform *P, uint32_t offset, uint32_t cap,
                   daw_config *out);
int daw_store_save(const struct resona_platform *P, uint32_t offset, uint32_t cap,
                   const daw_config *cfg);

#ifdef __cplusplus
}
#endif
#endif /* TOIRE_DAW_STORE_H */
