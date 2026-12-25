/**
  ******************************************************************************
  * @file    app_ota.h
  * @brief   OTA 下载：巴法云下发请求 -> ESP8266 TCP 拉取固件 -> W25Q 暂存
  ******************************************************************************
  */
#ifndef APP_OTA_H
#define APP_OTA_H

#include <stdint.h>

typedef enum
{
    APP_OTA_IDLE = 0,
    APP_OTA_DOWNLOAD,
    APP_OTA_READY,
    APP_OTA_ERROR,
} app_ota_state_t;

/* GUI 读取的 OTA 状态与进度（0~100） */
app_ota_state_t app_ota_get_state(void);
uint32_t app_ota_get_progress(void);

/* 下行命令注册请求；参数校验失败时只打印日志 */
void app_ota_request(const char *host, uint16_t port, uint32_t size, uint32_t crc);

/* 是否有待执行的 OTA 请求（cloud_online 每 tick 检查） */
int app_ota_pending(void);

/* 执行 OTA：网口保留 MQTT，AT 关闭 MQTT；暂存、校验、写 READY、复位。
 * 成功不返回；失败返回 -1，由云端状态机重新连接。 */
int app_ota_run(void);
void app_ota_boot_init(void);
uint32_t app_ota_boot_state(void);
uint32_t app_ota_boot_crc(void);
uint32_t app_ota_boot_seq(void);
int app_ota_trial_expired(void);
/* 新固件稳定运行后确认启动；旧固件/已完成升级时无操作。 */
void app_ota_confirm_boot(void);

#endif /* APP_OTA_H */
