/**
  ******************************************************************************
  * @file    app_udp.h
  * @brief   UDP 上行通道（StepE）：JSON 报文经以太网直发电脑（网络调试助手）
  *
  *  链路：xQueueSensor -> app_pack JSON -> LwIP raw UDP -> PC(192.168.0.1:8080)
  *  NO_SYS=1 raw API：LwIP 全部调用只允许出现在 vNetTask 单任务。
  * ******************************************************************************
  */
#ifndef APP_UDP_H
#define APP_UDP_H

#ifdef __cplusplus
extern "C" {
#endif

#include "FreeRTOS.h"
#include "task.h"

/* UDP 上行任务：周期调 MX_LWIP_Process() + 从队列取数打包发送 */
void vNetTask(void *pvParameters);

#ifdef __cplusplus
}
#endif

#endif /* APP_UDP_H */
