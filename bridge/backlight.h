#ifndef BRIDGE_BACKLIGHT_H
#define BRIDGE_BACKLIGHT_H

#include <stdint.h>

/* PA6 = TIMER2_CH0, PWM 1 кГц, активный высокий, 8-битная скважность. */
void backlight_init(void);
void backlight_set(uint8_t duty);

#endif /* BRIDGE_BACKLIGHT_H */