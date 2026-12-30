#ifndef OTA_HOST_FREERTOS_H
#define OTA_HOST_FREERTOS_H

#include <stdint.h>
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(value) (value)
#define portTICK_PERIOD_MS 1u

#endif
