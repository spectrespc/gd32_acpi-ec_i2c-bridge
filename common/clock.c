#include "clock.h"

#include "gd32e10x.h"

void clock_init(void)
{
    /* USBFS = CK_PLL / 2.5 = 48 МГц. */
    rcu_usb_clock_config(RCU_CKUSB_CKPLL_DIV2_5);

    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_AF);
    rcu_periph_clock_enable(RCU_USBFS);
    rcu_periph_clock_enable(RCU_I2C1);
    rcu_periph_clock_enable(RCU_TIMER2);

    /* USB FS: PA11 = DM, PA12 = DP, alternate function push-pull. */
    gpio_init(GPIOA, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ,
              GPIO_PIN_11 | GPIO_PIN_12);
}

void clock_i2c_pins_init(void)
{
    /* PB10 = I2C1_SCL, PB11 = I2C1_SDA. Нужны внешние подтяжки:
     * в режиме AF open-drain внутренние pull-up чипа недоступны. */
    gpio_init(GPIOB, GPIO_MODE_AF_OD, GPIO_OSPEED_50MHZ,
              GPIO_PIN_10 | GPIO_PIN_11);
}

void clock_usb_deinit(void)
{
    rcu_periph_reset_enable(RCU_USBFSRST);
    rcu_periph_reset_disable(RCU_USBFSRST);
    rcu_periph_clock_disable(RCU_USBFS);
}