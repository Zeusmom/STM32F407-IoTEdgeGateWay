/**
  ******************************************************************************
  * @file    app_secrets.example.h
  * @brief   本机私有配置模板
  *
  *  用法：复制为 App/app_secrets.h 后填入实际值。
  *  app_secrets.h 已在 .gitignore 中，不会提交到仓库。
  ******************************************************************************
  */
#ifndef APP_SECRETS_H
#define APP_SECRETS_H

/* ESP8266 只支持 2.4GHz WiFi */
#define WIFI_SSID          "YOUR_WIFI_SSID"
#define WIFI_PASS          "YOUR_WIFI_PASS"

/* 电脑在同一个局域网下的 IPv4 地址（ipconfig 查） */
#define MQTT_BROKER_IP     "192.168.1.100"
#define MQTT_BROKER_PORT   1883

#endif /* APP_SECRETS_H */
