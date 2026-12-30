#include "telemetry.h"
#include "runtime_config.h"
#include "app_msg.h"
#include "app_offline.h"
#include "app_pack.h"
#include "eth_mqtt.h"
#include "bsp_uart.h"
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
        log_printf("[CACHE] save rc=%d pending=%lu\r\n",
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
    /* The prefix's trailing comma replaces the original opening brace. */
    char *json = packet + prefix_length - 1u;
    int length;

    if (s_replay_state == TX_ACK)
    {
        if (offline_cache_pop() != 0) log_printf("[CACHE] pop failed\r\n");
        else if (offline_cache_count() == 0u) log_printf("[CACHE] drained\r\n");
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

void telemetry_step(uint32_t now, uint8_t online)
{
    uint32_t interval = pdMS_TO_TICKS(runtime_config_interval_s() * 1000u);
    uint8_t due = (uint8_t)(now - s_last_sample_tick >= interval);

    if (s_live_state == TX_FAILED || (s_live_state == TX_WAIT && !online))
    {
        cache_frame(s_live_json, s_live_length);
        s_live_state = TX_IDLE;
    }
    else if (s_live_state == TX_ACK)
    {
        s_live_state = TX_IDLE;
    }

    if (due)
    {
        sensor_msg_t message;
        char pending[APP_PACK_JSON_SIZE];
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
