/* 复制为 app_secrets.h 后填写本地服务器账号。 */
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
