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

/* 巴法云 MQTT：
 *   服务器 mqtt.bemfa.com:9501（普通 TCP）
 *   clientId = 用户私钥（UID），username/password 留空
 *   主题在巴法云 MQTT 控制台创建
 */
#define MQTT_BROKER_HOST   "mqtt.bemfa.com"
#define MQTT_BROKER_PORT   9501
#define BEMFA_UID          "YOUR_BEMFA_UID"
#define BEMFA_TOPIC        "YOUR_TOPIC"

/* 切回本机 mosquitto 调试时改成：
 * #define MQTT_BROKER_HOST   "192.168.1.100"
 * #define MQTT_BROKER_PORT   1883
 * #define BEMFA_UID          "edge-gw-001"
 * #define BEMFA_TOPIC        "edge/property"
 */

#endif /* APP_SECRETS_H */
