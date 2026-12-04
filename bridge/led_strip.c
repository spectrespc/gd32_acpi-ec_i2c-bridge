/*
 * WS2812B на PA6 (GPIO, bit-bang). Старая GD32-прошивка (_Soft.zip)
 * подтверждает: data — PA6, подсветка — PA7/TIMER13_CH0.
 *
 * Тайминги скопированы из старой GD32-прошивки (_Soft.zip, ws2812_set_color_3):
 * bit1: 14 циклов set + 5 reset; bit0: 7 set + 13 reset, MSB first.
 * PA6 — data; PB12/AP5 (5 В) включается в board_io_init().
 */
#include "led_strip.h"

#include "gd32e10x.h"
#include "time.h"

#define WS_PIN          GPIO_PIN_6
#define WS_PORT         GPIOA

#define WS_RESET_US     300u

/* Точная копия старой функции set_color_3: MSB first, G/R/B. */
static void ws_send_byte(uint8_t value)
{
    int i;
    int g;

    for (i = 0; i < 8; i++) {
        if ((value & 0x80u) != 0u) {
            for (g = 0; g < 14; g++) {
                gpio_bit_set(WS_PORT, WS_PIN);
            }
            for (g = 0; g < 5; g++) {
                gpio_bit_reset(WS_PORT, WS_PIN);
            }
        } else {
            for (g = 0; g < 7; g++) {
                gpio_bit_set(WS_PORT, WS_PIN);
            }
            for (g = 0; g < 13; g++) {
                gpio_bit_reset(WS_PORT, WS_PIN);
            }
        }
        value = (uint8_t)(value << 1);
    }
}

static uint8_t scale(uint8_t value, uint8_t brightness)
{
    return (uint8_t)(((uint16_t)value * (uint16_t)brightness + 127u) / 255u);
}

void led_strip_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    gpio_init(WS_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, WS_PIN);
    GPIO_BC(WS_PORT) = WS_PIN;
}

void led_strip_show(const uint8_t *grb, uint8_t count, uint8_t brightness)
{
    uint8_t i;

    if (count > LED_STRIP_MAX) {
        count = LED_STRIP_MAX;
    }

    __disable_irq();
    for (i = 0u; i < count; i++) {
        const uint8_t *p = &grb[i * 3u];
        ws_send_byte(scale(p[0], brightness)); /* G */
        ws_send_byte(scale(p[1], brightness)); /* R */
        ws_send_byte(scale(p[2], brightness)); /* B */
        gpio_bit_set(WS_PORT, WS_PIN);         /* как в старом set_color_3 */
    }
    gpio_bit_reset(WS_PORT, WS_PIN);
    __enable_irq();

    /* Latch/reset: линия низкая > 50 мкс. */
    delay_us(WS_RESET_US);
}