/*
 * Обвязка USBFS для GD32E10x: функции, которые ожидает библиотека
 * (usb_rcu_config/usb_intr_config/usb_timer_init/usb_udelay/usb_mdelay),
 * общий обработчик USBFS_IRQHandler и weak-заглушка vendor-запросов.
 */
#include "usbfs-glue.h"

#include "gd32e10x.h"
#include "time.h"
#include "clock.h"

#include "drv_usbd_int.h"
#include "usbd_enum.h"

static usb_core_driver *g_usb_dev;

void usbfs_bind(usb_core_driver *udev)
{
    g_usb_dev = udev;
}

void USBFS_IRQHandler(void)
{
    if (g_usb_dev != 0) {
        usbd_isr(g_usb_dev);
    }
}

void usbfs_stop(usb_core_driver *udev)
{
    if (udev != 0) {
        usb_dev_disconnect(udev);
    }
    NVIC_DisableIRQ(USBFS_IRQn);
    NVIC_ClearPendingIRQ(USBFS_IRQn);
    g_usb_dev = 0;
    clock_usb_deinit();
}

/* --- функции, требуемые GD32 USBFS driver --- */

void usb_rcu_config(void)
{
    rcu_periph_clock_enable(RCU_USBFS);
}

void usb_intr_config(void)
{
    NVIC_SetPriority(USBFS_IRQn, 1U);
    NVIC_EnableIRQ(USBFS_IRQn);
}

void usb_timer_init(void)
{
    /* Задержки реализованы через DWT/SysTick. */
}

void usb_udelay(const uint32_t usec)
{
    delay_us(usec);
}

void usb_mdelay(const uint32_t msec)
{
    delay_ms(msec);
}

void system_clk_config_stop(void)
{
    /* STOP-режим не используется. */
}

/* По умолчанию vendor-запросы не поддерживаются (STALL).
 * Мост переопределяет эту функцию для режима i2c-tiny-usb. */
__attribute__((weak)) usb_reqsta __wrap_usbd_vendor_request(usb_core_driver *udev,
                                                            usb_req *req)
{
    (void)udev;
    (void)req;
    return REQ_NOTSUPP;
}