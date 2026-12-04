/*
 * WS2812B на PA6 (GPIO, bit-bang). Старая GD32-прошивка (_Soft.zip)
 * подтверждает: data — PA6, подсветка — PA7/TIMER13_CH0.
 *
 * Тайминги при 120 МГц (WS2812B: T0H 0.4±0.15, T1H 0.8±0.15 мкс,
 * период 1.25±0.6 мкс). DWT-задержка с точностью до нескольких тактов;
 * при другой частоте SYSCLK константы нужно пересчитать.
 */
#include "led_strip.h"

#include "gd32e10x.h"
#include "time.h"

#define WS_PIN          GPIO_PIN_6
#define WS_PORT         GPIOA

/* Длительности в тактах ядра 120 МГц. */
#define WS_T0H_CYCLES   42u
#define WS_T0L_CYCLES   108u
#define WS_T1H_CYCLES   84u
#define WS_T1L_CYCLES   66u

#define WS_RESET_US     80u

static inline void ws_wait(uint32_t cycles)
{
    uint32_t start = DWT->CYCCNT;

    while ((DWT->CYCCNT - start) < cycles) {
        /* точная задержка по цикловому счётчику */
    }
}

static inline void ws_send_byte(uint8_t value)
{
    uint8_t mask;

    for (mask = 0x80u; mask != 0u; mask >>= 1) {
        GPIO_BOP(WS_PORT) = WS_PIN;
        ws_wait((value & mask) ? WS_T1H_CYCLES : WS_T0H_CYCLES);
        GPIO_BC(WS_PORT) = WS_PIN;
        ws_wait((value & mask) ? WS_T1L_CYCLES : WS_T0L_CYCLES);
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
    }
    __enable_irq();

    /* Latch/reset: линия низкая > 50 мкс. */
    delay_us(WS_RESET_US);
}