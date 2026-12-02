#ifndef COMMON_FMC_H
#define COMMON_FMC_H

#include <stdint.h>

/* API поверх gd32e10x_fmc: страница 1 КиБ, программирование словами. */
int fmc_erase_page(uint32_t addr);
int fmc_program(uint32_t addr, const uint8_t *data, uint32_t len);
int fmc_is_erased(uint32_t addr, uint32_t len);

#endif /* COMMON_FMC_H */