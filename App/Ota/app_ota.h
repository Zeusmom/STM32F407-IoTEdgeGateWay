/**
  ******************************************************************************
  * @file    app_ota.h
  * @brief   OTA 下载：RK3568 下发请求 -> TCP chunk1 拉取固件 -> W25Q 暂存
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

/* 是否有待执行的 OTA 请求（网络任务主循环检查） */
int app_ota_pending(void);

/* 下载期间继续轮询网络，暂存、校验、写 READY、复位。成功不返回，失败返回 -1。 */
int app_ota_run(void);
void app_ota_boot_init(void);
uint32_t app_ota_boot_state(void);
uint32_t app_ota_boot_crc(void);
uint32_t app_ota_boot_seq(void);
int app_ota_trial_active(void);
int app_ota_trial_expired(void);
/* 网络任务确认当前会话的实时 PUBACK、新鲜采样和诊断提交后调用。 */
void app_ota_confirm_boot(void);

#endif /* APP_OTA_H */
