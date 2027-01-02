/**
  ******************************************************************************
  * @file    app_cloud.h
  * @brief   界面查询云端状态、地址和上报周期的接口
  *
  *  - 本机地址、服务器地址和上行主题均指向配置中的常量字符串。
  *  - 读写周期以秒为单位，控制页和远程命令共用同一份配置。
  ******************************************************************************
  */
#ifndef APP_CLOUD_H
#define APP_CLOUD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    APP_CLOUD_BOOT = 0,
    APP_CLOUD_TCP,
    APP_CLOUD_MQTT,
    APP_CLOUD_ONLINE,
    APP_CLOUD_RETRY,
    APP_CLOUD_OTA
} app_cloud_state_t;

/* 界面和远程命令共用上报周期，配置由网络任务写入 AT24C02。 */
app_cloud_state_t app_cloud_get_state(void);
const char *app_cloud_ip(void);
const char *app_cloud_host(void);
const char *app_cloud_topic(void);
uint32_t app_cloud_get_pub_interval_s(void);
void app_cloud_set_pub_interval_s(uint32_t seconds);

#ifdef __cplusplus
}
#endif

#endif
