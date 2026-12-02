#include "boot.h"

#include "gd32e10x.h"
#include "magic.h"

static void nvic_all_clear(void)
{
    uint32_t i;

    for (i = 0U; i < 8U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }
}

void boot_reset(void)
{
    __disable_irq();
    NVIC_SystemReset();
    for (;;) {
    }
}

void boot_jump_to_app(void)
{
    uint32_t sp = *(const volatile uint32_t *)APP_BASE_ADDR;
    uint32_t rv = *(const volatile uint32_t *)(APP_BASE_ADDR + 4u);
    void (*entry)(void) = (void (*)(void))rv;

    __disable_irq();

    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL = 0U;

    nvic_all_clear();

    SCB->VTOR = APP_BASE_ADDR;

    __set_MSP(sp);
    __enable_irq();
    entry();

    for (;;) {
    }
}