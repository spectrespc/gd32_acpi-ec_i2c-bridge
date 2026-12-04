/*
 * PWM-подсветка: PA7 / TIMER13_CH0 (старая GD32-прошивка _Soft.zip).
 * TIMER13: prescaler 100 (120 МГц / 100 = 1.2 МГц), period 4750 →
 * ~252 Гц; скважность 0..255, активный высокий.
 */
#include "backlight.h"

#include "gd32e10x.h"

#define BL_TIMER        TIMER13
#define BL_CHANNEL      TIMER_CH_0
#define BL_PERIOD       4750u
#define BL_PRESCALER    100u

void backlight_init(void)
{
    timer_parameter_struct tp;
    timer_oc_parameter_struct oc;

    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_TIMER13);

    gpio_init(GPIOA, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_7);

    timer_struct_para_init(&tp);
    tp.prescaler        = BL_PRESCALER;
    tp.alignedmode      = TIMER_COUNTER_EDGE;
    tp.counterdirection = TIMER_COUNTER_UP;
    tp.period           = BL_PERIOD;
    tp.clockdivision    = TIMER_CKDIV_DIV2;
    tp.repetitioncounter = 1u;
    timer_init(BL_TIMER, &tp);

    timer_channel_output_struct_para_init(&oc);
    oc.outputstate  = TIMER_CCX_ENABLE;
    oc.outputnstate = TIMER_CCXN_DISABLE;
    oc.ocpolarity   = TIMER_OC_POLARITY_HIGH;
    oc.ocnpolarity  = TIMER_OCN_POLARITY_HIGH;
    oc.ocidlestate  = TIMER_OC_IDLE_STATE_LOW;
    oc.ocnidlestate = TIMER_OCN_IDLE_STATE_LOW;
    timer_channel_output_config(BL_TIMER, BL_CHANNEL, &oc);

    timer_channel_output_mode_config(BL_TIMER, BL_CHANNEL, TIMER_OC_MODE_PWM0);
    timer_channel_output_shadow_config(BL_TIMER, BL_CHANNEL, TIMER_OC_SHADOW_DISABLE);
    timer_auto_reload_shadow_enable(BL_TIMER);

    timer_primary_output_config(BL_TIMER, ENABLE);
    timer_channel_output_pulse_value_config(BL_TIMER, BL_CHANNEL, 0u);
    timer_enable(BL_TIMER);
}

void backlight_set(uint8_t duty)
{
    uint32_t compare = ((uint32_t)duty * BL_PERIOD) / 255u;

    if (duty == 255u) {
        compare = BL_PERIOD;
    }
    timer_channel_output_pulse_value_config(BL_TIMER, BL_CHANNEL, compare);
}