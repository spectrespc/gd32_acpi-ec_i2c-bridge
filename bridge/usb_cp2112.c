/*
 * Эмуляция Silicon Labs CP2112 (USB HID → SMBus/I2C) для драйвера
 * drivers/hid/hid-cp2112.c (Linux).
 *
 * Проверено по исходникам драйвера (linux master):
 *   - VID:PID 10C4:EA90, HID-класс, interrupt IN 0x81 / OUT 0x01, 64 байта;
 *   - данные: output reports 0x10/0x11/0x12/0x14/0x15/0x17,
 *     input reports 0x13 (read response) и 0x16 (transfer status);
 *   - настройки: feature reports 0x02..0x06, 0x20..0x24;
 *   - чтение данных выполняется по 0x12 (force send) блоками до 61 байта.
 *
 * Реализованы SMBus/I2C-транзакции и минимальные GPIO/config-заглушки,
 * достаточные для probe и работы /dev/i2c-N. GPIO, строки и OTP-поля —
 * заглушки (реальные пины не эмулируются).
 */
#include "usb_cp2112.h"

#include <string.h>

#include "i2c_engine.h"
#include "usb_hid.h"
#include "usbd_enum.h"
#include "virtual_i2c.h"
#include "version.h"

#define CP2112_VID              0x10C4U
#define CP2112_PID              0xEA90U
#define CP2112_IN_EP            0x81U
#define CP2112_OUT_EP           0x01U
#define CP2112_PACKET           64U
#define NO_CMD                  0xFFU
#define CP2112_READ_MAX         256U
#define CP2112_MAX_CHUNK        61U

enum {
    REPORT_GPIO_CONFIG      = 0x02,
    REPORT_GPIO_GET         = 0x03,
    REPORT_GPIO_SET         = 0x04,
    REPORT_VERSION          = 0x05,
    REPORT_SMBUS_CONFIG     = 0x06,
    REPORT_DATA_READ_REQ    = 0x10,
    REPORT_DATA_WRITE_READ  = 0x11,
    REPORT_DATA_FORCE_SEND  = 0x12,
    REPORT_DATA_READ_RESP   = 0x13,
    REPORT_DATA_WRITE_REQ   = 0x14,
    REPORT_XFER_STATUS_REQ  = 0x15,
    REPORT_XFER_STATUS_RESP = 0x16,
    REPORT_CANCEL           = 0x17,
    REPORT_LOCK_BYTE        = 0x20,
    REPORT_USB_CONFIG       = 0x21,
    REPORT_MFC_STRING       = 0x22,
    REPORT_PRODUCT_STRING   = 0x23,
    REPORT_SERIAL_STRING    = 0x24
};

enum {
    STATUS0_IDLE     = 0x00,
    STATUS0_BUSY     = 0x01,
    STATUS0_COMPLETE = 0x02,
    STATUS0_ERROR    = 0x03
};

enum {
    STATUS1_TIMEOUT_NACK = 0x00,
    STATUS1_TIMEOUT_BUS  = 0x01,
    STATUS1_ARB_LOST     = 0x02,
    STATUS1_SUCCESS      = 0x05
};

/* Report descriptor: feature 1..6, 0x20..0x24; output 0x10..0x17;
 * input 0x13/0x16. Payload 63 байта = 64 с report ID. */
static const uint8_t cp2112_report_desc[] = {
    0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x01, 0x95, 0x01, 0x75,
    0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0xB1, 0x02, 0x85, 0x02,
    0x95, 0x05, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0xB1,
    0x02, 0x85, 0x03, 0x95, 0x02, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00,
    0x09, 0x01, 0xB1, 0x02, 0x85, 0x04, 0x95, 0x03, 0x75, 0x08, 0x26, 0xFF,
    0x00, 0x15, 0x00, 0x09, 0x01, 0xB1, 0x02, 0x85, 0x05, 0x95, 0x03, 0x75,
    0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0xB1, 0x02, 0x85, 0x06,
    0x95, 0x0E, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0xB1,
    0x02, 0x85, 0x20, 0x95, 0x02, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00,
    0x09, 0x01, 0xB1, 0x02, 0x85, 0x21, 0x95, 0x0A, 0x75, 0x08, 0x26, 0xFF,
    0x00, 0x15, 0x00, 0x09, 0x01, 0xB1, 0x02, 0x85, 0x22, 0x95, 0x3E, 0x75,
    0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0xB1, 0x02, 0x85, 0x23,
    0x95, 0x3E, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0xB1,
    0x02, 0x85, 0x24, 0x95, 0x3E, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00,
    0x09, 0x01, 0xB1, 0x02, 0x85, 0x10, 0x95, 0x3F, 0x75, 0x08, 0x26, 0xFF,
    0x00, 0x15, 0x00, 0x09, 0x01, 0x91, 0x02, 0x85, 0x11, 0x95, 0x3F, 0x75,
    0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0x91, 0x02, 0x85, 0x12,
    0x95, 0x3F, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0x91,
    0x02, 0x85, 0x14, 0x95, 0x3F, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00,
    0x09, 0x01, 0x91, 0x02, 0x85, 0x15, 0x95, 0x3F, 0x75, 0x08, 0x26, 0xFF,
    0x00, 0x15, 0x00, 0x09, 0x01, 0x91, 0x02, 0x85, 0x17, 0x95, 0x3F, 0x75,
    0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0x91, 0x02, 0x85, 0x13,
    0x95, 0x3F, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00, 0x09, 0x01, 0x81,
    0x02, 0x85, 0x16, 0x95, 0x3F, 0x75, 0x08, 0x26, 0xFF, 0x00, 0x15, 0x00,
    0x09, 0x01, 0x81, 0x02, 0xC0,
};

static const usb_desc_dev cp2112_dev_desc = {
    .header = {
        .bLength         = USB_DEV_DESC_LEN,
        .bDescriptorType = USB_DESCTYPE_DEV,
    },
    .bcdUSB              = 0x0200U,
    .bDeviceClass        = 0x00U,
    .bDeviceSubClass     = 0x00U,
    .bDeviceProtocol     = 0x00U,
    .bMaxPacketSize0     = USB_FS_EP0_MAX_LEN,
    .idVendor            = CP2112_VID,
    .idProduct           = CP2112_PID,
    .bcdDevice           = 0x0002U,
    .iManufacturer       = STR_IDX_MFC,
    .iProduct            = STR_IDX_PRODUCT,
    .iSerialNumber       = STR_IDX_SERIAL,
    .bNumberConfigurations = USBD_CFG_MAX_NUM,
};

static const usb_hid_desc_config_set cp2112_config_desc = {
    .config = {
        .header = {
            .bLength         = sizeof(usb_desc_config),
            .bDescriptorType = USB_DESCTYPE_CONFIG,
        },
        .wTotalLength        = sizeof(usb_hid_desc_config_set),
        .bNumInterfaces      = 1U,
        .bConfigurationValue = 1U,
        .iConfiguration      = 0U,
        .bmAttributes        = 0x80U,
        .bMaxPower           = 0x32U,
    },
    .hid_itf = {
        .header = {
            .bLength         = sizeof(usb_desc_itf),
            .bDescriptorType = USB_DESCTYPE_ITF,
        },
        .bInterfaceNumber    = 0U,
        .bAlternateSetting   = 0U,
        .bNumEndpoints       = 2U,
        .bInterfaceClass     = USB_HID_CLASS,
        .bInterfaceSubClass  = 0U,
        .bInterfaceProtocol  = 0U,
        .iInterface          = 0U,
    },
    .hid_vendor = {
        .header = {
            .bLength         = sizeof(usb_desc_hid),
            .bDescriptorType = USB_DESCTYPE_HID,
        },
        .bcdHID              = 0x0111U,
        .bCountryCode        = 0U,
        .bNumDescriptors     = 1U,
        .bDescriptorType     = USB_DESCTYPE_REPORT,
        .wDescriptorLength   = sizeof(cp2112_report_desc),
    },
    .hid_epin = {
        .header = {
            .bLength         = sizeof(usb_desc_ep),
            .bDescriptorType = USB_DESCTYPE_EP,
        },
        .bEndpointAddress    = CP2112_IN_EP,
        .bmAttributes        = USB_EP_ATTR_INT,
        .wMaxPacketSize      = CP2112_PACKET,
        .bInterval           = 1U,
    },
    .hid_epout = {
        .header = {
            .bLength         = sizeof(usb_desc_ep),
            .bDescriptorType = USB_DESCTYPE_EP,
        },
        .bEndpointAddress    = CP2112_OUT_EP,
        .bmAttributes        = USB_EP_ATTR_INT,
        .wMaxPacketSize      = CP2112_PACKET,
        .bInterval           = 1U,
    },
};

static const usb_desc_LANGID cp2112_langid = {
    .header = { .bLength = sizeof(usb_desc_LANGID), .bDescriptorType = USB_DESCTYPE_STR },
    .wLANGID = ENG_LANGID,
};

static const usb_desc_str cp2112_manufacturer = {
    .header = { .bLength = USB_STRING_LEN(20), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'S','i','l','i','c','o','n',' ','L','a','b','o','r','a','t','o','r','i','e','s'},
};

static const usb_desc_str cp2112_product = {
    .header = { .bLength = USB_STRING_LEN(30), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'C','P','2','1','1','2',' ','H','I','D',' ','U','S','B','-','t','o','-','S','M','B','u','s',' ','B','r','i','d','g','e'},
};

static const usb_desc_str cp2112_serial = {
    .header = { .bLength = USB_STRING_LEN(4), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'0','0','0','1'},
};

static const usb_desc_str cp2112_config_str = {
    .header = { .bLength = USB_STRING_LEN(3), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'I','2','C'},
};

static const usb_desc_str cp2112_itf_str = {
    .header = { .bLength = USB_STRING_LEN(6), .bDescriptorType = USB_DESCTYPE_STR },
    .unicode_string = {'C','P','2','1','1','2'},
};

static void *const cp2112_strings[] = {
    [STR_IDX_LANGID]  = (uint8_t *)&cp2112_langid,
    [STR_IDX_MFC]     = (uint8_t *)&cp2112_manufacturer,
    [STR_IDX_PRODUCT] = (uint8_t *)&cp2112_product,
    [STR_IDX_SERIAL]  = (uint8_t *)&cp2112_serial,
    [STR_IDX_CONFIG]  = (uint8_t *)&cp2112_config_str,
    [STR_IDX_ITF]     = (uint8_t *)&cp2112_itf_str,
};

usb_desc cp2112_desc = {
    .dev_desc    = (uint8_t *)&cp2112_dev_desc,
    .config_desc = (uint8_t *)&cp2112_config_desc,
    .strings     = cp2112_strings,
};

/* --- состояние --- */

static uint8_t g_out[CP2112_PACKET];
static uint8_t g_in[CP2112_PACKET];
static uint8_t g_ctrl[CP2112_PACKET];
static uint8_t g_feat[CP2112_PACKET];
static uint8_t g_read_buf[CP2112_READ_MAX];

static uint16_t g_read_len;
static uint16_t g_read_pos;
static uint8_t g_status0;
static uint8_t g_status1;
static uint16_t g_status_len;
static uint8_t g_ctrl_report;
static uint16_t g_ctrl_len;
static uint8_t g_tx_busy;
static uint8_t g_idle;
static uint8_t g_protocol;

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void set_status(i2c_result_t r, uint16_t len)
{
    if (r == I2C_RES_OK) {
        g_status0 = STATUS0_COMPLETE;
        g_status1 = STATUS1_SUCCESS;
    } else {
        g_status0 = STATUS0_ERROR;
        if (r == I2C_RES_NAK) {
            g_status1 = STATUS1_TIMEOUT_NACK;
        } else if (r == I2C_RES_ARB_LOST) {
            g_status1 = STATUS1_ARB_LOST;
        } else {
            g_status1 = STATUS1_TIMEOUT_BUS;
        }
        len = 0u;
    }
    g_status_len = len;
}

static void send_report(usb_dev *udev, uint16_t len)
{
    if (g_tx_busy != 0u) {
        return; /* драйвер синхронный: следующий запрос придёт после ответа */
    }
    if (len > CP2112_PACKET) {
        len = CP2112_PACKET;
    }
    g_tx_busy = 1u;
    (void)usbd_ep_send(udev, CP2112_IN_EP, g_in, len);
}

static void send_status(usb_dev *udev)
{
    memset(g_in, 0, sizeof(g_in));
    g_in[0] = REPORT_XFER_STATUS_RESP;
    g_in[1] = g_status0;
    g_in[2] = g_status1;
    put_be16(&g_in[3], 0u);
    put_be16(&g_in[5], g_status_len);
    send_report(udev, CP2112_PACKET);
}

static void send_read(usb_dev *udev, uint16_t want)
{
    uint16_t remaining;
    uint16_t n;

    if (g_read_pos >= g_read_len) {
        remaining = 0u;
    } else {
        remaining = (uint16_t)(g_read_len - g_read_pos);
    }
    n = (want < remaining) ? want : remaining;
    if (n > CP2112_MAX_CHUNK) {
        n = CP2112_MAX_CHUNK;
    }

    memset(g_in, 0, sizeof(g_in));
    g_in[0] = REPORT_DATA_READ_RESP;
    g_in[1] = 0u;
    g_in[2] = (uint8_t)n;
    if (n > 0u) {
        memcpy(&g_in[3], &g_read_buf[g_read_pos], n);
        g_read_pos = (uint16_t)(g_read_pos + n);
    }
    send_report(udev, CP2112_PACKET);
}

/* --- feature reports --- */

static uint8_t get_feature(usb_dev *udev, usb_req *req, uint8_t rid)
{
    usb_transc *t = &udev->dev.transc_in[0];
    uint16_t n = 0u;
    uint32_t hz;

    switch (rid) {
    case REPORT_GPIO_CONFIG:
        memset(g_feat, 0, 5u);
        g_feat[0] = REPORT_GPIO_CONFIG;
        g_feat[1] = 0x00u;          /* все входы */
        g_feat[2] = 0xFFu;          /* push-pull маска */
        n = 5u;
        break;

    case REPORT_GPIO_GET:
        g_feat[0] = REPORT_GPIO_GET;
        g_feat[1] = 0xFFu;
        n = 2u;
        break;

    case REPORT_VERSION:
        g_feat[0] = REPORT_VERSION;
        g_feat[1] = 0x0Cu;          /* part number CP2112 */
        g_feat[2] = 0x02u;          /* версия > 1: write-read работает */
        n = 3u;
        break;

    case REPORT_SMBUS_CONFIG:
        hz = i2c_engine_speed();
        memset(g_feat, 0, 14u);
        g_feat[0] = REPORT_SMBUS_CONFIG;
        g_feat[1] = (uint8_t)(hz >> 24);
        g_feat[2] = (uint8_t)(hz >> 16);
        g_feat[3] = (uint8_t)(hz >> 8);
        g_feat[4] = (uint8_t)hz;
        n = 14u;
        break;

    case REPORT_LOCK_BYTE:
        g_feat[0] = REPORT_LOCK_BYTE;
        g_feat[1] = 0x00u;
        n = 2u;
        break;

    case REPORT_USB_CONFIG:
        memset(g_feat, 0, 10u);
        g_feat[0] = REPORT_USB_CONFIG;
        g_feat[1] = (uint8_t)(CP2112_VID & 0xFFu);
        g_feat[2] = (uint8_t)(CP2112_VID >> 8);
        g_feat[3] = (uint8_t)(CP2112_PID & 0xFFu);
        g_feat[4] = (uint8_t)(CP2112_PID >> 8);
        g_feat[5] = 0x32u;
        n = 10u;
        break;

    case REPORT_MFC_STRING:
    case REPORT_PRODUCT_STRING:
    case REPORT_SERIAL_STRING:
        g_feat[0] = rid;
        g_feat[1] = 2u;
        g_feat[2] = 3u;
        n = 3u;
        break;

    default:
        return USBD_FAIL;
    }

    if (n > req->wLength) {
        n = (uint16_t)req->wLength;
    }
    t->xfer_buf = g_feat;
    t->remain_len = n;
    return USBD_OK;
}

static uint8_t cp2112_req_proc(usb_dev *udev, usb_req *req)
{
    uint8_t type = (uint8_t)(req->bmRequestType & USB_REQTYPE_MASK);
    uint8_t rtype = (uint8_t)(req->wValue >> 8);
    uint8_t rid = (uint8_t)(req->wValue & 0xFFu);

    if (type == USB_REQTYPE_STRD) {
        if (req->bRequest == (uint8_t)USB_GET_DESCRIPTOR) {
            if (rtype == USB_DESCTYPE_REPORT) {
                usb_transc *t = &udev->dev.transc_in[0];
                uint16_t n = (uint16_t)sizeof(cp2112_report_desc);
                if (n > req->wLength) {
                    n = req->wLength;
                }
                t->xfer_buf = (uint8_t *)cp2112_report_desc;
                t->remain_len = n;
                return USBD_OK;
            }
            if (rtype == USB_DESCTYPE_HID) {
                usb_transc *t = &udev->dev.transc_in[0];
                uint16_t n = (uint16_t)sizeof(usb_desc_hid);
                if (n > req->wLength) {
                    n = req->wLength;
                }
                t->xfer_buf = (uint8_t *)&cp2112_config_desc.hid_vendor;
                t->remain_len = n;
                return USBD_OK;
            }
        }
        return USBD_FAIL;
    }

    if (type != USB_REQTYPE_CLASS) {
        return USBD_FAIL;
    }

    switch (req->bRequest) {
    case GET_REPORT:
        if (rtype != 3u) {
            return USBD_FAIL;
        }
        return get_feature(udev, req, rid);

    case SET_REPORT:
        if ((rtype != 3u) || (req->wLength == 0u) || (req->wLength > CP2112_PACKET)) {
            return USBD_FAIL;
        }
        g_ctrl_report = rid;
        g_ctrl_len = req->wLength;
        udev->dev.transc_out[0].xfer_buf = g_ctrl;
        udev->dev.transc_out[0].remain_len = req->wLength;
        return USBD_OK;

    case GET_IDLE:
        udev->dev.transc_in[0].xfer_buf = &g_idle;
        udev->dev.transc_in[0].remain_len = 1u;
        return USBD_OK;

    case SET_IDLE:
        g_idle = (uint8_t)(req->wValue >> 8);
        return USBD_OK;

    case GET_PROTOCOL:
        udev->dev.transc_in[0].xfer_buf = &g_protocol;
        udev->dev.transc_in[0].remain_len = 1u;
        return USBD_OK;

    case SET_PROTOCOL:
        g_protocol = (uint8_t)req->wValue;
        return USBD_OK;

    default:
        return USBD_FAIL;
    }
}

static uint8_t cp2112_ctlx_out(usb_dev *udev)
{
    (void)udev;

    /* SET_REPORT SMBus config: [0]=0x06, [1..4]=clock BE32. */
    if ((g_ctrl_report == REPORT_SMBUS_CONFIG) && (g_ctrl_len >= 14u) &&
        (g_ctrl[0] == REPORT_SMBUS_CONFIG)) {
        uint32_t hz = be32(&g_ctrl[1]);
        if ((hz >= 50000u) && (hz <= 400000u)) {
            i2c_engine_init(hz);
        }
    }
    g_ctrl_report = 0u;
    g_ctrl_len = 0u;
    return USBD_OK;
}

/* --- данные (interrupt endpoints) --- */

static uint8_t cp2112_data_in(usb_dev *udev, uint8_t ep_num)
{
    (void)udev;
    (void)ep_num;
    g_tx_busy = 0u;
    return USBD_OK;
}

static uint8_t cp2112_data_out(usb_dev *udev, uint8_t ep_num)
{
    uint32_t n = udev->dev.transc_out[ep_num].xfer_count;
    uint8_t rid;
    i2c_result_t r;

    if (n > CP2112_PACKET) {
        n = CP2112_PACKET;
    }
    if (n == 0u) {
        (void)usbd_ep_recev(udev, CP2112_OUT_EP, g_out, CP2112_PACKET);
        return USBD_OK;
    }

    rid = g_out[0];

    switch (rid) {
    case REPORT_DATA_READ_REQ: {
        uint16_t len;
        if (n < 4u) {
            break;
        }
        len = be16(&g_out[2]);
        if (len > CP2112_READ_MAX) {
            len = CP2112_READ_MAX;
        }
        if (virt_i2c_claimed((uint8_t)(g_out[1] >> 1))) {
            r = virt_i2c_read((uint8_t)(g_out[1] >> 1), g_read_buf, len);
        } else {
            r = i2c_segment_read((uint8_t)(g_out[1] >> 1), g_read_buf, len, 1);
        }
        g_read_pos = 0u;
        g_read_len = (r == I2C_RES_OK) ? len : 0u;
        set_status(r, len);
        break;
    }

    case REPORT_DATA_WRITE_READ: {
        uint16_t rdlen;
        uint8_t wlen;
        if (n < 5u) {
            break;
        }
        rdlen = be16(&g_out[2]);
        wlen = g_out[4];
        if ((wlen > 16u) || ((uint32_t)wlen + 5u > n) ||
            (rdlen > CP2112_READ_MAX)) {
            set_status(I2C_RES_PARAM, 0u);
            break;
        }
        if (virt_i2c_claimed((uint8_t)(g_out[1] >> 1))) {
            r = virt_i2c_write_read((uint8_t)(g_out[1] >> 1), &g_out[5], wlen,
                                    g_read_buf, rdlen);
        } else {
            r = i2c_write_read((uint8_t)(g_out[1] >> 1), &g_out[5], wlen,
                               g_read_buf, rdlen);
        }
        g_read_pos = 0u;
        g_read_len = (r == I2C_RES_OK) ? rdlen : 0u;
        set_status(r, rdlen);
        break;
    }

    case REPORT_DATA_WRITE_REQ: {
        uint8_t wlen;
        if (n < 3u) {
            break;
        }
        wlen = g_out[2];
        if (((uint32_t)wlen + 3u > n) || (wlen > CP2112_MAX_CHUNK)) {
            set_status(I2C_RES_PARAM, 0u);
            break;
        }
        if (virt_i2c_claimed((uint8_t)(g_out[1] >> 1))) {
            r = virt_i2c_write((uint8_t)(g_out[1] >> 1), &g_out[3], wlen);
        } else {
            r = i2c_segment_write((uint8_t)(g_out[1] >> 1), &g_out[3], wlen, 1);
        }
        g_read_len = 0u;
        g_read_pos = 0u;
        set_status(r, 0u);
        break;
    }

    case REPORT_XFER_STATUS_REQ:
        send_status(udev);
        break;

    case REPORT_DATA_FORCE_SEND:
        if (n >= 3u) {
            send_read(udev, be16(&g_out[1]));
        }
        break;

    case REPORT_CANCEL:
        g_read_len = 0u;
        g_read_pos = 0u;
        g_status0 = STATUS0_IDLE;
        g_status1 = STATUS1_SUCCESS;
        g_status_len = 0u;
        break;

    default:
        break;
    }

    (void)usbd_ep_recev(udev, CP2112_OUT_EP, g_out, CP2112_PACKET);
    return USBD_OK;
}

static uint8_t cp2112_init(usb_dev *udev, uint8_t config_index)
{
    (void)config_index;

    memset(g_out, 0, sizeof(g_out));
    memset(g_read_buf, 0, sizeof(g_read_buf));
    g_read_len = 0u;
    g_read_pos = 0u;
    g_status0 = STATUS0_IDLE;
    g_status1 = STATUS1_SUCCESS;
    g_status_len = 0u;
    g_tx_busy = 0u;

    (void)usbd_ep_setup(udev, &cp2112_config_desc.hid_epin);
    (void)usbd_ep_setup(udev, &cp2112_config_desc.hid_epout);
    (void)usbd_ep_recev(udev, CP2112_OUT_EP, g_out, CP2112_PACKET);
    return USBD_OK;
}

static uint8_t cp2112_deinit(usb_dev *udev, uint8_t config_index)
{
    (void)config_index;
    (void)usbd_ep_clear(udev, CP2112_IN_EP);
    (void)usbd_ep_clear(udev, CP2112_OUT_EP);
    g_tx_busy = 0u;
    return USBD_OK;
}

usb_class_core cp2112_class = {
    .command   = NO_CMD,
    .alter_set = 0u,
    .init      = cp2112_init,
    .deinit    = cp2112_deinit,
    .req_proc  = cp2112_req_proc,
    .ctlx_out  = cp2112_ctlx_out,
    .data_in   = cp2112_data_in,
    .data_out  = cp2112_data_out,
};
