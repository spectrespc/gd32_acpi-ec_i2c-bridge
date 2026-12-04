/*
 * Служебные GPIO/ADC платы:
 *   PB2  — импульс сброса LTE-модема (RESET, активный высокий);
 *   PC13 — включение/выключение питания LTE (активный высокий);
 *   PB1  — аналоговый вход NTC 10k (ADC0, канал 9).
 *
 * Полярности вынесены в макросы: при другой схеме инвертировать здесь.
 */
#include "board_io.h"

#include "gd32e10x.h"
#include "time.h"

#define LTE_RESET_PORT      GPIOB
#define LTE_RESET_PIN       GPIO_PIN_2
#define LTE_POWER_PORT      GPIOC
#define LTE_POWER_PIN       GPIO_PIN_13
#define AP5_PORT            GPIOB
#define AP5_PIN             GPIO_PIN_12

#define LTE_POWER_ACTIVE_HIGH 1

#define THERM_ADC           ADC0
#define THERM_CHANNEL       ADC_CHANNEL_9
#define THERM_SAMPLE_MS     250u

static uint8_t g_reset_active;
static uint32_t g_reset_start;
static uint16_t g_therm_raw;
static uint32_t g_therm_last;

static void lte_reset_write(int asserted)
{
    if (asserted) {
        gpio_bit_set(LTE_RESET_PORT, LTE_RESET_PIN);   /* RESET = 1 */
    } else {
        gpio_bit_reset(LTE_RESET_PORT, LTE_RESET_PIN); /* idle = 0 */
    }
}

static void lte_power_write(int on)
{
    /* Включение: PC13=1 (питание), затем отпустить reset PB2=0.
     * Выключение: сначала PB2=1 (reset), затем PC13=0. */
    if (on) {
#if LTE_POWER_ACTIVE_HIGH
        gpio_bit_set(LTE_POWER_PORT, LTE_POWER_PIN);
#else
        gpio_bit_reset(LTE_POWER_PORT, LTE_POWER_PIN);
#endif
        gpio_bit_reset(LTE_RESET_PORT, LTE_RESET_PIN);
    } else {
        gpio_bit_set(LTE_RESET_PORT, LTE_RESET_PIN);
#if LTE_POWER_ACTIVE_HIGH
        gpio_bit_reset(LTE_POWER_PORT, LTE_POWER_PIN);
#else
        gpio_bit_set(LTE_POWER_PORT, LTE_POWER_PIN);
#endif
    }
}

static uint16_t therm_read(void)
{
    uint32_t start;

    adc_software_trigger_enable(THERM_ADC, ADC_REGULAR_CHANNEL);
    start = time_cycles();
    while (!adc_flag_get(THERM_ADC, ADC_FLAG_EOC)) {
        if ((time_cycles() - start) > (10u * time_cycles_per_ms())) {
            return g_therm_raw;
        }
    }
    adc_flag_clear(THERM_ADC, ADC_FLAG_EOC);
    return (uint16_t)(adc_regular_data_read(THERM_ADC) & 0x0FFFu);
}

void board_io_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_ADC0);

    /* LTE reset: активный высокий; по умолчанию модем удерживается в сбросе. */
    gpio_init(LTE_RESET_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_2MHZ, LTE_RESET_PIN);
    lte_reset_write(1);

    /* LTE power: по умолчанию выключено. */
    gpio_init(LTE_POWER_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_2MHZ, LTE_POWER_PIN);
    lte_power_write(0);

    /* AP5 = PB12: питание 5 В адаптера (по старой прошивке). */
    gpio_init(AP5_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_2MHZ, AP5_PIN);
    gpio_bit_set(AP5_PORT, AP5_PIN);

    /* NTC: аналоговый вход. */
    gpio_init(GPIOB, GPIO_MODE_AIN, GPIO_OSPEED_2MHZ, GPIO_PIN_1);

    rcu_adc_clock_config(RCU_CKADC_CKAPB2_DIV12);
    adc_enable(THERM_ADC);
    delay_us(2);
    adc_calibration_enable(THERM_ADC);
    adc_channel_length_config(THERM_ADC, ADC_REGULAR_CHANNEL, 1u);
    adc_regular_channel_config(THERM_ADC, 0u, THERM_CHANNEL,
                               ADC_SAMPLETIME_55POINT5);
    adc_external_trigger_source_config(THERM_ADC, ADC_REGULAR_CHANNEL,
                                       ADC0_1_EXTTRIG_REGULAR_NONE);
    adc_external_trigger_config(THERM_ADC, ADC_REGULAR_CHANNEL, ENABLE);

    g_reset_active = 0u;
    g_therm_last = millis();
    g_therm_raw = therm_read();
}

void board_io_poll(void)
{
    if ((g_reset_active != 0u) &&
        ((millis() - g_reset_start) >= BOARD_LTE_RESET_MS)) {
        /* После импульса отпускаем reset только если питание включено. */
        if (board_io_lte_power_raw() != 0) {
            lte_reset_write(0);
        } else {
            lte_reset_write(1);
        }
        g_reset_active = 0u;
    }

    if ((millis() - g_therm_last) >= THERM_SAMPLE_MS) {
        g_therm_last = millis();
        g_therm_raw = therm_read();
    }
}

void board_io_lte_reset(void)
{
    lte_reset_write(1);
    g_reset_active = 1u;
    g_reset_start = millis();
}

void board_io_lte_power(int on)
{
    lte_power_write(on);
}

void board_io_ap5(int on)
{
    if (on) {
        gpio_bit_set(AP5_PORT, AP5_PIN);
    } else {
        gpio_bit_reset(AP5_PORT, AP5_PIN);
    }
}

int board_io_ap5_get(void)
{
    return (GPIO_OCTL(AP5_PORT) & AP5_PIN) ? 1 : 0;
}

int board_io_lte_power_get(void)
{
    int pwr = board_io_lte_power_raw();
    int rst = board_io_lte_reset_raw();

#if LTE_POWER_ACTIVE_HIGH
    return ((pwr != 0) && (rst == 0)) ? 1 : 0;
#else
    return ((pwr == 0) && (rst == 0)) ? 1 : 0;
#endif
}

int board_io_lte_power_raw(void)
{
    return (GPIO_OCTL(LTE_POWER_PORT) & LTE_POWER_PIN) ? 1 : 0;
}

int board_io_lte_reset_raw(void)
{
    return (GPIO_OCTL(LTE_RESET_PORT) & LTE_RESET_PIN) ? 1 : 0;
}

void board_io_lte_power_raw_set(int level)
{
    gpio_bit_write(LTE_POWER_PORT, LTE_POWER_PIN, level ? SET : RESET);
}

void board_io_lte_reset_raw_set(int level)
{
    gpio_bit_write(LTE_RESET_PORT, LTE_RESET_PIN, level ? SET : RESET);
    g_reset_active = 0u;
}

uint16_t board_io_therm_raw(void)
{
    return g_therm_raw;
}