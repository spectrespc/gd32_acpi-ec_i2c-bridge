#ifndef COMMON_USBD_CONF_H
#define COMMON_USBD_CONF_H

#include "usb_conf.h"

#define USBD_CFG_MAX_NUM            1U
/* Два интерфейса нужны CDC (control + data). */
#define USBD_ITF_MAX_NUM            2U

/* CDC ACM */
#define CDC_COM_INTERFACE           0U
#define CDC_DATA_INTERFACE          1U
#define CDC_CMD_EP                  0x82U
#define CDC_DATA_IN_EP              0x81U
#define CDC_DATA_OUT_EP             0x01U
#define USB_CDC_CMD_PACKET_SIZE     8U
#define USB_CDC_DATA_PACKET_SIZE    64U

/* DFU */
#define USBD_DFU_INTERFACE          0U
#define TRANSFER_SIZE               64U
#define APP_LOADED_ADDR             0x08004000U
#define MAX_USED_MEMORY_MEDIA       1U
#define OB_RDPT                     0x1FFFF800U

#endif /* COMMON_USBD_CONF_H */