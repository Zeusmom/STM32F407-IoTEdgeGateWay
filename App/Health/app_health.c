/**
  ******************************************************************************
  * @file    app_health.c
  * @brief   按任务最近一次签到时间检测运行停滞
  *
  *  - 首次签到前预留十五秒启动时间，正常运行后连续三秒没有进展即置位。
  *  - 检查时统一读取当前节拍，用无符号差值处理计数器回绕。
  ******************************************************************************
  */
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
        /* 首次签到前以系统启动为起点，签到后改为从该任务最近一次完成工作时计算。 */
        TickType_t limit = s_heartbeat[i].started ? pdMS_TO_TICKS(3000u)
                                                  : pdMS_TO_TICKS(15000u);
        if (now - s_heartbeat[i].last >= limit) mask |= 1u << i;
    }
    taskEXIT_CRITICAL();
    return mask;
}
