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
