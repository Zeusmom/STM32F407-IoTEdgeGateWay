/**
  ******************************************************************************
  * @file    FreeRTOS.h
  * @brief   应用升级测试使用的节拍类型和时间换算
  *
  *  - 模拟环境将一个节拍设为一毫秒，测试可直接推进虚拟时间。
  *  - 仅供主机编译接收与启动确认模块时使用。
  ******************************************************************************
  */
#ifndef OTA_HOST_FREERTOS_H
#define OTA_HOST_FREERTOS_H

#include <stdint.h>
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(value) (value)
#define portTICK_PERIOD_MS 1u

#endif
