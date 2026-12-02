/*
 * USB DFU bootloader для GD32E103C8T6.
 *
 * Правила входа в DFU:
 *   - в слоте магии лежит BOOT_MAGIC (приложение попросило reboot-dfu);
 *   - таблица векторов приложения невалидна;
 *   - в settings_t установлен hold_in_dfu.
 * Иначе после включения USB даётся окно 3 с: если хост прислал хотя бы один
 * DFU-запрос (dfu-util -l / -D), остаёмся в DFU, иначе прыгаем в приложение.
 */
#include <stdint.h>

#include "gd32e10x.h"

#include "boot.h"
#include "clock.h"
#include "magic.h"
#include "settings.h"
#include "status_led.h"
#include "time.h"
#include "usbfs-glue.h"

#include "dfu_core.h"
#include "drv_usb_core.h"

#define DFU_WINDOW_MS   3000u
#define DFU_RESET_MS    1500u /* dfu-util ждёт 1000 мс перед повторным GETSTATUS */

usb_core_driver usb_dfu_dev;

static settings_t g_settings;
static volatile uint8_t g_dfu_request_seen;
static volatile uint8_t g_manifest_done;
static volatile uint8_t g_detach_requested;

void dfu_on_request(void)
{
    g_dfu_request_seen = 1u;
}

void dfu_on_manifest_complete(void)
{
    g_manifest_done = 1u;
}

void dfu_on_detach(void)
{
    g_detach_requested = 1u;
}

static void usb_dfu_init(void)
{
    usb_rcu_config();
    usbd_init(&usb_dfu_dev, USB_CORE_ENUM_FS, &dfu_desc, &dfu_class);
    usbfs_bind(&usb_dfu_dev);
    usb_intr_config();
}

static void leave_to_application(void)
{
    usbfs_stop(&usb_dfu_dev);
    boot_jump_to_app();
}

int main(void)
{
    uint32_t slot;
    uint32_t deadline;
    int stay;

    time_init();
    clock_init();
    status_led_init();
    status_led_set_period(STATUS_LED_FAST_MS);

    settings_load(&g_settings);
    slot = magic_get();
    if (slot == BOOT_MAGIC) {
        /* Слот MODE_MAGIC не трогаем: его читает приложение после jump. */
        magic_clear();
    }

    stay = (slot == BOOT_MAGIC) || (!app_is_valid()) || (g_settings.hold_in_dfu != 0u);

    usb_dfu_init();

    /* Переключение режима (MODE_MAGIC) не требует окна 3 с. */
    if (!stay && (slot != MODE_MAGIC)) {
        deadline = millis() + DFU_WINDOW_MS;
        while ((int32_t)(deadline - millis()) > 0) {
            status_led_poll();
            if (g_dfu_request_seen != 0u) {
                stay = 1;
                break;
            }
        }
    }

    if (!stay) {
        leave_to_application();
    }

    for (;;) {
        status_led_poll();

        if (g_detach_requested != 0u) {
            g_detach_requested = 0u;
            if (app_is_valid() && (g_settings.hold_in_dfu == 0u)) {
                leave_to_application();
            }
        }

        if (g_manifest_done != 0u) {
            g_manifest_done = 0u;

            /* Дать хосту дочитать GETSTATUS и завершить dfu-util. */
            delay_ms(DFU_RESET_MS);

            /* После успешной прошивки снимаем hold_in_dfu, чтобы устройство
             * не оказалось запертым в загрузчике. */
            if (g_settings.hold_in_dfu != 0u) {
                g_settings.hold_in_dfu = 0u;
                (void)settings_save(&g_settings);
            }

            magic_clear();
            usbfs_stop(&usb_dfu_dev);
            boot_reset();
        }
    }
}