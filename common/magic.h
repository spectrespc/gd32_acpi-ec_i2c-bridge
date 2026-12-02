/*
 * Общие адреса и «магические» паттерны для bootloader/app.
 *
 * Слот 0x20004FF0..0x20004FFF не выделяется линкером (RAM заканчивается
 * на 0x20004FF0) и сохраняет содержимое между программными сбросами,
 * пока питание не пропало.
 */
#ifndef COMMON_MAGIC_H
#define COMMON_MAGIC_H

#include <stdint.h>

#define FLASH_BASE_ADDR       0x08000000u
#define BOOT_SIZE             0x4000u     /* 16 KiB */
#define APP_BASE_ADDR         0x08004000u
#define APP_END_ADDR          0x0800FC00u /* исключительно, 47 KiB */
#define SETTINGS_ADDR         0x0800FC00u
#define FLASH_END_ADDR        0x08010000u

#define RAM_BASE_ADDR         0x20000000u
#define RAM_SIZE              0x4FF0u     /* 20 KiB минус 16 байт слота */
#define RAM_STACK_TOP         0x20004FF0u

#define MAGIC_SLOT_ADDR       0x20004FF0u
#define MAGIC_SLOT_SIZE       16u

#define BOOT_MAGIC            0x44465531u /* "DFU1" */
#define MODE_MAGIC            0x4D4F4431u /* "MOD1" */

#define FLASH_PAGE_SIZE       0x400u      /* 1 KiB */

/* Значения режима моста (settings_t.default_mode / MODE-команда). */
#define BRIDGE_MODE_CUSTOM    0u
#define BRIDGE_MODE_TINY      1u
#define BRIDGE_MODE_CP2112    2u

static inline volatile uint32_t *magic_slot(void)
{
    return (volatile uint32_t *)MAGIC_SLOT_ADDR;
}

static inline void magic_set(uint32_t value)
{
    magic_slot()[0] = value;
}

static inline uint32_t magic_get(void)
{
    return magic_slot()[0];
}

static inline void magic_set_mode(uint32_t mode)
{
    magic_slot()[0] = MODE_MAGIC;
    magic_slot()[1] = mode;
}

static inline uint32_t magic_get_mode(void)
{
    return magic_slot()[1];
}

static inline void magic_clear(void)
{
    magic_slot()[0] = 0u;
    magic_slot()[1] = 0u;
    magic_slot()[2] = 0u;
    magic_slot()[3] = 0u;
}

/* Проверка таблицы векторов приложения (SP и Reset_Handler). */
static inline int app_is_valid(void)
{
    uint32_t sp = *(const volatile uint32_t *)APP_BASE_ADDR;
    uint32_t rv = *(const volatile uint32_t *)(APP_BASE_ADDR + 4u);

    if ((sp < (RAM_BASE_ADDR + 0x100u)) || (sp > RAM_BASE_ADDR + RAM_SIZE)) {
        return 0;
    }
    if ((rv < APP_BASE_ADDR) || (rv >= APP_END_ADDR)) {
        return 0;
    }
    if ((rv & 1u) == 0u) {
        return 0;
    }
    return 1;
}

#endif /* COMMON_MAGIC_H */