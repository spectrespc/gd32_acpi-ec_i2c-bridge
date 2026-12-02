#ifndef COMMON_STATUS_LED_H
#define COMMON_STATUS_LED_H

#include <stdint.h>

#define STATUS_LED_FAST_MS 100u  /* bootloader: ~5 Гц */
#define STATUS_LED_SLOW_MS 500u  /* приложение: ~1 Гц */

/* PA9, активный высокий (светодиод на GND через резистор). */
void status_led_init(void);
void status_led_set_period(uint16_t period_ms);
void status_led_poll(void);

#endif /* COMMON_STATUS_LED_H */