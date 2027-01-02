/**
  ******************************************************************************
  * @file    app_secrets.example.h
  * @brief   边缘服务器连接参数示例
  *
  *  - 复制为 app_secrets.h 后填写现场地址、端口和账号，真实口令仅保存在本地。
  *  - 属性上报、命令下发与执行回执使用不同主题，配置需与网关一致。
  ******************************************************************************
  */
#ifndef APP_SECRETS_H
#define APP_SECRETS_H

#define EDGE_MQTT_HOST       "192.168.10.1"
#define EDGE_MQTT_PORT       1883
#define EDGE_MQTT_TOPIC      "edge/property"
#define EDGE_MQTT_CMD_TOPIC  "edge/cmd"
#define EDGE_MQTT_ACK_TOPIC  "edge/ack"
#define EDGE_MQTT_USER       "stm32"
#define EDGE_MQTT_PASS       "YOUR_BROKER_PASS"

#endif /* APP_SECRETS_H */
