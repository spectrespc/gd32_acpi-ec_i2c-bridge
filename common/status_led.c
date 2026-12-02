/*
 * Индикатор работы на PA9.
 * Bootloader: быстрое мигание (100 мс), приложение: медленное (500 мс).
 * Активный высокий уровень; для активного низкого инвертировать set/reset.
 */
#include "status_led.h"

#include "gd32e10x.h"
#include "time.h"

#define LED_PORT  GPIOA
#define LED_PIN   GPIO_PIN_9

static uint16_t g_period = STATUS_LED_SLOW_MS;
static uint32_t g_last;
static uint8_t g_on;

void status_led_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    gpio_init(LED_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_2MHZ, LED_PIN);
    gpio_bit_reset(LED_PORT, LED_PIN);
    g_last = millis();
    g_on = 0u;
}

void status_led_set_period(uint16_t period_ms)
{
    if (period_ms == 0u) {
        period_ms = STATUS_LED_SLOW_MS;
    }
    g_period = period_ms;
    g_last = millis();
}

void status_led_poll(void)
{
    if ((millis() - g_last) < g_period) {
        return;
    }
    g_last = millis();
    g_on = (uint8_t)(g_on ^ 1u);
    if (g_on != 0u) {
        gpio_bit_set(LED_PORT, LED_PIN);
    } else {
        gpio_bit_reset(LED_PORT, LED_PIN);
    }
}