/**
  ******************************************************************************
  * @file    app_mqtt.h
  * @brief   MQTT 业务层骨架（Step15b）：传输无关的连接状态机 + 发布/订阅
  *
  *  分层（见 agents.md Step15b 规划）：
  *    vNetTask（LwIP 门户任务） → app_mqtt_step()（本文件，非阻塞状态机）
  *                              → LwIP mqtt.c（官方协议实现，lwipopts.h LWIP_MQTT=1）
  *                              → 传输层：以太网（本次）/ MN316 AT（Step13，业务层不变）
  *
  *  Topic 设计（本地 mosquitto 通用，接 OneNET 时只改宏）：
  *    上行  edge/property/post  板→云  payload=app_pack 物模型 JSON  QoS0
  *    下行  edge/property/set   云→板  命令 JSON                    QoS1（骨架仅回显打印）
  * ******************************************************************************
  */
#ifndef APP_MQTT_H
#define APP_MQTT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 非阻塞状态机 tick：云任务里每次 MX_LWIP_Process() 之后调一次 */
void app_mqtt_step(void);

/* 1 = MQTT 已连接（CONNACK 已收到），供云状态显示用 */
uint8_t app_mqtt_is_online(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_MQTT_H */
