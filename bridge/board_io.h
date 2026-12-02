#ifndef BRIDGE_BOARD_IO_H
#define BRIDGE_BOARD_IO_H

#include <stdint.h>

/* PB2 — LTE RESET_N (активный низкий, импульс 100 мс).
 * PC13 — LTE POWER (активный высокий, по умолчанию выключен).
 * PB1 — NTC 10k, ADC0 channel 9 (12 бит, 0..4095). */

#define BOARD_LTE_RESET_MS 100u

void board_io_init(void);
void board_io_poll(void);

void board_io_lte_reset(void);
void board_io_lte_power(int on);
int board_io_lte_power_get(void);

uint16_t board_io_therm_raw(void);

#endif /* BRIDGE_BOARD_IO_H */