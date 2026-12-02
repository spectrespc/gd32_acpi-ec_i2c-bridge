#include "time.h"

#include "gd32e10x.h"

static volatile uint32_t g_ms;

void SysTick_Handler(void)
{
    g_ms++;
}

void time_init(void)
{
    /* DWT cycle counter для таймаутов, не зависящих от прерываний. */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    SystemCoreClockUpdate();
    (void)SysTick_Config(SystemCoreClock / 1000U);
    NVIC_SetPriority(SysTick_IRQn, 3U);
}

uint32_t millis(void)
{
    return g_ms;
}

uint32_t time_cycles(void)
{
    return DWT->CYCCNT;
}

uint32_t time_cycles_per_ms(void)
{
    return SystemCoreClock / 1000U;
}

void delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000U);

    while ((DWT->CYCCNT - start) < ticks) {
        /* busy wait */
    }
}

void delay_ms(uint32_t ms)
{
    uint32_t start = millis();

    while ((millis() - start) < ms) {
        /* SysTick продолжает тикать */
    }
}