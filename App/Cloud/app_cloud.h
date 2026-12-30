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

/* Runtime interval is persisted in AT24C02 and changed by GUI or MQTT command. */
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
