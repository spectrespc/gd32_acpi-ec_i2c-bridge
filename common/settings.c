#include "settings.h"

#include <stddef.h>
#include <string.h>

#include "fmc.h"
#include "magic.h"

/* CRC8, полином 0x07 (SMBus PEC). */
static uint8_t crc8(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0u;
    uint32_t i;

    for (i = 0U; i < len; i++) {
        uint8_t bit;
        crc ^= data[i];
        for (bit = 0U; bit < 8U; bit++) {
            if (crc & 0x80u) {
                crc = (uint8_t)((crc << 1) ^ 0x07u);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }
    return crc;
}

static void settings_defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->magic = SETTINGS_MAGIC;
    s->default_mode = BRIDGE_MODE_CUSTOM;
    s->hold_in_dfu = 0u;
    s->speed_code = 0u;
    s->crc8 = crc8((const uint8_t *)s, offsetof(settings_t, crc8));
}

void settings_load(settings_t *s)
{
    const settings_t *flash = (const settings_t *)SETTINGS_ADDR;

    memcpy(s, flash, sizeof(*s));

    if ((s->magic != SETTINGS_MAGIC) ||
        (s->crc8 != crc8((const uint8_t *)s, offsetof(settings_t, crc8))) ||
        (s->default_mode > BRIDGE_MODE_CP2112) ||
        (s->speed_code > 1u)) {
        settings_defaults(s);
    }
}

int settings_save(const settings_t *s)
{
    settings_t tmp;

    memcpy(&tmp, s, sizeof(tmp));
    tmp.magic = SETTINGS_MAGIC;
    tmp.crc8 = crc8((const uint8_t *)&tmp, offsetof(settings_t, crc8));

    if (fmc_erase_page(SETTINGS_ADDR) != 0) {
        return -1;
    }
    return fmc_program(SETTINGS_ADDR, (const uint8_t *)&tmp, sizeof(tmp));
}