#ifndef BOOTLOADER_FLASH_IF_H
#define BOOTLOADER_FLASH_IF_H

#include "dfu_mal.h"
#include "magic.h"

#define APP_SIZE          (APP_END_ADDR - APP_BASE_ADDR)

/* DFU-адрес может быть как абсолютным (0x08004000..), так и смещением
 * от начала flash (0..APP_SIZE-1). Всё остальное защищено. */
#define IS_PROTECTED_AREA(a) \
    (!((((uint32_t)(a)) < APP_SIZE) || \
       ((((uint32_t)(a)) >= APP_BASE_ADDR) && (((uint32_t)(a)) < APP_END_ADDR))))

#define FLASH_IF_STRING   "GD32E103 app"

extern dfu_mal_prop DFU_Flash_cb;

#endif /* BOOTLOADER_FLASH_IF_H */