/**
  ******************************************************************************
  * @file    app_ota.h
  * @brief   OTA 下载：巴法云下发请求 -> ESP8266 TCP 拉取固件 -> W25Q 暂存
  ******************************************************************************
  */
#ifndef APP_OTA_H
#define APP_OTA_H

#include <stdint.h>

/* 下行命令注册请求；参数校验失败时只打印日志 */
void app_ota_request(const char *host, uint16_t port, uint32_t size, uint32_t crc);

/* 是否有待执行的 OTA 请求（cloud_online 每 tick 检查） */
int app_ota_pending(void);

/* 执行 OTA：关闭 MQTT、预擦除暂存区、TCP 下载、校验、写 READY、复位。
 * 成功不返回；失败返回 -1，由云端状态机重新连接。 */
int app_ota_run(void);

#endif /* APP_OTA_H */
