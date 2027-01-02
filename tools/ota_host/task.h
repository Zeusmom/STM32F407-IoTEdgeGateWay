/**
  ******************************************************************************
  * @file    task.h
  * @brief   升级主机测试的任务时间接口
  *
  *  - 读取节拍和任务延时均由测试程序实现，超时场景无需真实等待。
  *  - 配合模拟网络轮询，复现分片到达和启动确认时限。
  ******************************************************************************
  */
#ifndef OTA_HOST_TASK_H
#define OTA_HOST_TASK_H

#include "FreeRTOS.h"
TickType_t xTaskGetTickCount(void);
void vTaskDelay(TickType_t ticks);

#endif
