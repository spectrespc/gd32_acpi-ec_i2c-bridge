/*
 * Виртуальные I2C-устройства на стороне моста.
 *
 * Адрес VIRT_I2C_ADDR (по умолчанию 0x30) не выпускается на физическую
 * шину; остальные адреса проходят на реальную I2C. Контроллер управляет
 * лентой WS2812B (PA7), PWM-подсветкой (PA6), LTE и NTC.
 *
 * Модель регистров:
 *   0x00 ID (0x57), 0x01 VERSION, 0x02 LED_COUNT (4), 0x03 BRIGHTNESS,
 *   0x04 COMMIT (запись 1), 0x05 BACKLIGHT, 0x06 PWM_KHZ, 0x07 STATUS,
 *   0x10..0x1B — 4 x (G,R,B).
 *
 * Запись: [reg, data...] (авто-инкремент), чтение: записать reg, читать N.
 * Обновление ленты выполняется автоматически после записи LED-регистров
 * или BRIGHTNESS; COMMIT=1 форсирует обновление.
 */
#include "virtual_i2c.h"

#include <string.h>

#include "time.h"

#include "backlight.h"
#include "board_io.h"
#include "boot.h"
#include "magic.h"
#include "settings.h"
#include "led_strip.h"
#include "smbus.h"

#define VIRT_LED_COUNT  4u

static uint8_t g_regs[VIRT_REG_SPAN];
static uint8_t g_ptr;
static uint8_t g_dirty;
static uint8_t g_current_mode;
static uint8_t g_mode_pending;
static uint8_t g_mode_request;
static uint8_t g_mode_persist;
static uint8_t g_dfu_pending;

static uint8_t read_reg(uint8_t reg)
{
    uint16_t raw;

    switch (reg) {
    case VIRT_REG_COMMIT:
    case VIRT_REG_LTE_RESET:
        return 0u;
    case VIRT_REG_LTE_POWER:
        return (uint8_t)(board_io_lte_power_get() ? 1u : 0u);
    case VIRT_REG_THERM_LO:
        raw = board_io_therm_raw();
        return (uint8_t)(raw & 0xFFu);
    case VIRT_REG_THERM_HI:
        raw = board_io_therm_raw();
        return (uint8_t)(raw >> 8);
    case VIRT_REG_MODE:
        return g_current_mode;
    case VIRT_REG_DFU:
        return 0u;
    case VIRT_REG_LTE_RST_LINE:
        return (uint8_t)(board_io_lte_reset_raw() ? 1u : 0u);
    case VIRT_REG_LTE_PWR_LINE:
        return (uint8_t)(board_io_lte_power_raw() ? 1u : 0u);
    case VIRT_REG_LTE_PWR_RAW:
        return (uint8_t)(board_io_lte_power_raw() ? 1u : 0u);
    case VIRT_REG_LTE_RST_RAW:
        return (uint8_t)(board_io_lte_reset_raw() ? 1u : 0u);
    case VIRT_REG_AP5:
        return (uint8_t)(board_io_ap5_get() ? 1u : 0u);
    default:
        break;
    }
    if (reg >= VIRT_REG_SPAN) {
        return 0u;
    }
    return g_regs[reg];
}

static void apply(void)
{
    if (g_dirty != 0u) {
        g_dirty = 0u;
        led_strip_show(&g_regs[VIRT_REG_LED_BASE], VIRT_LED_COUNT,
                       g_regs[VIRT_REG_BRIGHTNESS]);
    }
}

static void write_reg(uint8_t reg, uint8_t value)
{
    if (reg >= VIRT_REG_SPAN) {
        return;
    }

    switch (reg) {
    case VIRT_REG_BRIGHTNESS:
        g_regs[reg] = value;
        g_dirty = 1u;
        break;
    case VIRT_REG_COMMIT:
        if (value != 0u) {
            g_dirty = 1u;
        }
        break;
    case VIRT_REG_BACKLIGHT:
        g_regs[reg] = value;
        backlight_set(value);
        break;
    case VIRT_REG_LTE_RESET:
        if (value != 0u) {
            board_io_lte_reset();
        }
        break;
    case VIRT_REG_LTE_POWER:
        board_io_lte_power((value != 0u) ? 1 : 0);
        break;
    case VIRT_REG_THERM_LO:
    case VIRT_REG_THERM_HI:
    case VIRT_REG_LTE_RST_LINE:
    case VIRT_REG_LTE_PWR_LINE:
        break; /* read-only */
    case VIRT_REG_MODE: {
        uint8_t mode = (uint8_t)(value & 0x7Fu);
        if (mode <= BRIDGE_MODE_CP2112) {
            g_mode_request = mode;
            g_mode_persist = ((value & 0x80u) != 0u) ? 1u : 0u;
            g_mode_pending = 1u;
        }
        break;
    }
    case VIRT_REG_DFU:
        if (value != 0u) {
            g_dfu_pending = 1u;
        }
        break;
    case VIRT_REG_LTE_PWR_RAW:
        board_io_lte_power_raw_set(value ? 1 : 0);
        break;
    case VIRT_REG_LTE_RST_RAW:
        board_io_lte_reset_raw_set(value ? 1 : 0);
        break;
    case VIRT_REG_AP5:
        board_io_ap5(value ? 1 : 0);
        break;
    default:
        g_regs[reg] = value;
        if ((reg >= VIRT_REG_LED_BASE) &&
            (reg < (uint8_t)(VIRT_REG_LED_BASE + VIRT_LED_COUNT * 3u))) {
            g_dirty = 1u;
        }
        break;
    }
}

void virtual_i2c_init(void)
{
    memset(g_regs, 0, sizeof(g_regs));
    g_regs[VIRT_REG_ID] = 0x57u;
    g_regs[VIRT_REG_VERSION] = 0x01u;
    g_regs[VIRT_REG_LED_COUNT] = VIRT_LED_COUNT;
    g_regs[VIRT_REG_BRIGHTNESS] = 255u;
    g_regs[VIRT_REG_BACKLIGHT] = 0u;
    g_regs[VIRT_REG_PWM_KHZ] = 1u;
    g_ptr = 0u;
    g_dirty = 0u;
    g_current_mode = BRIDGE_MODE_CUSTOM;
    g_mode_pending = 0u;
    g_mode_request = BRIDGE_MODE_CUSTOM;
    g_mode_persist = 0u;
    g_dfu_pending = 0u;

    led_strip_init();
    backlight_init();
    backlight_set(0u);
}

void virtual_i2c_set_mode(uint8_t mode)
{
    g_current_mode = mode;
}

void virtual_i2c_poll(void)
{
    settings_t s;

    if (g_dfu_pending != 0u) {
        g_dfu_pending = 0u;
        delay_ms(50);
        magic_set(BOOT_MAGIC);
        boot_reset();
    }

    if (g_mode_pending == 0u) {
        return;
    }
    g_mode_pending = 0u;

    /* Дать хосту дочитать ответ на I2C-транзакцию. */
    delay_ms(50);

    if (g_mode_persist != 0u) {
        settings_load(&s);
        s.default_mode = g_mode_request;
        (void)settings_save(&s);
    }

    magic_set_mode(g_mode_request);
    boot_reset();
}

int virt_i2c_claimed(uint8_t addr7)
{
    return addr7 == VIRT_I2C_ADDR;
}

i2c_result_t virt_i2c_write(uint8_t addr7, const uint8_t *data, uint16_t len)
{
    uint16_t i;

    (void)addr7;

    if ((len == 0u) || (data == 0)) {
        return I2C_RES_OK; /* probe/quick */
    }

    g_ptr = data[0];
    for (i = 1u; i < len; i++) {
        write_reg(g_ptr, data[i]);
        g_ptr = (uint8_t)((g_ptr + 1u) & (VIRT_REG_SPAN - 1u));
    }
    apply();
    return I2C_RES_OK;
}

i2c_result_t virt_i2c_read(uint8_t addr7, uint8_t *data, uint16_t len)
{
    uint16_t i;

    (void)addr7;

    for (i = 0u; i < len; i++) {
        data[i] = read_reg(g_ptr);
        g_ptr = (uint8_t)((g_ptr + 1u) & (VIRT_REG_SPAN - 1u));
    }
    return I2C_RES_OK;
}

i2c_result_t virt_i2c_write_read(uint8_t addr7,
                                 const uint8_t *w, uint16_t wlen,
                                 uint8_t *r, uint16_t rlen)
{
    i2c_result_t res = virt_i2c_write(addr7, w, wlen);

    if (res != I2C_RES_OK) {
        return res;
    }
    return virt_i2c_read(addr7, r, rlen);
}

static uint8_t block_count(uint8_t reg)
{
    if (reg == VIRT_REG_ID) {
        return 16u; /* 0x00..0x0F */
    }
    if ((reg >= VIRT_REG_LED_BASE) &&
        (reg < (uint8_t)(VIRT_REG_LED_BASE + VIRT_LED_COUNT * 3u))) {
        return (uint8_t)(VIRT_REG_LED_BASE + VIRT_LED_COUNT * 3u - reg);
    }
    return 0u;
}

i2c_result_t virt_i2c_smbus(uint8_t addr7, uint8_t type,
                            const uint8_t *req, uint16_t reqlen,
                            uint8_t *resp, uint16_t *resplen)
{
    uint8_t tmp[34];

    switch (type) {
    case SMBUS_QUICK:
        if (reqlen != 0u) {
            return I2C_RES_PARAM;
        }
        return I2C_RES_OK;

    case SMBUS_SEND_BYTE:
        if (reqlen != 1u) {
            return I2C_RES_PARAM;
        }
        return virt_i2c_write(addr7, req, 1u);

    case SMBUS_RECEIVE_BYTE:
        if (reqlen != 0u) {
            return I2C_RES_PARAM;
        }
        *resplen = 1u;
        return virt_i2c_read(addr7, resp, 1u);

    case SMBUS_WRITE_BYTE:
    case SMBUS_WRITE_WORD:
        if ((reqlen < 2u) || (reqlen > 3u)) {
            return I2C_RES_PARAM;
        }
        *resplen = 0u;
        return virt_i2c_write(addr7, req, reqlen);

    case SMBUS_READ_BYTE:
    case SMBUS_READ_WORD: {
        uint16_t n = (type == SMBUS_READ_BYTE) ? 1u : 2u;
        i2c_result_t res;
        if (reqlen != 1u) {
            return I2C_RES_PARAM;
        }
        res = virt_i2c_write(addr7, req, 1u);
        if (res != I2C_RES_OK) {
            return res;
        }
        *resplen = n;
        return virt_i2c_read(addr7, resp, n);
    }

    case SMBUS_BLOCK_WRITE: {
        uint8_t count;
        if ((reqlen < 2u) || (reqlen > 34u)) {
            return I2C_RES_PARAM;
        }
        count = req[1];
        if ((uint16_t)count + 2u != reqlen) {
            return I2C_RES_PARAM;
        }
        tmp[0] = req[0];
        memcpy(&tmp[1], &req[2], count);
        *resplen = 0u;
        return virt_i2c_write(addr7, tmp, (uint16_t)(count + 1u));
    }

    case SMBUS_BLOCK_READ: {
        uint8_t count;
        i2c_result_t res;
        if (reqlen != 1u) {
            return I2C_RES_PARAM;
        }
        res = virt_i2c_write(addr7, req, 1u);
        if (res != I2C_RES_OK) {
            return res;
        }
        count = block_count(req[0]);
        resp[0] = count;
        if (count > 0u) {
            res = virt_i2c_read(addr7, &resp[1], count);
            if (res != I2C_RES_OK) {
                return res;
            }
        }
        *resplen = (uint16_t)(count + 1u);
        return I2C_RES_OK;
    }

    case SMBUS_PROCESS_CALL: {
        i2c_result_t res;
        if (reqlen != 3u) {
            return I2C_RES_PARAM;
        }
        res = virt_i2c_write(addr7, req, 3u);
        if (res != I2C_RES_OK) {
            return res;
        }
        *resplen = 2u;
        return virt_i2c_read(addr7, resp, 2u);
    }

    case SMBUS_BLOCK_PROCESS_CALL: {
        uint8_t count;
        i2c_result_t res;
        if ((reqlen < 2u) || (reqlen > 34u)) {
            return I2C_RES_PARAM;
        }
        count = req[1];
        if ((uint16_t)count + 2u != reqlen) {
            return I2C_RES_PARAM;
        }
        tmp[0] = req[0];
        memcpy(&tmp[1], &req[2], count);
        res = virt_i2c_write(addr7, tmp, (uint16_t)(count + 1u));
        if (res != I2C_RES_OK) {
            return res;
        }
        count = block_count(req[0]);
        resp[0] = count;
        if (count > 0u) {
            res = virt_i2c_read(addr7, &resp[1], count);
            if (res != I2C_RES_OK) {
                return res;
            }
        }
        *resplen = (uint16_t)(count + 1u);
        return I2C_RES_OK;
    }

    default:
        return I2C_RES_PARAM;
    }
}