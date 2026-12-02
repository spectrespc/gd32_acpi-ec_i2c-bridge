/*
 * Медиа-слой DFU поверх common/fmc.c.
 * Пишем только в область приложения (0x08004000..0x0800FBFF).
 * Стирание страниц ленивое: страница стирается при первой записи в неё.
 */
#include "flash_if.h"

#include <string.h>

#include "fmc.h"

#define APP_PAGES  (APP_SIZE / FLASH_PAGE_SIZE)

static uint8_t g_page_erased[APP_PAGES];

static int addr_to_offset(uint32_t addr, uint32_t *offset)
{
    if (addr < APP_SIZE) {
        *offset = addr;
        return 0;
    }
    if ((addr >= APP_BASE_ADDR) && (addr < APP_END_ADDR)) {
        *offset = addr - APP_BASE_ADDR;
        return 0;
    }
    return -1;
}

static uint8_t flash_if_init(void)
{
    memset(g_page_erased, 0, sizeof(g_page_erased));
    return MAL_OK;
}

static uint8_t flash_if_deinit(void)
{
    return MAL_OK;
}

static uint8_t flash_if_erase(uint32_t addr)
{
    uint32_t off;
    uint32_t page;

    if (addr_to_offset(addr, &off) != 0) {
        return MAL_FAIL;
    }
    page = off / FLASH_PAGE_SIZE;

    if (fmc_erase_page(APP_BASE_ADDR + page * FLASH_PAGE_SIZE) != 0) {
        return MAL_FAIL;
    }
    g_page_erased[page] = 1u;
    return MAL_OK;
}

static uint8_t flash_if_write(uint8_t *buf, uint32_t addr, uint32_t len)
{
    uint32_t off;

    if ((len == 0u) || (addr_to_offset(addr, &off) != 0) ||
        ((off + len) > APP_SIZE)) {
        return MAL_FAIL;
    }
    if (((addr & 3u) != 0u) || ((len & 3u) != 0u)) {
        /* dfu-util в плоском режиме всегда шлёт выровненные блоки,
         * кроме последнего; хвост добивается 0xFF внутри fmc_program. */
        if ((addr & 3u) != 0u) {
            return MAL_FAIL;
        }
    }

    while (len > 0u) {
        uint32_t page = off / FLASH_PAGE_SIZE;
        uint32_t page_off = off % FLASH_PAGE_SIZE;
        uint32_t chunk = FLASH_PAGE_SIZE - page_off;

        if (chunk > len) {
            chunk = len;
        }
        if (!g_page_erased[page]) {
            if (fmc_erase_page(APP_BASE_ADDR + page * FLASH_PAGE_SIZE) != 0) {
                return MAL_FAIL;
            }
            g_page_erased[page] = 1u;
        }
        if (fmc_program(APP_BASE_ADDR + off, buf, chunk) != 0) {
            return MAL_FAIL;
        }
        buf += chunk;
        off += chunk;
        len -= chunk;
    }
    return MAL_OK;
}

static uint8_t *flash_if_read(uint8_t *buf, uint32_t addr, uint32_t len)
{
    uint32_t off;

    if ((addr_to_offset(addr, &off) == 0) && ((off + len) <= APP_SIZE)) {
        memcpy(buf, (const void *)(APP_BASE_ADDR + off), len);
    }
    return buf;
}

static uint8_t flash_if_checkaddr(uint32_t addr)
{
    uint32_t off;
    return (addr_to_offset(addr, &off) == 0) ? MAL_OK : MAL_FAIL;
}

dfu_mal_prop DFU_Flash_cb = {
    .pstr_desc      = (const uint8_t *)FLASH_IF_STRING,
    .mal_init       = flash_if_init,
    .mal_deinit     = flash_if_deinit,
    .mal_erase      = flash_if_erase,
    .mal_write      = flash_if_write,
    .mal_read       = flash_if_read,
    .mal_checkaddr  = flash_if_checkaddr,
    .erase_timeout  = 20u,
    .write_timeout  = 10u
};