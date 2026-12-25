/**
  ******************************************************************************
  * @file    app_mqtt.h
  * @brief   网口版：edge/property QoS1 实时与补传，edge/cmd QoS0 下行。
  * ******************************************************************************
  */
#ifndef APP_MQTT_H
#define APP_MQTT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 非阻塞状态机 tick：云任务里每次 MX_LWIP_Process() 之后调一次 */
void app_mqtt_step(uint8_t link_up);
void app_mqtt_note_sync(int success);

/* 1 = MQTT 已连接（CONNACK 已收到），供云状态显示用 */
uint8_t app_mqtt_is_online(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_MQTT_H */
