#ifndef BRIDGE_LED_STRIP_H
#define BRIDGE_LED_STRIP_H

#include <stdint.h>

#define LED_STRIP_MAX 4u

/* PA7, WS2812B: данные в порядке G,R,B на каждый светодиод. */
void led_strip_init(void);

/* grb: count * 3 байт (G,R,B), brightness 0..255 — общая яркость.
 * Обновление занимает ~120 мкс с запрещёнными прерываниями + reset 80 мкс. */
void led_strip_show(const uint8_t *grb, uint8_t count, uint8_t brightness);

#endif /* BRIDGE_LED_STRIP_H */