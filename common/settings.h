#ifndef COMMON_SETTINGS_H
#define COMMON_SETTINGS_H

#include <stdint.h>

#define SETTINGS_MAGIC 0x5A79u /* v2: default_mode = CP2112 */

typedef struct {
    uint16_t magic;
    uint8_t  default_mode;   /* BRIDGE_MODE_* */
    uint8_t  hold_in_dfu;    /* 0/1 */
    uint8_t  speed_code;     /* 0 = 100 кГц, 1 = 400 кГц */
    uint8_t  flags;
    uint8_t  reserved[8];
    uint8_t  crc8;
    uint8_t  pad;
} settings_t;

/* Читает страницу настроек; при неверной магии/CRC возвращает defaults. */
void settings_load(settings_t *s);

/* Стирает страницу настроек и записывает структуру. */
int settings_save(const settings_t *s);

#endif /* COMMON_SETTINGS_H */