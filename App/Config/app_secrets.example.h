/**
  ******************************************************************************
  * @file    app_secrets.example.h
  * @brief   本机私有配置模板
  *
  *  用法：复制为 App/Config/app_secrets.h 后填入实际值。
  *  app_secrets.h 已在 .gitignore 中，不会提交到仓库。
  ******************************************************************************
  */
#ifndef APP_SECRETS_H
#define APP_SECRETS_H

/* ESP8266 只支持 2.4GHz WiFi */
#define WIFI_SSID          "YOUR_WIFI_SSID"
#define WIFI_PASS          "YOUR_WIFI_PASS"

/* ---- 云端档位 0：K1 MINI 边缘网关（局域网 mosquitto，上电默认） ----
 * clientId 不能与网关自身重名（如 k1mini-gateway），否则会互相踢下线。 */
#define EDGE_MQTT_HOST     "192.168.1.205"
#define EDGE_MQTT_PORT     1883
#define EDGE_MQTT_CLIENT   "stm32-edgegw"
#define EDGE_MQTT_TOPIC    "edge/property"
/* 下行命令独立主题：与上行分离，避免 broker 把上行回环投递给设备自身 */
#define EDGE_MQTT_CMD_TOPIC "edge/cmd"
#define EDGE_MQTT_ACK_TOPIC "edge/ack"
/* broker 鉴权（板上 mosquitto 用 mosquitto_passwd 建该账号，ACL 限主题）；
 * 留空则匿名连接，适用于没开鉴权的本地 broker */
#define EDGE_MQTT_USER     "stm32"
#define EDGE_MQTT_PASS     "YOUR_BROKER_PASS"

/* ---- 云端档位 1：巴法云（外网直连，clientId 必须是私钥 UID） ----
 * 服务器 mqtt.bemfa.com:9501（普通 TCP），username/password 留空，
 * 主题需在巴法云 MQTT 控制台创建。 */
#define CLOUD_MQTT_HOST    "mqtt.bemfa.com"
#define CLOUD_MQTT_PORT    9501
#define CLOUD_MQTT_CLIENT  "YOUR_BEMFA_UID"
#define CLOUD_MQTT_TOPIC   "YOUR_TOPIC"

#endif /* APP_SECRETS_H */
