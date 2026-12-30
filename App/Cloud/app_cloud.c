/**
 * Compatibility-facing cloud API. Network ownership and protocol work live in
 * App/Network; configuration lives in App/Config; command handling lives in
 * command.c.
 */
#include "app_cloud.h"
#include "app_config.h"
#include "app_ota.h"
#include "eth_mqtt.h"
#include "runtime_config.h"

app_cloud_state_t app_cloud_get_state(void)
{
    app_ota_state_t ota = app_ota_get_state();
    if (ota == APP_OTA_DOWNLOAD || ota == APP_OTA_READY) return APP_CLOUD_OTA;
    switch (eth_mqtt_state())
    {
        case ETH_MQTT_CONNECTING:  return APP_CLOUD_TCP;
        case ETH_MQTT_SUBSCRIBING: return APP_CLOUD_MQTT;
        case ETH_MQTT_ONLINE:      return APP_CLOUD_ONLINE;
        default:                   return APP_CLOUD_RETRY;
    }
}

const char *app_cloud_ip(void)
{
    return NET_LOCAL_IP;
}

const char *app_cloud_host(void)
{
    return EDGE_MQTT_HOST;
}

const char *app_cloud_topic(void)
{
    return EDGE_MQTT_TOPIC;
}

uint32_t app_cloud_get_pub_interval_s(void)
{
    return runtime_config_interval_s();
}

void app_cloud_set_pub_interval_s(uint32_t seconds)
{
    runtime_config_set_interval_s(seconds);
}
