#ifndef COMMON_USB_CONF_H
#define COMMON_USB_CONF_H

#include <stddef.h>

#include "gd32e10x.h"
#include "gd32e10x_pmu.h"

/* Совместимость с ArmCC-макросами, используемыми GD32 USBFS-библиотекой.
 * __packed в ArmCC означает «допускается невыровненный доступ»; Cortex-M4
 * поддерживает такие обращения аппаратно, поэтому для GCC макрос пуст. */
#ifndef __packed
#define __packed
#endif
#ifndef __ALIGN_BEGIN
#define __ALIGN_BEGIN
#endif
#ifndef __ALIGN_END
#define __ALIGN_END __attribute__((aligned(4)))
#endif

/* Базовая конфигурация USBFS-стека GD32E10x. */

#define USB_FS_CORE

/* Размеры FIFO в 32-битных словах. Всего 320 слов (1.25 KiB). */
#define RX_FIFO_FS_SIZE      128U
#define TX0_FIFO_FS_SIZE     64U
#define TX1_FIFO_FS_SIZE     64U
#define TX2_FIFO_FS_SIZE     64U
#define TX3_FIFO_FS_SIZE     0U

#define USB_SOF_OUTPUT       0
#define USB_LOW_POWER        0

#endif /* COMMON_USB_CONF_H */