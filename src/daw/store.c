/* store.c -- see store.h.  No libc, no heap. */
#include "store.h"

#include <resona/platform.h>

static uint32_t crc32(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t i;
    int bit;

    for (i = 0; i < len; ++i) {
        crc ^= data[i];
        for (bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(0 - (crc & 1u)));
        }
    }
    return ~crc;
}

static void copy_bytes(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; ++i) {
        dst[i] = src[i];
    }
}

static void zero_bytes(uint8_t *dst, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; ++i) {
        dst[i] = 0u;
    }
}

int daw_store_load(const struct resona_platform *P, uint32_t offset, uint32_t cap,
                   daw_config *out)
{
    store_head head;
    uint8_t payload[sizeof(daw_config)];
    uint32_t need;

    if (!P || !P->app_store_read || !out) {
        return -1;
    }
    need = (uint32_t)sizeof(store_head) + (uint32_t)sizeof(daw_config);
    if (cap < need) {
        return -1;
    }
    zero_bytes((uint8_t *)&head, (uint32_t)sizeof head);
    if (P->app_store_read(offset, &head, (uint32_t)sizeof head) != RESONA_OK) {
        return -1;
    }
    if (head.magic != DAW_STORE_MAGIC || head.version != DAW_STORE_VERSION ||
        head.owner != DAW_STORE_OWNER || head.bytes != (uint16_t)sizeof(daw_config)) {
        return -1;
    }
    if (P->app_store_read(offset + (uint32_t)sizeof head, payload,
                          (uint32_t)sizeof payload) != RESONA_OK) {
        return -1;
    }
    if (crc32(payload, (uint32_t)sizeof payload) != head.crc) {
        return -1;
    }
    copy_bytes((uint8_t *)out, payload, (uint32_t)sizeof payload);
    return 0;
}

int daw_store_save(const struct resona_platform *P, uint32_t offset, uint32_t cap,
                   const daw_config *cfg)
{
    store_head head;
    uint8_t payload[sizeof(daw_config)];

    if (!P || !P->app_store_write || !cfg) {
        return -1;
    }
    if (cap < (uint32_t)sizeof(store_head) + (uint32_t)sizeof(daw_config)) {
        return -1;
    }
    copy_bytes(payload, (const uint8_t *)cfg, (uint32_t)sizeof payload);
    zero_bytes((uint8_t *)&head, (uint32_t)sizeof head);
    head.magic = DAW_STORE_MAGIC;
    head.version = DAW_STORE_VERSION;
    head.bytes = (uint16_t)sizeof(daw_config);
    head.owner = DAW_STORE_OWNER;
    head.crc = crc32(payload, (uint32_t)sizeof payload);
    /* Write payload before head so an interrupted write leaves old/invalid CRC instead of
     * a committed header pointing at stale or partial payload bytes. */
    if (P->app_store_write(offset + (uint32_t)sizeof head, payload,
                           (uint32_t)sizeof payload) != RESONA_OK) {
        return -1;
    }
    if (P->app_store_write(offset, &head, (uint32_t)sizeof head) != RESONA_OK) {
        return -1;
    }
    return 0;
}
