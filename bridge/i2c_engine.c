/*
 * I2C1 master (PB10/PB11) с опросом флагов и таймаутами по DWT.
 *
 * Примечание по clock stretching: аппаратный I2C сам удерживает передачу,
 * пока slave не отпустит SCL; опрос флагов с таймаутом корректно это
 * обрабатывает. Прерывания не используются, чтобы исключить взаимные
 * блокировки USB ISR и I2C.
 */
#include "i2c_engine.h"

#include "gd32e10x.h"
#include "time.h"

#define I2C_PERIPH       I2C1
#define I2C_TIMEOUT_MS   100u

static uint32_t g_speed_hz = 100000u;
static int g_bus_held;

static uint32_t cycles_for_ms(uint32_t ms)
{
    return ms * time_cycles_per_ms();
}

static int timeout_hit(uint32_t start, uint32_t ms)
{
    return (time_cycles() - start) > cycles_for_ms(ms);
}

static i2c_result_t check_errors(void)
{
    if (i2c_flag_get(I2C_PERIPH, I2C_FLAG_LOSTARB)) {
        i2c_flag_clear(I2C_PERIPH, I2C_FLAG_LOSTARB);
        return I2C_RES_ARB_LOST;
    }
    if (i2c_flag_get(I2C_PERIPH, I2C_FLAG_BERR)) {
        i2c_flag_clear(I2C_PERIPH, I2C_FLAG_BERR);
        return I2C_RES_BUS_ERROR;
    }
    if (i2c_flag_get(I2C_PERIPH, I2C_FLAG_AERR)) {
        i2c_flag_clear(I2C_PERIPH, I2C_FLAG_AERR);
        return I2C_RES_NAK;
    }
    return I2C_RES_OK;
}

static void bus_stop(void)
{
    uint32_t start;

    i2c_stop_on_bus(I2C_PERIPH);
    start = time_cycles();
    while (i2c_flag_get(I2C_PERIPH, I2C_FLAG_I2CBSY)) {
        if (timeout_hit(start, I2C_TIMEOUT_MS)) {
            /* Отпустить шину принудительно. */
            i2c_software_reset_config(I2C_PERIPH, I2C_SRESET_SET);
            i2c_software_reset_config(I2C_PERIPH, I2C_SRESET_RESET);
            break;
        }
    }
    i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
    g_bus_held = 0;
}

static i2c_result_t bus_start(void)
{
    uint32_t start = time_cycles();

    if (!g_bus_held) {
        /* Ждём освобождения шины другим мастером. */
        while (i2c_flag_get(I2C_PERIPH, I2C_FLAG_I2CBSY)) {
            if (timeout_hit(start, I2C_TIMEOUT_MS)) {
                return I2C_RES_TIMEOUT;
            }
        }
    }

    i2c_start_on_bus(I2C_PERIPH);
    while (!i2c_flag_get(I2C_PERIPH, I2C_FLAG_SBSEND)) {
        if (timeout_hit(start, I2C_TIMEOUT_MS)) {
            bus_stop();
            return I2C_RES_TIMEOUT;
        }
        i2c_result_t e = check_errors();
        if (e != I2C_RES_OK) {
            bus_stop();
            return e;
        }
    }
    g_bus_held = 1;
    return I2C_RES_OK;
}

static i2c_result_t send_address(uint8_t addr7, int read)
{
    uint32_t start = time_cycles();

    i2c_master_addressing(I2C_PERIPH, (uint32_t)addr7 << 1,
                          read ? I2C_RECEIVER : I2C_TRANSMITTER);

    while (!i2c_flag_get(I2C_PERIPH, I2C_FLAG_ADDSEND)) {
        if (timeout_hit(start, I2C_TIMEOUT_MS)) {
            bus_stop();
            return I2C_RES_TIMEOUT;
        }
        i2c_result_t e = check_errors();
        if (e != I2C_RES_OK) {
            bus_stop();
            return e;
        }
    }
    i2c_flag_clear(I2C_PERIPH, I2C_FLAG_ADDSEND);
    return I2C_RES_OK;
}

static i2c_result_t write_data(const uint8_t *data, uint16_t len)
{
    uint16_t i;
    uint32_t start = time_cycles();

    if (len == 0u) {
        return I2C_RES_OK;
    }

    for (i = 0U; i < len; i++) {
        while (!i2c_flag_get(I2C_PERIPH, I2C_FLAG_TBE)) {
            if (timeout_hit(start, I2C_TIMEOUT_MS)) {
                return I2C_RES_TIMEOUT;
            }
            i2c_result_t e = check_errors();
            if (e != I2C_RES_OK) {
                return e;
            }
        }
        i2c_data_transmit(I2C_PERIPH, data[i]);
        i2c_result_t e = check_errors();
        if (e != I2C_RES_OK) {
            return e;
        }
    }

    /* Дождаться окончания передачи последнего байта. */
    while (!i2c_flag_get(I2C_PERIPH, I2C_FLAG_BTC)) {
        if (timeout_hit(start, I2C_TIMEOUT_MS)) {
            return I2C_RES_TIMEOUT;
        }
        i2c_result_t e = check_errors();
        if (e != I2C_RES_OK) {
            return e;
        }
    }
    return I2C_RES_OK;
}

static i2c_result_t read_data(uint8_t *data, uint16_t len, int ack_last)
{
    uint16_t i;
    uint32_t start = time_cycles();

    if (len == 0u) {
        return I2C_RES_OK;
    }

    for (i = 0U; i < len; i++) {
        if (!ack_last && (i == (uint16_t)(len - 1u))) {
            i2c_ack_config(I2C_PERIPH, I2C_ACK_DISABLE);
        }
        while (!i2c_flag_get(I2C_PERIPH, I2C_FLAG_RBNE)) {
            if (timeout_hit(start, I2C_TIMEOUT_MS)) {
                i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
                return I2C_RES_TIMEOUT;
            }
            i2c_result_t e = check_errors();
            if (e != I2C_RES_OK) {
                i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
                return e;
            }
        }
        data[i] = i2c_data_receive(I2C_PERIPH);
    }
    i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
    return I2C_RES_OK;
}

void i2c_engine_init(uint32_t speed_hz)
{
    if ((speed_hz < 50000u) || (speed_hz > 400000u)) {
        speed_hz = 100000u;
    }
    g_speed_hz = speed_hz;
    g_bus_held = 0;

    i2c_deinit(I2C_PERIPH);
    i2c_clock_config(I2C_PERIPH, speed_hz,
                     (speed_hz > 100000u) ? I2C_DTCY_16_9 : I2C_DTCY_2);
    i2c_mode_addr_config(I2C_PERIPH, I2C_I2CMODE_ENABLE, I2C_ADDFORMAT_7BITS, 0u);
    i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
    i2c_enable(I2C_PERIPH);
}

uint32_t i2c_engine_speed(void)
{
    return g_speed_hz;
}

i2c_result_t i2c_segment_write(uint8_t addr7, const uint8_t *data,
                               uint16_t len, int stop)
{
    i2c_result_t res;

    res = bus_start();
    if (res == I2C_RES_OK) {
        res = send_address(addr7, 0);
    }
    if (res == I2C_RES_OK) {
        res = write_data(data, len);
    }
    if (stop || (res != I2C_RES_OK)) {
        bus_stop();
    }
    return res;
}

i2c_result_t i2c_segment_read(uint8_t addr7, uint8_t *data,
                              uint16_t len, int stop)
{
    i2c_result_t res;

    res = bus_start();
    if (res == I2C_RES_OK) {
        res = send_address(addr7, 1);
    }
    if (res == I2C_RES_OK) {
        res = read_data(data, len, 0);
    }
    if (stop || (res != I2C_RES_OK)) {
        bus_stop();
    }
    return res;
}

i2c_result_t i2c_write_read(uint8_t addr7, const uint8_t *w, uint16_t wlen,
                            uint8_t *r, uint16_t rlen)
{
    i2c_result_t res;

    res = bus_start();
    if (res == I2C_RES_OK) {
        res = send_address(addr7, 0);
    }
    if (res == I2C_RES_OK) {
        res = write_data(w, wlen);
    }
    if (res == I2C_RES_OK) {
        res = bus_start();          /* repeated START */
    }
    if (res == I2C_RES_OK) {
        res = send_address(addr7, 1);
    }
    if (res == I2C_RES_OK) {
        res = read_data(r, rlen, 0);
    }
    bus_stop();
    return res;
}

i2c_result_t i2c_read_after_write(uint8_t addr7, uint8_t *buf, uint16_t len,
                                  int stop, int ack_last)
{
    i2c_result_t res;

    res = bus_start();
    if (res == I2C_RES_OK) {
        res = send_address(addr7, 1);
    }
    if (res == I2C_RES_OK) {
        res = read_data(buf, len, ack_last);
    }
    if (stop || (res != I2C_RES_OK)) {
        bus_stop();
    } else if (ack_last) {
        i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
    }
    return res;
}

i2c_result_t i2c_read_continue(uint8_t *buf, uint16_t len, int stop,
                               int ack_last)
{
    i2c_result_t res;

    if (!g_bus_held) {
        return I2C_RES_BUS_ERROR;
    }

    res = read_data(buf, len, ack_last);
    if (stop || (res != I2C_RES_OK)) {
        bus_stop();
    } else if (ack_last) {
        i2c_ack_config(I2C_PERIPH, I2C_ACK_ENABLE);
    }
    return res;
}

void i2c_bus_release(void)
{
    if (g_bus_held) {
        bus_stop();
    }
}

uint8_t i2c_crc8_update(uint8_t crc, const uint8_t *data, uint32_t len)
{
    uint32_t i;
    uint8_t bit;

    for (i = 0U; i < len; i++) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; bit++) {
            if (crc & 0x80u) {
                crc = (uint8_t)((crc << 1) ^ 0x07u);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }
    return crc;
}
uint8_t i2c_crc8(const uint8_t *data, uint32_t len)
{
    return i2c_crc8_update(0u, data, len);
}
