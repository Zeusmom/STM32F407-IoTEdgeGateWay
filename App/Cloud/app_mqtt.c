/**
  ******************************************************************************
  * @file    app_mqtt.c
  * @brief   以太网（LwIP raw API / NO_SYS=1）MQTT 客户端
  *
  *  状态机：DISCONNECTED → CONNECTING → SUBSCRIBING → CONNECTED
  *  CONNECTED：按 app_cloud 的周期（1~300s）上报；
  *             下行 PUBLISH 拼包后交给 app_cloud_handle_payload 统一解析
  *
  *  调用约束：只能在云任务（跑 MX_LWIP_Process 的那个）里调用；
  *            回调都在本任务上下文，禁止阻塞、禁止直接调 lv_*。
  ******************************************************************************
  */
#include "app_config.h"

#if APP_NET_ETH          /* 以太网通道关闭时不参与编译（WiFi 版走 app_cloud.c 的 AT 状态机） */

#include "app_mqtt.h"
#include "app_ota.h"
#include "app_tasks.h"
#include <stdio.h>
#include "app_cloud.h"
#include "app_sntp.h"
#include "lwip/apps/mqtt.h"
#include "lwip/inet.h"
#include "lwip/stats.h"
#include "app_msg.h"
#include "app_pack.h"
#include "app_offline.h"
#include "bsp_gpio.h"
#include "cJSON.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* ============ 连接参数（地址/主题都在 app_secrets.h，切平台只改那里） ============ */
#define MQTT_BROKER_IP      EDGE_MQTT_HOST
#define MQTT_BROKER_PORT    EDGE_MQTT_PORT
#define MQTT_CLIENT_ID      "stm32-edgegw-eth"   /* 不能与网关自身 clientId 重名 */
#define MQTT_TOPIC          EDGE_MQTT_TOPIC      /* 上行：只发布，不订阅，避免回环 */
#define MQTT_TOPIC_CMD      EDGE_MQTT_CMD_TOPIC  /* 下行：只订阅命令 */
#define MQTT_TOPIC_ACK      EDGE_MQTT_ACK_TOPIC
#define MQTT_SETUP_TIMEOUT_MS 15000u
#define MQTT_PUBACK_TIMEOUT_MS 25000u
#define MQTT_RX_MAX         160u                 /* 下行命令缓冲（interval/led/beep） */

/* ============================ 状态机 ============================ */
typedef enum
{
    MQTT_ST_DISCONNECTED = 0,
    MQTT_ST_CONNECTING,
    MQTT_ST_SUBSCRIBING,
    MQTT_ST_CONNECTED,
} mqtt_state_t;

static mqtt_client_t      *s_client = NULL;
static volatile mqtt_state_t s_state = MQTT_ST_DISCONNECTED;
static uint32_t            s_last_attempt_tick = 0;
static uint32_t            s_retry_ms, s_setup_tick;
static const char         *s_disconnect = "none";
static uint8_t             s_drop_rx;
static uint32_t            s_last_pub_tick = 0;
static uint32_t            s_live_tick = 0;
static uint32_t            s_last_seq = 0;
static char                s_json[APP_PACK_JSON_SIZE];
static char                s_rx[MQTT_RX_MAX];
static uint16_t            s_rx_len = 0;
static volatile uint8_t    s_subscribe_failed = 0;
static uint32_t connections, diag_tick, uptime_s, sync_s;
static int sync_ok = -1, synced;

extern volatile uint32_t g_eth_rx_cnt;
extern volatile uint32_t g_eth_tx_ok;
extern volatile uint32_t g_eth_tx_err;
extern volatile uint32_t g_eth_last_st;
extern volatile uint32_t g_eth_errcode;

static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status);
static void mqtt_inpub_cb(void *arg, const char *topic, u32_t tot_len);
static void mqtt_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags);
static void mqtt_sub_req_cb(void *arg, err_t err);
static void mqtt_ack_command(const char *payload, int len);

/* ---------------------------- 发起连接 ------------------------------------ */
static void backoff(const char *reason)
{
    s_disconnect = reason;
    s_state = MQTT_ST_DISCONNECTED;
    s_subscribe_failed = 0;
    s_last_attempt_tick = xTaskGetTickCount();
    s_retry_ms = !s_retry_ms ? 1000u : (s_retry_ms >= 16000u ? 30000u : 2u*s_retry_ms);
    log_printf("[MQTT] %s, retry in %lu ms\r\n", reason, (unsigned long)s_retry_ms);
}

static void mqtt_attempt_connect(void)
{
    struct mqtt_connect_client_info_t ci;
    ip4_addr_t broker;

    memset(&ci, 0, sizeof(ci));
    ci.client_id  = MQTT_CLIENT_ID;
    ci.keep_alive = CLOUD_KEEPALIVE_S;

    /* broker 鉴权：LwIP 在 CONNECT 报文里带上用户名/密码；
     * app_secrets.h 没定义这两个宏时保持匿名，兼容没开鉴权的 broker。 */
#if defined(EDGE_MQTT_USER) && defined(EDGE_MQTT_PASS)
    ci.client_user = EDGE_MQTT_USER;
    ci.client_pass = EDGE_MQTT_PASS;
#endif

    if (ip4addr_aton(MQTT_BROKER_IP, &broker) == 0)
    {
        backoff("bad_ip");
        return;
    }

    /* 断线重连：释放旧实例重建（不透明类型，mqtt_client_new = mem_calloc） */
    if (s_client != NULL)
    {
        mqtt_client_free(s_client);
        s_client = NULL;
    }
    s_client = mqtt_client_new();
    if (s_client == NULL)
    {
        backoff("alloc");
        return;
    }

    err_t err = mqtt_client_connect(s_client, &broker, MQTT_BROKER_PORT,
                                    mqtt_conn_cb, NULL, &ci);
    s_setup_tick = xTaskGetTickCount();

    if (err == ERR_OK)
    {
        s_state = MQTT_ST_CONNECTING;
        log_printf("[MQTT] connecting %s:%u (id=%s)...\r\n",
                   MQTT_BROKER_IP, (unsigned)MQTT_BROKER_PORT, MQTT_CLIENT_ID);
    }
    else
    {
        /* mqtt_client_connect() 失败时不会再有连接回调；
         * 立即释放本次实例，避免每轮重试保留 TCP/请求资源。 */
        mqtt_client_free(s_client);
        s_client = NULL;
        log_printf("[MQTT] connect err=%d\r\n", (int)err);
        backoff("connect");
    }
}

/* ---------------------------- 连接结果回调 -------------------------------- */
static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status)
{
    (void)arg;
    if (status == MQTT_CONNECT_ACCEPTED)
    {
        s_state = MQTT_ST_SUBSCRIBING;
        ++connections;
        diag_tick = xTaskGetTickCount() - pdMS_TO_TICKS(10000);
        s_rx_len = 0;
        log_printf("[MQTT] connected\r\n");

        /* 注册下行数据处理，再订阅命令主题（QoS0，避免保留重传状态） */
        mqtt_set_inpub_callback(client, mqtt_inpub_cb, mqtt_data_cb, NULL);
        err_t err = mqtt_subscribe(client, MQTT_TOPIC_CMD, 0, mqtt_sub_req_cb, client);
        if (err != ERR_OK)
        {
            s_subscribe_failed = 1;
            log_printf("[MQTT] subscribe send failed err=%d\r\n", (int)err);
        }
    }
    else
    {
        if (s_state != MQTT_ST_DISCONNECTED)
        {
            log_printf("[MQTT] status=%d\r\n", (int)status);
            backoff("transport");
        }
    }
}

/* ---------------------------- 订阅结果回调 -------------------------------- */
static void mqtt_sub_req_cb(void *arg, err_t err)
{
    if (arg != s_client || s_state != MQTT_ST_SUBSCRIBING) return;
    if (err == ERR_OK)
    {
        s_retry_ms = 0;
        s_state = MQTT_ST_CONNECTED;
        s_subscribe_failed = 0;
        log_printf("[MQTT] subscribed \"%s\"\r\n", MQTT_TOPIC_CMD);
    }
    else
    {
        s_subscribe_failed = 1;
        log_printf("[MQTT] subscribe nacked err=%d\r\n", (int)err);
    }
}

/* 命令由本任务执行；随后在独立 ACK 主题回传实际 GPIO/周期状态。 */
static void mqtt_ack_command(const char *payload, int len)
{
    cJSON *root = cJSON_ParseWithLength(payload, (size_t)len);
    cJSON *id, *cmd, *val, *ack, *state;
    char *printed;
    if (root == NULL) return;
    id = cJSON_GetObjectItemCaseSensitive(root, "cmd_id");
    cmd = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    val = cJSON_GetObjectItemCaseSensitive(root, "val");
    if (!cJSON_IsNumber(id) || id->valuedouble < 1 || id->valuedouble > 2147483647 ||
        !cJSON_IsString(cmd) || cmd->valuestring == NULL)
    {
        cJSON_Delete(root);
        return; /* RK commands require a correlation ID. */
    }

    const char *name = cmd->valuestring;
    int supported = (strcmp(name, "led") == 0 || strcmp(name, "beep") == 0 ||
                     strcmp(name, "interval") == 0 || strcmp(name, "ota") == 0 ||
                     strcmp(name, "mem") == 0);
    int valid = supported &&
        ((strcmp(name, "interval") != 0) ||
         (cJSON_IsNumber(val) && val->valueint >= 1 && val->valueint <= 300));
    if ((strcmp(name, "led") == 0 || strcmp(name, "beep") == 0) &&
        val != NULL && !cJSON_IsNumber(val) && !cJSON_IsBool(val))
        valid = 0;
    if (strcmp(name, "ota") == 0 && app_ota_pending()) valid = 0;
    if (valid) app_cloud_handle_payload(payload, len);
    if (strcmp(name, "ota") == 0 && !app_ota_pending()) valid = 0;

    ack = cJSON_CreateObject();
    state = cJSON_CreateObject();
    if (ack != NULL && state != NULL)
    {
        cJSON_AddNumberToObject(ack, "cmd_id", id->valueint);
        cJSON_AddStringToObject(ack, "status",
                                valid ? (strcmp(name, "ota") == 0 ? "accepted" : "executed") : "rejected");
        cJSON_AddStringToObject(ack, "cmd", name);
        if (strcmp(name, "led") == 0) cJSON_AddNumberToObject(state, "led", LED0_IS_ON() ? 1 : 0);
        if (strcmp(name, "beep") == 0) cJSON_AddNumberToObject(state, "beep", BEEP_IS_ON() ? 1 : 0);
        cJSON_AddNumberToObject(state, "interval", app_cloud_get_pub_interval_s());
        if (cJSON_AddItemToObject(ack, "state", state))
            printed = cJSON_PrintUnformatted(ack);
        else
        {
            cJSON_Delete(state);
            printed = NULL;
        }
        if (printed != NULL)
        {
            int n = (int)strlen(printed);
            if (n < 160 &&
                mqtt_publish(s_client, MQTT_TOPIC_ACK, printed, (u16_t)n,
                             1, 0, NULL, NULL) != ERR_OK)
                log_printf("[ACK] publish failed cmd_id=%ld\r\n", (long)id->valueint);
            cJSON_free(printed);
        }
        cJSON_Delete(ack);
    }
    else
    {
        if (state != NULL) cJSON_Delete(state);
        if (ack != NULL) cJSON_Delete(ack);
    }
    cJSON_Delete(root);
}

/* ---------------------------- 下行数据回调 -------------------------------- */
static void mqtt_inpub_cb(void *arg, const char *topic, u32_t tot_len)
{
    (void)arg;
    s_drop_rx = tot_len >= sizeof(s_rx) || strcmp(topic, MQTT_TOPIC_CMD) != 0;
    s_rx_len = 0;
    log_printf("[MQTT] rx \"%s\"\r\n", topic);
}

static void mqtt_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags)
{
    (void)arg;

    if (s_drop_rx || len > (u16_t)(MQTT_RX_MAX - 1u - s_rx_len))
    {
        s_drop_rx = 1;
        return;
    }
    if (len > 0u)
    {
        memcpy(&s_rx[s_rx_len], data, len);
        s_rx_len = (uint16_t)(s_rx_len + len);
    }

    if ((flags & MQTT_DATA_FLAG_LAST) != 0)
    {
        s_rx[s_rx_len] = '\0';
        log_printf("[CLOUD] rx %uB: %s\r\n", (unsigned)s_rx_len, s_rx);
        mqtt_ack_command(s_rx, (int)s_rx_len);
        s_rx_len = 0;
    }
}

/* 实时与补传各允许一个 QoS1 请求。回调不操作 SPI；断开时 lwIP
 * 会直接清除请求，所以云任务也要检查连接状态。 */
typedef enum { TX_IDLE, TX_WAIT, TX_ACK, TX_FAILED } tx_state_t;
static tx_state_t s_live, s_replay;
static int s_live_len;
static uint32_t s_replay_tick;

static void publish_done(void *arg, err_t err)
{
    *(tx_state_t *)arg = (err == ERR_OK) ? TX_ACK : TX_FAILED;
}

static void cache_frame(const char *data, int len)
{
    int rc = offline_cache_push(data, len);
    if (rc != 0 || offline_cache_count() == 1u)
        log_printf("[CACHE] save rc=%d pending=%lu\r\n", rc, (unsigned long)offline_cache_count());
}

static void replay_step(uint32_t now)
{
    static const char prefix[] = "{\"replay\":true,";
    static char buf[sizeof(prefix) + 241u];
    char *json = buf + sizeof(prefix) - 2u; /* 前缀末尾覆盖原 JSON 的左花括号 */
    int len;
    if (s_replay == TX_ACK)
    {
        if (offline_cache_pop() != 0) log_printf("[CACHE] pop failed\r\n");
        else if (!offline_cache_count()) log_printf("[CACHE] drained\r\n");
        s_replay = TX_IDLE;
    }
    if (s_state != MQTT_ST_CONNECTED || s_replay == TX_FAILED) s_replay = TX_IDLE;
    if (s_state != MQTT_ST_CONNECTED || s_replay != TX_IDLE || !offline_cache_count() ||
        now - s_replay_tick < pdMS_TO_TICKS(250)) return;
    s_replay_tick = now;
    if (offline_cache_peek(json, 241, &len, NULL) != 1 || json[0] != '{') return;
    memcpy(buf, prefix, sizeof(prefix) - 1u);
    if (mqtt_publish(s_client, MQTT_TOPIC, buf, (u16_t)(len + sizeof(prefix) - 2u),
                     1, 0, publish_done, &s_replay) == ERR_OK)
        s_replay = TX_WAIT;
}

void app_mqtt_note_sync(int success)
{
    sync_ok = success;
    if (success) { sync_s = uptime_s; synced = 1; }
}

/* QoS0 非保留快照，不落盘。云任务持续累积秒数，跨 tick 回绕。 */
static void diag_step(uint32_t now)
{
    static uint32_t anchor;
    static char buf[992];
    uint32_t elapsed = (now - anchor) / configTICK_RATE_HZ;
    anchor += elapsed * configTICK_RATE_HZ;
    uptime_s += elapsed;
    if (s_state != MQTT_ST_CONNECTED || now - diag_tick < pdMS_TO_TICKS(10000)) return;
    diag_tick = now;
    sensor_msg_t m;
    uint32_t seq = 0;
    int valid = app_sensor_fetch_latest(&m, &seq, NULL) &&
                now - m.tick_ms < pdMS_TO_TICKS(3000);
    buf[0] = '{';
    int n = app_tasks_diag_json(buf+1, sizeof(buf)-1);
    if (n <= 0) return;
    ++n;
#if LWIP_STATS && MEM_STATS
    uint32_t heap_free = lwip_stats.mem.avail - lwip_stats.mem.used;
    uint32_t heap_used = (uint32_t)lwip_stats.mem.used;
    uint32_t heap_peak = (uint32_t)lwip_stats.mem.max;
    uint32_t heap_errors = (uint32_t)lwip_stats.mem.err;
#else
    uint32_t heap_free = 0u, heap_used = 0u, heap_peak = 0u, heap_errors = 0u;
#endif
#if LWIP_STATS && MEMP_STATS
    uint32_t tcp_pcb_used = (uint32_t)lwip_stats.memp[MEMP_TCP_PCB]->used;
    uint32_t tcp_pcb_peak = (uint32_t)lwip_stats.memp[MEMP_TCP_PCB]->max;
    uint32_t tcp_seg_used = (uint32_t)lwip_stats.memp[MEMP_TCP_SEG]->used;
    uint32_t tcp_seg_peak = (uint32_t)lwip_stats.memp[MEMP_TCP_SEG]->max;
#else
    uint32_t tcp_pcb_used = 0u, tcp_pcb_peak = 0u;
    uint32_t tcp_seg_used = 0u, tcp_seg_peak = 0u;
#endif
    app_sntp_stats_t ntp;
    app_sntp_get_stats(&ntp);
    int len = snprintf(buf+n, sizeof(buf)-n,
        ",\"fw\":\"%s\",\"uptime_s\":%lu,\"interval\":%u,\"cache\":%lu,"
        "\"capacity\":%lu,\"dropped\":%lu,\"reconnects\":%lu,"
        "\"sync_ok\":%d,\"sync_age_s\":%ld,\"aht20\":%d,\"bmp280\":%d,\"bh1750\":%d,"
        "\"ota_state\":%lu,\"ota_crc\":\"0x%08lX\",\"ota_seq\":%lu,"
        "\"lwip_heap\":{\"free\":%lu,\"used\":%lu,\"peak\":%lu,\"errors\":%lu},"
        "\"lwip_tcp\":{\"pcb\":%lu,\"pcb_peak\":%lu,\"seg\":%lu,\"seg_peak\":%lu},"
        "\"eth\":{\"rx\":%lu,\"tx\":%lu,\"tx_err\":%lu,\"last_st\":%lu,\"err\":%lu},"
        "\"last_disconnect\":\"%s\",\"sntp\":{\"req\":%lu,\"sent\":%lu,\"reply\":%lu,\"timeout\":%lu,"
        "\"send_err\":%lu,\"alloc_err\":%lu,\"pbuf_free\":%lu}}",
        APP_FW_VERSION, (unsigned long)uptime_s, (unsigned)app_cloud_get_pub_interval_s(),
        (unsigned long)offline_cache_count(), (unsigned long)offline_cache_capacity(),
        (unsigned long)offline_cache_dropped(), (unsigned long)(connections-1),
        sync_ok, synced ? (long)(uptime_s-sync_s) : -1L,
        valid ? m.valid : -1, valid ? m.press_valid : -1, valid ? m.lux_valid : -1,
        (unsigned long)app_ota_boot_state(), (unsigned long)app_ota_boot_crc(),
        (unsigned long)app_ota_boot_seq(),
        (unsigned long)heap_free, (unsigned long)heap_used,
        (unsigned long)heap_peak, (unsigned long)heap_errors,
        (unsigned long)tcp_pcb_used, (unsigned long)tcp_pcb_peak,
        (unsigned long)tcp_seg_used, (unsigned long)tcp_seg_peak,
        (unsigned long)g_eth_rx_cnt, (unsigned long)g_eth_tx_ok,
        (unsigned long)g_eth_tx_err, (unsigned long)g_eth_last_st,
        (unsigned long)g_eth_errcode, s_disconnect,
        (unsigned long)ntp.requests, (unsigned long)ntp.sent,
        (unsigned long)ntp.replies, (unsigned long)ntp.timeouts,
        (unsigned long)ntp.send_errors, (unsigned long)ntp.alloc_errors,
        (unsigned long)ntp.pbuf_frees);
    if (len <= 0 || (size_t)len >= sizeof(buf)-n ||
        mqtt_publish(s_client, EDGE_MQTT_DIAG_TOPIC, buf, (u16_t)(n+len), 0, 0, NULL, NULL) != ERR_OK)
        log_printf("[DIAG] skipped\r\n");
    else if (valid)
        app_ota_confirm_boot();
}

void app_mqtt_step(uint8_t link_up)
{
    uint32_t now = (uint32_t)xTaskGetTickCount();
    uint32_t interval = pdMS_TO_TICKS(app_cloud_get_pub_interval_s() * 1000u);
    uint8_t due = (now - s_last_pub_tick >= interval);

    const char *reason = NULL;
    if (!link_up) reason = "phy";
    else if (s_subscribe_failed) reason = "subscribe";
    else if (s_state != MQTT_ST_CONNECTED &&
             now - s_setup_tick >= pdMS_TO_TICKS(MQTT_SETUP_TIMEOUT_MS))
        reason = "setup_timeout";
    else if ((s_live == TX_WAIT && now - s_live_tick >= pdMS_TO_TICKS(MQTT_PUBACK_TIMEOUT_MS)) ||
             (s_replay == TX_WAIT && now - s_replay_tick >= pdMS_TO_TICKS(MQTT_PUBACK_TIMEOUT_MS)))
        reason = "puback_timeout";
    if (s_state != MQTT_ST_DISCONNECTED && reason)
    {
        mqtt_disconnect(s_client);
        backoff(reason);
    }
    if (s_live == TX_FAILED || (s_live == TX_WAIT && s_state != MQTT_ST_CONNECTED))
        cache_frame(s_json, s_live_len);
    if (s_live != TX_WAIT || s_state != MQTT_ST_CONNECTED) s_live = TX_IDLE;

    if (due)
    {
        sensor_msg_t msg;
        s_last_pub_tick = now;
        /* valid 只代表 AHT20，封包函数已独立处理每个通道的无效值。 */
        if (app_sensor_fetch_latest(&msg, &s_last_seq, NULL))
        {
            /* Never overwrite the sole in-flight frame or reuse its callback slot. */
            char pending[APP_PACK_JSON_SIZE];
            char *out = s_live == TX_WAIT ? pending : s_json;
            int len = app_pack_sensor_json(&msg, out, sizeof(s_json));
            if (len > 0)
            {
                if (s_state == MQTT_ST_CONNECTED && s_live == TX_IDLE &&
                    mqtt_publish(s_client, MQTT_TOPIC, s_json, (u16_t)len,
                                 1, 0, publish_done, &s_live) == ERR_OK)
                {
                    s_live_len = len;
                    s_live = TX_WAIT;
                    s_live_tick = now;
                }
                else cache_frame(out, len);
            }
        }
    }
    replay_step(now);
    diag_step(now);
    if (link_up && s_state == MQTT_ST_DISCONNECTED &&
        (uint32_t)(xTaskGetTickCount() - s_last_attempt_tick) >= pdMS_TO_TICKS(s_retry_ms))
        mqtt_attempt_connect();
}

uint8_t app_mqtt_is_online(void)
{
    return (uint8_t)(s_state == MQTT_ST_CONNECTED);
}

#endif /* APP_NET_ETH */
