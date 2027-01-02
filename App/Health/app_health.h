/**
  ******************************************************************************
  * @file    app_health.h
  * @brief   采集、网络、界面和按键任务的健康检查接口
  *
  *  - 任务编号对应返回位图的位号，零表示所有受监测任务均未超时。
  *  - 签到表示任务仍在推进，传感器有效性和网络连接质量另行诊断。
  ******************************************************************************
  */
#ifndef APP_HEALTH_H
#define APP_HEALTH_H

#include <stdint.h>

typedef enum
{
    APP_HEALTH_SENSOR,
    APP_HEALTH_NETWORK,
    APP_HEALTH_GUI,
    APP_HEALTH_KEY,
    APP_HEALTH_COUNT
} app_health_id_t;

/* 任务每完成一轮工作签到，外设读数无效或网络离线仍属正常进展。 */
void app_health_beat(app_health_id_t id);
uint32_t app_health_stalled(void);

#endif
