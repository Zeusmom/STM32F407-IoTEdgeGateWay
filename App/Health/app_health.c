#include "app_health.h"
#include "FreeRTOS.h"
#include "task.h"

static struct
{
    TickType_t last;
    uint8_t started;
} s_heartbeat[APP_HEALTH_COUNT];

void app_health_beat(app_health_id_t id)
{
    taskENTER_CRITICAL();
    s_heartbeat[id].last = xTaskGetTickCount();
    s_heartbeat[id].started = 1u;
    taskEXIT_CRITICAL();
}

uint32_t app_health_stalled(void)
{
    uint32_t mask = 0u;
    taskENTER_CRITICAL();
    TickType_t now = xTaskGetTickCount();
    for (unsigned i = 0; i < APP_HEALTH_COUNT; ++i)
    {
        /* 启动自检最多需数秒；无符号差值可覆盖系统节拍回绕。 */
        TickType_t limit = s_heartbeat[i].started ? pdMS_TO_TICKS(3000u)
                                                  : pdMS_TO_TICKS(15000u);
        if (now - s_heartbeat[i].last >= limit) mask |= 1u << i;
    }
    taskEXIT_CRITICAL();
    return mask;
}
