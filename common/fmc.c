#include "fmc.h"

#include "gd32e10x.h"
#include "magic.h"
#include "time.h"

/* Внутренний таймаут SDK (0x100000 итераций) может оказаться короче
 * реального времени стирания страницы. Если он сработал, но операция
 * ещё идёт — дожидаемся завершения по DWT. */
static fmc_state_enum fmc_wait_extended(fmc_state_enum st)
{
    uint32_t start;

    if (st == FMC_READY) {
        return st;
    }

    start = time_cycles();
    while ((FMC_STAT & FMC_STAT_BUSY) != 0u) {
        if ((time_cycles() - start) > (300u * time_cycles_per_ms())) {
            return FMC_TOERR;
        }
    }
    if ((FMC_STAT & (FMC_STAT_PGERR | FMC_STAT_PGAERR | FMC_STAT_WPERR)) != 0u) {
        return FMC_TOERR;
    }
    return FMC_READY;
}

static void fmc_flags_clear(void)
{
    fmc_flag_clear(FMC_FLAG_END | FMC_FLAG_WPERR | FMC_FLAG_PGERR | FMC_FLAG_PGAERR);
}

int fmc_erase_page(uint32_t addr)
{
    fmc_state_enum st;

    if ((addr & (FLASH_PAGE_SIZE - 1u)) != 0u) {
        return -1;
    }

    fmc_unlock();
    fmc_flags_clear();
    st = fmc_page_erase(addr);
    st = fmc_wait_extended(st);
    fmc_flags_clear();
    fmc_lock();

    return (st == FMC_READY) ? 0 : -1;
}

int fmc_program(uint32_t addr, const uint8_t *data, uint32_t len)
{
    uint32_t i;
    uint32_t word;
    fmc_state_enum st;

    if ((addr & 3u) != 0u) {
        return -1;
    }

    fmc_unlock();
    fmc_flags_clear();

    for (i = 0U; i < len; i += 4U) {
        uint32_t n = len - i;
        if (n >= 4U) {
            word = (uint32_t)data[i]
                 | ((uint32_t)data[i + 1u] << 8)
                 | ((uint32_t)data[i + 2u] << 16)
                 | ((uint32_t)data[i + 3u] << 24);
        } else {
            /* Хвост: страница уже стёрта, дополняем 0xFF. */
            word = 0xFFFFFFFFu;
            uint8_t *p = (uint8_t *)&word;
            uint32_t k;
            for (k = 0U; k < n; k++) {
                p[k] = data[i + k];
            }
        }

        st = fmc_wait_extended(fmc_word_program(addr + i, word));
        if (st != FMC_READY) {
            fmc_flags_clear();
            fmc_lock();
            return -1;
        }
        if (*(const volatile uint32_t *)(addr + i) != word) {
            fmc_flags_clear();
            fmc_lock();
            return -1;
        }
    }

    fmc_flags_clear();
    fmc_lock();
    return 0;
}

int fmc_is_erased(uint32_t addr, uint32_t len)
{
    uint32_t i;

    for (i = 0U; i < len; i += 4U) {
        if (*(const volatile uint32_t *)(addr + i) != 0xFFFFFFFFu) {
            return 0;
        }
    }
    return 1;
}