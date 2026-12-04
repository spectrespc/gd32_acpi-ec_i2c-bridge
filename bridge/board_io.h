#ifndef BRIDGE_BOARD_IO_H
#define BRIDGE_BOARD_IO_H

#include <stdint.h>

/* PB2 — LTE RESET (активный высокий: 1 = сброс, 0 = работа).
 * PC13 — LTE POWER (активный высокий, по умолчанию выключен).
 * PB1 — NTC 10k, ADC0 channel 9 (12 бит, 0..4095). */

#define BOARD_LTE_RESET_MS 500u

void board_io_init(void);
void board_io_poll(void);

void board_io_lte_reset(void);
void board_io_lte_power(int on);
void board_io_ap5(int on);              /* PB12: питание 5 В адаптера */
int board_io_ap5_get(void);
int board_io_lte_power_get(void);      /* логическое состояние (0/1) */
int board_io_lte_power_raw(void);      /* фактический уровень PC13 */
int board_io_lte_reset_raw(void);      /* фактический уровень PB2 (1=reset) */
void board_io_lte_power_raw_set(int level); /* диагностика: прямой PC13 */
void board_io_lte_reset_raw_set(int level); /* диагностика: прямой PB2 */

uint16_t board_io_therm_raw(void);

#endif /* BRIDGE_BOARD_IO_H */