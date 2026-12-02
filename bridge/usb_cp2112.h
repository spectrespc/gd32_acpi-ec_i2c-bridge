#ifndef BRIDGE_USB_CP2112_H
#define BRIDGE_USB_CP2112_H

#include "drv_usb_dev.h"

/* Совместимость с ядровым драйвером hid-cp2112 (10C4:EA90).
 * HID vendor-отчёты, interrupt IN/OUT 64 байта. */
extern usb_desc cp2112_desc;
extern usb_class_core cp2112_class;

#endif /* BRIDGE_USB_CP2112_H */
