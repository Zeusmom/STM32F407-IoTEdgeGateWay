/**
  ******************************************************************************
  * @file    eth_mqtt.h
  * @brief   以太网消息会话的状态查询和分类发布接口
  *
  *  - 属性上报和命令回执使用一级服务质量，诊断报文使用零级服务质量。
  *  - 发布返回零表示协议栈已接受请求，属性报文最终结果通过回调通知。
  ******************************************************************************
  */
#ifndef ETH_MQTT_H
#define ETH_MQTT_H

#include <stdint.h>
#include "lwip/apps/mqtt.h"

typedef enum
{
    ETH_MQTT_DISCONNECTED = 0,
    ETH_MQTT_CONNECTING,
    ETH_MQTT_SUBSCRIBING,
    ETH_MQTT_ONLINE
} eth_mqtt_state_t;

/* 其他任务只读状态快照；其余接口限网络任务调用。 */
eth_mqtt_state_t eth_mqtt_state(void);
void eth_mqtt_step(uint8_t link_up, int puback_timeout);
const char *eth_mqtt_last_disconnect(void);
uint32_t eth_mqtt_reconnects(void);

int eth_mqtt_publish_property(const char *payload, uint16_t length,
                              mqtt_request_cb_t callback, void *arg);
int eth_mqtt_publish_diag(const char *payload, uint16_t length);
int eth_mqtt_publish_ack(const char *payload, uint16_t length);

#endif
