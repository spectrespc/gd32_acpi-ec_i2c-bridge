#ifndef COMMON_BOOT_H
#define COMMON_BOOT_H

/* Переход в приложение: отключить прерывания/USB, выставить MSP, прыгнуть. */
void boot_jump_to_app(void) __attribute__((noreturn));

/* Программный сброс с ожиданием доставки USB-ответа (если нужно). */
void boot_reset(void) __attribute__((noreturn));

#endif /* COMMON_BOOT_H */