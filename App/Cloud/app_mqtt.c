/**
  ******************************************************************************
  * @file    app_mqtt.c
  * @brief   以太网（LwIP raw API / NO_SYS=1）MQTT 客户端
  *
  *  状态机：DISCONNECTED --(5s 节流重连)--> CONNECTING --(conn_cb)--> CONNECTED
  *  CONNECTED：订阅基础主题；按 app_cloud 的周期（1~300s）上报；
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
#include "lwip/apps/mqtt.h"
#include "lwip/inet.h"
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
#define MQTT_RECONNECT_MS   5000u
#define MQTT_RX_MAX         160u                 /* 下行命令缓冲（interval/led/beep） */

/* ============================ 状态机 ============================ */
typedef enum
{
    MQTT_ST_DISCONNECTED = 0,
    MQTT_ST_CONNECTING,
    MQTT_ST_CONNECTED,
} mqtt_state_t;

static mqtt_client_t      *s_client = NULL;
static volatile mqtt_state_t s_state = MQTT_ST_DISCONNECTED;
static uint32_t            s_last_attempt_tick = 0;
static uint32_t            s_last_pub_tick = 0;
static uint32_t            s_last_seq = 0;
static char                s_json[APP_PACK_JSON_SIZE];
static char                s_rx[MQTT_RX_MAX];
static uint16_t            s_rx_len = 0;
static uint32_t connections, diag_tick, uptime_s, sync_s;
static int sync_ok = -1, synced;

static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status);
static void mqtt_inpub_cb(void *arg, const char *topic, u32_t tot_len);
static void mqtt_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags);
static void mqtt_sub_req_cb(void *arg, err_t err);
static void mqtt_ack_command(const char *payload, int len);

/* ---------------------------- 发起连接 ------------------------------------ */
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
        log_printf("[MQTT] bad broker ip\r\n");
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
        log_printf("[MQTT] client alloc FAILED, retry in %us\r\n", MQTT_RECONNECT_MS / 1000u);
        s_last_attempt_tick = (uint32_t)xTaskGetTickCount();
        return;
    }

    err_t err = mqtt_client_connect(s_client, &broker, MQTT_BROKER_PORT,
                                    mqtt_conn_cb, NULL, &ci);
    s_last_attempt_tick = (uint32_t)xTaskGetTickCount();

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
        log_printf("[MQTT] connect failed err=%d, retry in %us\r\n",
                   (int)err, MQTT_RECONNECT_MS / 1000u);
    }
}

/* ---------------------------- 连接结果回调 -------------------------------- */
static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status)
{
    (void)arg;
    if (status == MQTT_CONNECT_ACCEPTED)
    {
        s_state = MQTT_ST_CONNECTED;
        ++connections;
        diag_tick = xTaskGetTickCount() - pdMS_TO_TICKS(10000);
        s_rx_len = 0;
        log_printf("[MQTT] connected\r\n");

        /* 注册下行数据处理，再订阅命令主题（QoS0，避免保留重传状态） */
        mqtt_set_inpub_callback(client, mqtt_inpub_cb, mqtt_data_cb, NULL);
        err_t err = mqtt_subscribe(client, MQTT_TOPIC_CMD, 0, mqtt_sub_req_cb, NULL);
        if (err != ERR_OK)
        {
            log_printf("[MQTT] subscribe send failed err=%d\r\n", (int)err);
        }
    }
    else
    {
        if (s_state != MQTT_ST_DISCONNECTED)
        {
            s_state = MQTT_ST_DISCONNECTED;
            log_printf("[MQTT] disconnected (status=%d), retry in %us\r\n",
                       (int)status, MQTT_RECONNECT_MS / 1000u);
        }
    }
}

/* ---------------------------- 订阅结果回调 -------------------------------- */
static void mqtt_sub_req_cb(void *arg, err_t err)
{
    (void)arg;
    if (err == ERR_OK)
    {
        log_printf("[MQTT] subscribed \"%s\"\r\n", MQTT_TOPIC_CMD);
    }
    else
    {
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
        return; /* 老命令仍执行，但没有 cmd_id 就没有 ACK */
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
        cJSON_AddItemToObject(ack, "state", state);
        printed = cJSON_PrintUnformatted(ack);
        if (printed != NULL)
        {
            int n = (int)strlen(printed);
            if (n < 160 &&
                mqtt_publish(s_client, MQTT_TOPIC_ACK, printed, (u16_t)n,
                             1, 0, NULL, NULL) != ERR_OK)
                log_printf("[ACK] publish failed cmd_id=%ld\r\n", (long)id->valueint);
            cJSON_free(printed);
        }
        else cJSON_Delete(state);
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
    (void)tot_len;
    s_rx_len = 0;
    log_printf("[MQTT] rx \"%s\"\r\n", topic);
}

static void mqtt_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags)
{
    (void)arg;

    if (len > (u16_t)(MQTT_RX_MAX - 1u - s_rx_len))
    {
        len = (u16_t)(MQTT_RX_MAX - 1u - s_rx_len);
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

static void cache_live(void)
{
    int rc = offline_cache_push(s_json, s_live_len);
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
    static char buf[640];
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
    int len = snprintf(buf+n, sizeof(buf)-n,
        ",\"fw\":\"%s\",\"uptime_s\":%lu,\"interval\":%u,\"cache\":%lu,"
        "\"capacity\":%lu,\"dropped\":%lu,\"reconnects\":%lu,"
        "\"sync_ok\":%d,\"sync_age_s\":%ld,\"aht20\":%d,\"bmp280\":%d,\"bh1750\":%d,"
        "\"ota_state\":%lu,\"ota_crc\":\"0x%08lX\",\"ota_seq\":%lu}",
        APP_FW_VERSION, (unsigned long)uptime_s, (unsigned)app_cloud_get_pub_interval_s(),
        (unsigned long)offline_cache_count(), (unsigned long)offline_cache_capacity(),
        (unsigned long)offline_cache_dropped(), (unsigned long)(connections-1),
        sync_ok, synced ? (long)(uptime_s-sync_s) : -1L,
        valid ? m.valid : -1, valid ? m.press_valid : -1, valid ? m.lux_valid : -1,
        (unsigned long)app_ota_boot_state(), (unsigned long)app_ota_boot_crc(),
        (unsigned long)app_ota_boot_seq());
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

    /* PHY 掉线或上一实时帧跨周期未确认：先清旧会话，避免迟到的 ACK
     * 被算到下一帧，再把未确认帧落盘。 */
    if (s_state != MQTT_ST_DISCONNECTED && (!link_up || (due && s_live == TX_WAIT)))
    {
        mqtt_disconnect(s_client);
        s_state = MQTT_ST_DISCONNECTED;
    }
    if (s_live == TX_FAILED || (s_live == TX_WAIT && s_state != MQTT_ST_CONNECTED))
        cache_live();
    if (s_live != TX_WAIT || s_state != MQTT_ST_CONNECTED) s_live = TX_IDLE;

    if (due)
    {
        sensor_msg_t msg;
        s_last_pub_tick = now;
        /* valid 只代表 AHT20，封包函数已独立处理每个通道的无效值。 */
        if (app_sensor_fetch_latest(&msg, &s_last_seq, NULL))
        {
            s_live_len = app_pack_sensor_json(&msg, s_json, sizeof(s_json));
            if (s_live_len > 0)
            {
                if (s_state == MQTT_ST_CONNECTED &&
                    mqtt_publish(s_client, MQTT_TOPIC, s_json, (u16_t)s_live_len,
                                 1, 0, publish_done, &s_live) == ERR_OK)
                    s_live = TX_WAIT;
                else cache_live();
            }
        }
    }
    replay_step(now);
    diag_step(now);
    if (link_up && s_state == MQTT_ST_DISCONNECTED &&
        now - s_last_attempt_tick >= pdMS_TO_TICKS(MQTT_RECONNECT_MS))
        mqtt_attempt_connect();
}

uint8_t app_mqtt_is_online(void)
{
    return (uint8_t)(s_state == MQTT_ST_CONNECTED);
}

#endif /* APP_NET_ETH */
