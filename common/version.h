#ifndef COMMON_VERSION_H
#define COMMON_VERSION_H

/* Значения передаются из Makefile (-DFW_VERSION_MAJOR=...). */
#ifndef FW_VERSION_MAJOR
#define FW_VERSION_MAJOR 0
#endif
#ifndef FW_VERSION_MINOR
#define FW_VERSION_MINOR 1
#endif
#ifndef FW_VERSION_PATCH
#define FW_VERSION_PATCH 0
#endif
#ifndef FW_VERSION_STRING
#define FW_VERSION_STRING "0.1.0"
#endif

/* Версия загрузчика. Общая константа для BL и приложения: INFO-команда
 * сообщает её хосту. При изменении BL нужно пересобрать и приложение. */
#define BL_VERSION_MAJOR 0
#define BL_VERSION_MINOR 1
#define BL_VERSION_PATCH 0

#endif /* COMMON_VERSION_H */