/**
  ******************************************************************************
  * @file    app_cloud.h
  * @brief   ESP8266 WiFi 上云任务（AT + 手搓 MQTT，替代原 vNetTask）
  ******************************************************************************
  */
#ifndef APP_CLOUD_H
#define APP_CLOUD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 供 GUI 显示的上云状态 */
typedef enum
{
    APP_CLOUD_BOOT = 0,
    APP_CLOUD_WIFI,
    APP_CLOUD_TCP,
    APP_CLOUD_MQTT,
    APP_CLOUD_ONLINE,
    APP_CLOUD_RETRY,
    APP_CLOUD_OTA,
} app_cloud_state_t;

/* 云端档位：0=K1 MINI 局域网 mosquitto，1=巴法云直连（GUI 可切换，存 AT24C02） */
typedef enum
{
    APP_CLOUD_PROFILE_RK = 0,
    APP_CLOUD_PROFILE_BEMFA,
    APP_CLOUD_PROFILE_NUM,
} app_cloud_profile_t;

/* 上电读取 EEPROM 中的档位与周期（app_tasks_create 里调一次） */
void app_cloud_cfg_init(void);

/* WiFi 上云任务：探测 -> 连 WiFi -> 连 TCP -> MQTT 连接/订阅 -> 周期上报
 * 以太网版（APP_NET_ETH=1）本任务改为跑 LwIP：MX_LWIP_Init + MX_LWIP_Process */
void vCloudTask(void *pvParameters);

/* 下行命令入口（AT 通道与以太网通道共用）：解析 led/beep/interval/mem */
void app_cloud_handle_payload(const char *payload, int len);

/* 当前上云状态（任意任务可读，供 GUI 刷新） */
app_cloud_state_t app_cloud_get_state(void);

/* 最近一次拿到的本机 IP（未连上时为空串） */
const char *app_cloud_ip(void);

/* 当前连接的云端地址（mqtt.bemfa.com / 本机 IP） */
const char *app_cloud_host(void);

/* 当前订阅/下行的基础主题（如 YOUR_TOPIC） */
const char *app_cloud_topic(void);

/* 上报周期（秒），GUI 与云端 interval 命令共用，范围 1~300s */
uint32_t app_cloud_get_pub_interval_s(void);
void     app_cloud_set_pub_interval_s(uint32_t sec);

/* 云端档位：set 会保存到 EEPROM 并触发一次重连 */
uint8_t     app_cloud_get_profile(void);
void        app_cloud_set_profile(uint8_t profile);
const char *app_cloud_profile_name(uint8_t profile);
const char *app_cloud_profile_host(uint8_t profile);

#ifdef __cplusplus
}
#endif

#endif /* APP_CLOUD_H */
