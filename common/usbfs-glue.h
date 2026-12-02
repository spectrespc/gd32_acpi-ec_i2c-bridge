#ifndef COMMON_USBFS_GLUE_H
#define COMMON_USBFS_GLUE_H

#include "drv_usb_dev.h"
#include "drv_usb_hw.h"

/* Привязка экземпляра USBFS к общему IRQ-обработчику. */
void usbfs_bind(usb_core_driver *udev);

/* Пробуждение/останов USB (для bootloader-перехода в приложение). */
void usbfs_stop(usb_core_driver *udev);

#endif /* COMMON_USBFS_GLUE_H */