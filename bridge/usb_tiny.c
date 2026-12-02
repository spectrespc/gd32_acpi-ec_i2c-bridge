/*
 * i2c-tiny-usb compat: vendor control requests ядрового драйвера
 * drivers/i2c/busses/i2c-tiny-usb.c (проверено по torvalds/linux master).
 *
 * ВАЖНО: план предполагал CDC + ASCII 'w'/'r'; фактический драйвер ядра
 * работает через control-запросы (bRequest 0..7, wValue = flags, wIndex = addr)
 * и VID/PID 0x0403:0xC631. Здесь реализован именно он.
 *
 * Протокол:
 *   0 CMD_ECHO       IN 2 байта (wValue lo/hi)
 *   1 CMD_GET_FUNC   IN 4 байта LE (I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL)
 *   2 CMD_SET_DELAY  OUT 0 байт, wValue = задержка, мкс (игнорируется)
 *   3 CMD_GET_STATUS IN 1 байт: 0 idle, 1 ACK, 2 NAK
 *   4..7 CMD_I2C_IO  биты 0/1 = BEGIN/END; IN = чтение, OUT = запись
 */
#include "usb_tiny.h"

#include <string.h>

#include "i2c_engine.h"
#include "usb_cdc.h"
#include "virtual_i2c.h"
#include "usbd_enum.h"
#include "version.h"

#define TINY_VID            0x0403u
#define TINY_PID            0xC631u

#define CMD_ECHO            0u
#define CMD_GET_FUNC        1u
#define CMD_SET_DELAY       2u
#define CMD_GET_STATUS      3u
#define CMD_I2C_IO          4u

#define I2C_TINY_BEGIN      0x01u
#define I2C_TINY_END        0x02u

#define STATUS_IDLE         0u
#define STATUS_ADDRESS_ACK  1u
#define STATUS_ADDRESS_NAK  2u

#define I2C_FUNC_I2C                0x00000001u
#define I2C_FUNC_SMBUS_QUICK        0x00010000u
#define I2C_FUNC_SMBUS_READ_BYTE    0x00020000u
#define I2C_FUNC_SMBUS_WRITE_BYTE   0x00040000u
#define I2C_FUNC_SMBUS_READ_BYTE_DATA  0x00080000u
#define I2C_FUNC_SMBUS_WRITE_BYTE_DATA 0x00100000u
#define I2C_FUNC_SMBUS_READ_WORD_DATA  0x00200000u
#define I2C_FUNC_SMBUS_WRITE_WORD_DATA 0x00400000u
#define I2C_FUNC_SMBUS_PROC_CALL       0x00800000u
#define I2C_FUNC_SMBUS_WRITE_BLOCK_DATA 0x02000000u
#define I2C_FUNC_SMBUS_READ_I2C_BLOCK   0x04000000u
#define I2C_FUNC_SMBUS_WRITE_I2C_BLOCK  0x08000000u
#define I2C_FUNC_SMBUS_WRITE_BLOCK_DATA_PEC 0x80000000u

#define I2C_FUNC_SMBUS_EMUL (I2C_FUNC_SMBUS_QUICK | \
                             I2C_FUNC_SMBUS_READ_BYTE | \
                             I2C_FUNC_SMBUS_WRITE_BYTE | \
                             I2C_FUNC_SMBUS_READ_BYTE_DATA | \
                             I2C_FUNC_SMBUS_WRITE_BYTE_DATA | \
                             I2C_FUNC_SMBUS_READ_WORD_DATA | \
                             I2C_FUNC_SMBUS_WRITE_WORD_DATA | \
                             I2C_FUNC_SMBUS_PROC_CALL | \
                             I2C_FUNC_SMBUS_WRITE_BLOCK_DATA | \
                             I2C_FUNC_SMBUS_WRITE_BLOCK_DATA_PEC | \
                             I2C_FUNC_SMBUS_READ_I2C_BLOCK | \
                             I2C_FUNC_SMBUS_WRITE_I2C_BLOCK)

#define TINY_BUF_SIZE       256u

static volatile uint8_t g_tiny_active;
static volatile uint8_t g_status = STATUS_IDLE;
static uint8_t g_buf[TINY_BUF_SIZE];
static uint8_t g_pending_stop;
static uint8_t g_pending_addr;
static uint16_t g_pending_len;

#pragma pack(1)
typedef struct {
    usb_desc_config config;
    usb_desc_itf itf;
} tiny_config_desc_t;
#pragma pack()

/* --- дескрипторы --- */

static const usb_desc_dev tiny_dev_desc = {
    .header = {
        .bLength         = USB_DEV_DESC_LEN,
        .bDescriptorType = USB_DESCTYPE_DEV,
    },
    .bcdUSB              = 0x0200u,
    .bDeviceClass        = 0xFFu,
    .bDeviceSubClass     = 0x00u,
    .bDeviceProtocol     = 0x00u,
    .bMaxPacketSize0     = USB_FS_EP0_MAX_LEN,
    .idVendor            = TINY_VID,
    .idProduct           = TINY_PID,
    .bcdDevice           = ((uint16_t)((FW_VERSION_MAJOR) << 8) |
                            (uint16_t)((FW_VERSION_MINOR) << 4) |
                            (uint16_t)(FW_VERSION_PATCH)),
    .iManufacturer       = STR_IDX_MFC,
    .iProduct            = STR_IDX_PRODUCT,
    .iSerialNumber       = STR_IDX_SERIAL,
    .bNumberConfigurations = USBD_CFG_MAX_NUM,
};

static const tiny_config_desc_t tiny_config_desc = {
    .config = {
        .header = {
            .bLength         = sizeof(usb_desc_config),
            .bDescriptorType = USB_DESCTYPE_CONFIG,
        },
        .wTotalLength        = sizeof(tiny_config_desc_t),
        .bNumInterfaces      = 1u,
        .bConfigurationValue = 1u,
        .iConfiguration      = 0u,
        .bmAttributes        = 0x80u,
        .bMaxPower           = 0x32u,
    },
    .itf = {
        .header = {
            .bLength         = sizeof(usb_desc_itf),
            .bDescriptorType = USB_DESCTYPE_ITF,
        },
        .bInterfaceNumber    = 0u,
        .bAlternateSetting   = 0u,
        .bNumEndpoints       = 0u,
        .bInterfaceClass     = 0xFFu,
        .bInterfaceSubClass  = 0x00u,
        .bInterfaceProtocol  = 0x00u,
        .iInterface          = 0u,
    },
};

static const usb_desc_LANGID tiny_langid = {
    .header = { .bLength = sizeof(usb_desc_LANGID), .bDescriptorType = USB_DESCTYPE_STR },
    .wLANGID = ENG_LANGID,
};

static const usb_desc_str tiny_manufacturer = {
    .header = { .bLength = USB_STRING_LEN(10), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'G','i','g','a','D','e','v','i','c','e'},
};

static const usb_desc_str tiny_product = {
    .header = { .bLength = USB_STRING_LEN(17), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'G','D','3','2','E','1','0','3',' ','I','2','C','-','T','I','N','Y'},
};

static usb_desc_str tiny_serial = {
    .header = { .bLength = USB_STRING_LEN(12), .bDescriptorType = USB_DESCTYPE_STR },
};

static const usb_desc_str tiny_config_str = {
    .header = { .bLength = USB_STRING_LEN(3), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'I','2','C'},
};

static const usb_desc_str tiny_itf_str = {
    .header = { .bLength = USB_STRING_LEN(8), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'I','2','C','-','T','I','N','Y'},
};

/* Индексы 0..5: SDK допускает запрос любого индекса < STR_IDX_MAX. */
static void *const tiny_strings[] = {
    [STR_IDX_LANGID]  = (uint8_t *)&tiny_langid,
    [STR_IDX_MFC]     = (uint8_t *)&tiny_manufacturer,
    [STR_IDX_PRODUCT] = (uint8_t *)&tiny_product,
    [STR_IDX_SERIAL]  = (uint8_t *)&tiny_serial,
    [STR_IDX_CONFIG]  = (uint8_t *)&tiny_config_str,
    [STR_IDX_ITF]     = (uint8_t *)&tiny_itf_str,
};

usb_desc tiny_desc = {
    .dev_desc    = (uint8_t *)&tiny_dev_desc,
    .config_desc = (uint8_t *)&tiny_config_desc,
    .strings     = tiny_strings,
};

/* --- class callbacks --- */

static uint8_t tiny_init(usb_dev *udev, uint8_t config_index)
{
    (void)udev;
    (void)config_index;
    g_status = STATUS_IDLE;
    g_tiny_active = 1u;
    return USBD_OK;
}

static uint8_t tiny_deinit(usb_dev *udev, uint8_t config_index)
{
    (void)udev;
    (void)config_index;
    g_tiny_active = 0u;
    return USBD_OK;
}

static uint8_t tiny_ctlx_in(usb_dev *udev)
{
    (void)udev;
    return USBD_OK;
}

static uint8_t tiny_ctlx_out(usb_dev *udev)
{
    (void)udev;
    i2c_result_t r;

    if (virt_i2c_claimed(g_pending_addr)) {
        r = virt_i2c_write(g_pending_addr, g_buf, g_pending_len);
    } else {
        r = i2c_segment_write(g_pending_addr, g_buf, g_pending_len,
                              g_pending_stop ? 1 : 0);
    }
    (void)r;
    g_status = (r == I2C_RES_OK) ? STATUS_ADDRESS_ACK : STATUS_ADDRESS_NAK;
    return USBD_OK;
}

usb_class_core tiny_class = {
    .command   = NO_CMD,
    .alter_set = 0u,
    .init      = tiny_init,
    .deinit    = tiny_deinit,
    .ctlx_in   = tiny_ctlx_in,
    .ctlx_out  = tiny_ctlx_out,
};

/* --- vendor requests --- */

static uint8_t tiny_do_op(usb_core_driver *udev, usb_req *req)
{
    uint8_t addr = (uint8_t)req->wIndex;
    uint16_t len = req->wLength;
    int stop = ((req->bRequest & I2C_TINY_END) != 0u);
    int read = ((req->bmRequestType & 0x80u) != 0u);
    usb_transc *transc;
    i2c_result_t r;

    if ((addr >= 0x80u) || (len > (uint16_t)(TINY_BUF_SIZE - 1u))) {
        return 0u;
    }

    if (read) {
        if (virt_i2c_claimed(addr)) {
            r = virt_i2c_read(addr, g_buf, len);
        } else {
            r = i2c_segment_read(addr, g_buf, len, stop);
        }
        g_status = (r == I2C_RES_OK) ? STATUS_ADDRESS_ACK : STATUS_ADDRESS_NAK;

        transc = &udev->dev.transc_in[0];
        transc->xfer_buf = g_buf;
        transc->remain_len = len;
    } else if (len == 0u) {
        if (virt_i2c_claimed(addr)) {
            r = virt_i2c_write(addr, 0, 0u);
        } else {
            r = i2c_segment_write(addr, g_buf, 0u, stop);
        }
        g_status = (r == I2C_RES_OK) ? STATUS_ADDRESS_ACK : STATUS_ADDRESS_NAK;
    } else {
        /* Данные придут в ctlx_out. */
        g_pending_addr = addr;
        g_pending_len = len;
        g_pending_stop = (uint8_t)stop;
        transc = &udev->dev.transc_out[0];
        transc->xfer_buf = g_buf;
        transc->remain_len = len;
    }
    return 1u;
}

usb_reqsta __wrap_usbd_vendor_request(usb_core_driver *udev, usb_req *req)
{
    static uint8_t func_buf[4];
    static uint8_t status_buf[1];
    static uint8_t echo_buf[2];
    usb_transc *transc;
    uint32_t func;
    uint8_t base;

    if (g_tiny_active == 0u) {
        return REQ_NOTSUPP;
    }

    /* Маску BEGIN/END (младшие 2 бита) применяем только к CMD_I2C_IO;
     * команды 0..3 (ECHO/GET_FUNC/SET_DELAY/GET_STATUS) идут как есть. */
    base = (req->bRequest >= CMD_I2C_IO)
         ? (uint8_t)(req->bRequest & (uint8_t)~3u)
         : req->bRequest;

    switch (base) {
    case CMD_ECHO:
        echo_buf[0] = (uint8_t)(req->wValue & 0xFFu);
        echo_buf[1] = (uint8_t)(req->wValue >> 8);
        transc = &udev->dev.transc_in[0];
        transc->xfer_buf = echo_buf;
        transc->remain_len = (req->wLength < 2u) ? req->wLength : 2u;
        return REQ_SUPP;

    case CMD_GET_FUNC:
        func = I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
        func_buf[0] = (uint8_t)func;
        func_buf[1] = (uint8_t)(func >> 8);
        func_buf[2] = (uint8_t)(func >> 16);
        func_buf[3] = (uint8_t)(func >> 24);
        transc = &udev->dev.transc_in[0];
        transc->xfer_buf = func_buf;
        transc->remain_len = (req->wLength < 4u) ? req->wLength : 4u;
        return REQ_SUPP;

    case CMD_SET_DELAY:
        /* Скорость фиксирована 100 кГц; параметр принимаем и игнорируем. */
        return REQ_SUPP;

    case CMD_GET_STATUS:
        status_buf[0] = g_status;
        transc = &udev->dev.transc_in[0];
        transc->xfer_buf = status_buf;
        transc->remain_len = (req->wLength < 1u) ? req->wLength : 1u;
        return REQ_SUPP;

    case CMD_I2C_IO:
        return tiny_do_op(udev, req) ? REQ_SUPP : REQ_NOTSUPP;

    default:
        return REQ_NOTSUPP;
    }
}