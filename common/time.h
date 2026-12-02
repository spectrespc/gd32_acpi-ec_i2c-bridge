#ifndef COMMON_TIME_H
#define COMMON_TIME_H

#include <stdint.h>

/* SysTick 1 кГц + DWT для микросекундных задержек и таймаутов. */
void time_init(void);
uint32_t millis(void);
void delay_ms(uint32_t ms);
void delay_us(uint32_t us);

/* Монотонный счётчик циклов DWT (обёртка ~35.8 с на 120 МГц). */
uint32_t time_cycles(void);
uint32_t time_cycles_per_ms(void);

/* Таймаут по DWT: возвращает 1, если время вышло. */
static inline int time_expired(uint32_t start, uint32_t timeout_ms)
{
    uint32_t elapsed = time_cycles() - start;
    return elapsed > (timeout_ms * time_cycles_per_ms());
}

#endif /* COMMON_TIME_H */