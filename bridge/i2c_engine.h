#ifndef BRIDGE_I2C_ENGINE_H
#define BRIDGE_I2C_ENGINE_H

#include <stdint.h>

typedef enum {
    I2C_RES_OK = 0,
    I2C_RES_NAK,
    I2C_RES_TIMEOUT,
    I2C_RES_ARB_LOST,
    I2C_RES_BUS_ERROR
} i2c_result_t;

/* 100 кГц или 400 кГц. */
void i2c_engine_init(uint32_t speed_hz);
uint32_t i2c_engine_speed(void);

/* Отдельный сегмент (используется i2c-tiny-usb: begin/end между вызовами).
 * stop=0 оставляет шину занятой для repeated START. */
i2c_result_t i2c_segment_write(uint8_t addr7, const uint8_t *data,
                               uint16_t len, int stop);
i2c_result_t i2c_segment_read(uint8_t addr7, uint8_t *data,
                              uint16_t len, int stop);

/* Составная транзакция: write, repeated START, read, STOP. */
i2c_result_t i2c_write_read(uint8_t addr7, const uint8_t *w, uint16_t wlen,
                            uint8_t *r, uint16_t rlen);

/* SMBus PEC (CRC-8, полином 0x07). */
uint8_t i2c_crc8(const uint8_t *data, uint32_t len);

#endif /* BRIDGE_I2C_ENGINE_H */