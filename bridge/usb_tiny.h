#ifndef BRIDGE_USB_TINY_H
#define BRIDGE_USB_TINY_H

#include "drv_usb_dev.h"

/* Совместимость с ядровым драйвером i2c-tiny-usb:
 * VID 0x0403 / PID 0xC631, vendor control requests, один интерфейс без EP. */
extern usb_desc tiny_desc;
extern usb_class_core tiny_class;

#endif /* BRIDGE_USB_TINY_H */