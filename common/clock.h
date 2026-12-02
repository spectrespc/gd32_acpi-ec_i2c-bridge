#ifndef COMMON_CLOCK_H
#define COMMON_CLOCK_H

#include <stdint.h>

/* SystemInit (SDK) уже настроил 120 МГц от HXTAL 8 МГц.
 * Здесь: USB = PLL/2.5 = 48 МГц, такты периферии, пины USB/I2C. */
void clock_init(void);

/* Пины I2C1: PB10 = SCL, PB11 = SDA (AF open-drain). */
void clock_i2c_pins_init(void);

/* Отключить USBFS (также снимает внутренний pull-up DP). */
void clock_usb_deinit(void);

#endif /* COMMON_CLOCK_H */