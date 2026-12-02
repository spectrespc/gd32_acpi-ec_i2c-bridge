/*
 * USB <-> I2C bridge (CDC ACM, custom binary protocol) для GD32E103C8T6.
 *
 * Режимы:
 *   custom — CDC ACM, двоичный протокол (по умолчанию);
 *   tiny   — отдельная USB-личность i2c-tiny-usb (vendor control requests),
 *            совместимая с ядровым драйвером drivers/i2c/busses/i2c-tiny-usb.c;
 *   cp2112 — HID-личность 10C4:EA90 для драйвера drivers/hid/hid-cp2112.c.
 *
 * Режим tiny включается командой MODE (RAM-слот магии + reset) или
 * persistently через settings_t.default_mode.
 */
#include <stdint.h>

#include "gd32e10x.h"

#include "board_io.h"
#include "boot.h"
#include "cdc_acm_core.h"
#include "clock.h"
#include "i2c_engine.h"
#include "magic.h"
#include "protocol.h"
#include "settings.h"
#include "status_led.h"
#include "time.h"
#include "usb_cp2112.h"
#include "usb_tiny.h"
#include "usbfs-glue.h"
#include "virtual_i2c.h"

#define CDC_CHUNK        64u
#define CDC_TX_TIMEOUT   200u
#define RESET_DELAY_MS   30u

usb_core_driver usb_bridge_dev;

static settings_t g_settings;
static protocol_t g_proto;
static uint8_t g_rx_chunk[CDC_CHUNK];
static uint8_t g_tx_frame[512];

static uint32_t speed_from_code(uint8_t code)
{
    return (code == 1u) ? 400000u : 100000u;
}

static void usb_bringup(uint8_t mode)
{
    usb_rcu_config();

    if (mode == BRIDGE_MODE_TINY) {
        usbd_init(&usb_bridge_dev, USB_CORE_ENUM_FS, &tiny_desc, &tiny_class);
    } else if (mode == BRIDGE_MODE_CP2112) {
        usbd_init(&usb_bridge_dev, USB_CORE_ENUM_FS, &cp2112_desc, &cp2112_class);
    } else {
        usbd_init(&usb_bridge_dev, USB_CORE_ENUM_FS, &cdc_desc, &cdc_class);
    }
    usbfs_bind(&usb_bridge_dev);
    usb_intr_config();
}

static int cdc_tx_wait(usb_cdc_handler *cdc)
{
    uint32_t start = time_cycles();

    while (cdc->packet_sent == 0u) {
        if ((time_cycles() - start) > (CDC_TX_TIMEOUT * time_cycles_per_ms())) {
            return -1;
        }
    }
    return 0;
}

static void cdc_write(usb_cdc_handler *cdc, const uint8_t *buf, uint32_t len)
{
    int started = 0;

    while (len > 0u) {
        uint32_t chunk = (len > CDC_CHUNK) ? CDC_CHUNK : len;

        /* Первый пакет можно отправлять сразу: cdc_acm_data_receive()
         * обнуляет packet_sent, и ждать его бессмысленно. */
        if (started && (cdc_tx_wait(cdc) != 0)) {
            return;
        }
        for (uint32_t i = 0u; i < chunk; i++) {
            cdc->data[i] = buf[i];
        }
        cdc->receive_length = chunk;
        cdc_acm_data_send(&usb_bridge_dev);
        started = 1;

        buf += chunk;
        len -= chunk;
    }
    if (started) {
        (void)cdc_tx_wait(cdc);
    }
}

static void settings_commit(void)
{
    if (g_proto.hold_changed != 0u) {
        g_proto.hold_changed = 0u;
        g_settings.hold_in_dfu = g_proto.hold_dfu;
        (void)settings_save(&g_settings);
    }
}

static void handle_deferred(void)
{
    if (g_proto.reset_pending == 0u) {
        settings_commit();
        return;
    }

    delay_ms(RESET_DELAY_MS);

    if (g_proto.reboot_dfu != 0u) {
        magic_set(BOOT_MAGIC);
    } else {
        if (g_proto.mode_persist != 0u) {
            g_settings.default_mode = g_proto.new_mode;
            (void)settings_save(&g_settings);
        }
        magic_set_mode(g_proto.new_mode);
    }

    boot_reset();
}

static void cdc_loop(void)
{
    uint8_t armed = 0u;

    for (;;) {
        usb_cdc_handler *cdc =
            (usb_cdc_handler *)usb_bridge_dev.dev.class_data[CDC_COM_INTERFACE];

        if ((usb_bridge_dev.dev.cur_status != USBD_CONFIGURED) || (cdc == 0)) {
            armed = 0u;
            handle_deferred();
            continue;
        }

        if (armed == 0u) {
            cdc_acm_data_receive(&usb_bridge_dev);
            armed = 1u;
        }

        if (cdc->packet_receive != 0u) {
            uint32_t n = cdc->receive_length;
            uint32_t outlen;

            if (n > CDC_CHUNK) {
                n = CDC_CHUNK;
            }
            for (uint32_t i = 0u; i < n; i++) {
                g_rx_chunk[i] = cdc->data[i];
            }
            cdc->packet_receive = 0u;

            outlen = protocol_feed(&g_proto, g_rx_chunk, n,
                                   g_tx_frame, sizeof(g_tx_frame));
            if (outlen > 0u) {
                cdc_write(cdc, g_tx_frame, outlen);
            }
            cdc_acm_data_receive(&usb_bridge_dev);
            armed = 1u;
        }

        status_led_poll();
        board_io_poll();
        handle_deferred();
        virtual_i2c_poll();
    }
}

int main(void)
{
    uint32_t slot;
    uint8_t mode;
    uint8_t one_shot_mode = 0u;

    /* Прерывания ещё не включены: успеваем перевести VTOR на приложение. */
    SCB->VTOR = APP_BASE_ADDR;

    time_init();
    clock_init();
    clock_i2c_pins_init();
    status_led_init();
    status_led_set_period(STATUS_LED_SLOW_MS);
    board_io_init();
    virtual_i2c_init();

    slot = magic_get();
    if (slot == MODE_MAGIC) {
        mode = (uint8_t)magic_get_mode();
        if (mode > BRIDGE_MODE_CP2112) {
            mode = BRIDGE_MODE_CUSTOM;
        }
        one_shot_mode = 1u;
    } else {
        mode = BRIDGE_MODE_CUSTOM;
    }
    magic_clear();

    settings_load(&g_settings);
    if (one_shot_mode == 0u) {
        mode = g_settings.default_mode;
    }
    virtual_i2c_set_mode(mode);

    i2c_engine_init(speed_from_code(g_settings.speed_code));
    protocol_init(&g_proto, mode, i2c_engine_speed());

    usb_bringup(mode);

    if ((mode == BRIDGE_MODE_TINY) || (mode == BRIDGE_MODE_CP2112)) {
        for (;;) {
            /* Tiny обслуживается control-запросами, CP2112 — interrupt
             * endpoints; всё выполняется в USB ISR. */
            status_led_poll();
            board_io_poll();
            virtual_i2c_poll();
            __WFI();
        }
    }

    cdc_loop();
}