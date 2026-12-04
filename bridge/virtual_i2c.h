#ifndef BRIDGE_VIRTUAL_I2C_H
#define BRIDGE_VIRTUAL_I2C_H

#include <stdint.h>

#include "i2c_engine.h"

/* Один виртуальный контроллер (WS2812B + подсветка + LTE + NTC).
 * Адрес можно изменить здесь; остальные адреса идут на физическую шину. */
#define VIRT_I2C_ADDR       0x30u

/* Карта регистров (запись: [reg, data...], чтение: write reg, read N). */
#define VIRT_REG_ID         0x00u   /* RO: 0x57 */
#define VIRT_REG_VERSION    0x01u   /* RO: 0x01 */
#define VIRT_REG_LED_COUNT  0x02u   /* RO: 4 */
#define VIRT_REG_BRIGHTNESS 0x03u   /* RW: 0..255 */
#define VIRT_REG_COMMIT     0x04u   /* WO: 1 = обновить ленту */
#define VIRT_REG_BACKLIGHT  0x05u   /* RW: 0..255 (PWM PA6) */
#define VIRT_REG_PWM_KHZ    0x06u   /* RO: 1 (кГц) */
#define VIRT_REG_STATUS     0x07u   /* RO: 0 */
#define VIRT_REG_LTE_RESET  0x08u   /* WO: 1 = импульс сброса LTE (PB2) */
#define VIRT_REG_LTE_POWER  0x09u   /* RW: 0/1 питание LTE (PC13) */
#define VIRT_REG_THERM_LO   0x0Au   /* RO: ADC NTC, младший байт */
#define VIRT_REG_THERM_HI   0x0Bu   /* RO: ADC NTC, старший байт */
#define VIRT_REG_MODE       0x0Cu   /* WO: mode | 0x80=persist, затем reset */
#define VIRT_REG_DFU        0x0Du   /* WO: 1 = перезагрузка в DFU */
#define VIRT_REG_LTE_RST_LINE 0x0Eu /* RO: фактический уровень PB2 (1=reset) */
#define VIRT_REG_LTE_PWR_LINE 0x0Fu /* RO: фактический уровень PC13 */
#define VIRT_REG_LTE_PWR_RAW 0x1Cu  /* RW: прямой уровень PC13 (диагностика) */
#define VIRT_REG_LTE_RST_RAW 0x1Du  /* RW: прямой уровень PB2 (диагностика) */
#define VIRT_REG_AP5        0x1Eu   /* RW: PB12, питание 5 В адаптера */
#define VIRT_REG_LED_BASE   0x10u   /* RW: 4 x (G,R,B) = 0x10..0x1B */
#define VIRT_REG_SPAN       0x20u

void virtual_i2c_init(void);
void virtual_i2c_set_mode(uint8_t mode);
void virtual_i2c_poll(void);
int virt_i2c_claimed(uint8_t addr7);

i2c_result_t virt_i2c_write(uint8_t addr7, const uint8_t *data, uint16_t len);
i2c_result_t virt_i2c_read(uint8_t addr7, uint8_t *data, uint16_t len);
i2c_result_t virt_i2c_write_read(uint8_t addr7,
                                 const uint8_t *w, uint16_t wlen,
                                 uint8_t *r, uint16_t rlen);

/* SMBus-транзакция к виртуальному устройству (PEC не поддерживается). */
i2c_result_t virt_i2c_smbus(uint8_t addr7, uint8_t type,
                            const uint8_t *req, uint16_t reqlen,
                            uint8_t *resp, uint16_t *resplen);

#endif /* BRIDGE_VIRTUAL_I2C_H */