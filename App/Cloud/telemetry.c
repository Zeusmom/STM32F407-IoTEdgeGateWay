/**
  ******************************************************************************
  * @file    telemetry.c
  * @brief   实时遥测和断网补传的发送调度
  *
  *  - 实时和补传各自等待发布确认，确认回调只记录结果，后续轮询再读写闪存。
  *  - 实时帧发送失败时转存；补传帧保留在队首，确认成功后才移除。
  *  - 升级试运行只认可当前连接的实时确认，补传成功不能替代它。
  ******************************************************************************
  */
#include "telemetry.h"
#include "runtime_config.h"
#include "app_msg.h"
#include "app_offline.h"
#include "app_ota.h"
#include "app_pack.h"
#include "eth_mqtt.h"
#include "bsp_log.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define PUBACK_TIMEOUT_MS 25000u

typedef enum
{
    TX_IDLE = 0,
    TX_WAIT,
    TX_ACK,
    TX_FAILED
} tx_state_t;

static tx_state_t s_live_state;
static tx_state_t s_replay_state;
static uint8_t s_live_acked;
static uint32_t s_last_sample_tick;
static uint32_t s_live_tick;
static uint32_t s_replay_tick;
static uint32_t s_last_sensor_seq;
static int s_live_length;
static char s_live_json[APP_PACK_JSON_SIZE];

/* 实时与补传各保留一个回调槽。回调只记结果，SPI 操作在轮询时执行。 */
static void publish_complete(void *arg, err_t error)
{
    *(tx_state_t *)arg = error == ERR_OK ? TX_ACK : TX_FAILED;
}

static void cache_frame(const char *json, int length)
{
    int result = offline_cache_push(json, length);
    if (result != 0 || offline_cache_count() == 1u)
    {
        LOG_INFO("[CACHE] save rc=%d pending=%lu\r\n",
                   result, (unsigned long)offline_cache_count());
    }
}

int telemetry_has_timed_out(uint32_t now)
{
    return (s_live_state == TX_WAIT &&
            now - s_live_tick >= pdMS_TO_TICKS(PUBACK_TIMEOUT_MS)) ||
           (s_replay_state == TX_WAIT &&
            now - s_replay_tick >= pdMS_TO_TICKS(PUBACK_TIMEOUT_MS));
}

static void replay_step(uint32_t now, uint8_t online)
{
    static const char prefix[] = "{\"replay\":true,";
    static char packet[sizeof(prefix) + 241u];
    const uint16_t prefix_length = (uint16_t)(sizeof(prefix) - 1u);
    /* 前缀以逗号结尾，拼接时跳过原报文的左花括号。 */
    char *json = packet + prefix_length - 1u;
    int length;

    /* 只在补传收到确认后移除队首；失败或断线时保留记录，待下次重新发送。 */
    if (s_replay_state == TX_ACK)
    {
        if (offline_cache_pop() != 0) LOG_WARN("[CACHE] pop failed\r\n");
        else if (offline_cache_count() == 0u) LOG_INFO("[CACHE] drained\r\n");
        s_replay_state = TX_IDLE;
    }
    if (!online || s_replay_state == TX_FAILED) s_replay_state = TX_IDLE;
    if (!online || s_replay_state != TX_IDLE || offline_cache_count() == 0u ||
        now - s_replay_tick < pdMS_TO_TICKS(250u)) return;

    s_replay_tick = now;
    if (offline_cache_peek(json, 241, &length, NULL) != 1 ||
        length < 2 || json[0] != '{') return;
    memcpy(packet, prefix, prefix_length);
    if (eth_mqtt_publish_property(packet,
            (uint16_t)(length + prefix_length - 1u),
            publish_complete, &s_replay_state) == 0)
    {
        s_replay_state = TX_WAIT;
    }
}

int telemetry_live_acked(void)
{
    return s_live_acked;
}

void telemetry_step(uint32_t now, uint8_t online)
{
    uint32_t interval = pdMS_TO_TICKS(runtime_config_interval_s() * 1000u);
    if (!online) s_live_acked = 0u;

    /* 已提交但未确认的实时帧也要缓存，接收端可能收到重复记录。 */
    if (s_live_state == TX_FAILED || (s_live_state == TX_WAIT && !online))
    {
        cache_frame(s_live_json, s_live_length);
        s_live_state = TX_IDLE;
    }
    else if (s_live_state == TX_ACK)
    {
        s_live_acked = online;
        s_live_state = TX_IDLE;
    }

    /* 长周期可达 300 秒。试运行联网后，首个实时 PUBACK 前最多等 5 秒，
     * 不改持久化配置，也不因等待中的报文额外写缓存。 */
    if (online && !s_live_acked && s_live_state == TX_IDLE && app_ota_trial_active() &&
        interval > pdMS_TO_TICKS(5000u))
        interval = pdMS_TO_TICKS(5000u);

    if (now - s_last_sample_tick >= interval)
    {
        sensor_msg_t message;
        char pending[APP_PACK_JSON_SIZE];
        /* 前一帧仍等待确认时不能覆盖其副本，新帧使用临时缓冲区直接转存。 */
        char *output = (s_live_state == TX_WAIT) ? pending : s_live_json;
        s_last_sample_tick = now;
        if (app_sensor_fetch_latest(&message, &s_last_sensor_seq, NULL))
        {
            int length = app_pack_sensor_json(&message, output, APP_PACK_JSON_SIZE);
            if (length > 0)
            {
                if (online && s_live_state == TX_IDLE &&
                    eth_mqtt_publish_property(s_live_json, (uint16_t)length,
                                              publish_complete, &s_live_state) == 0)
                {
                    s_live_length = length;
                    s_live_tick = now;
                    s_live_state = TX_WAIT;
                }
                else
                {
                    cache_frame(output, length);
                }
            }
        }
    }

    replay_step(now, online);
}
