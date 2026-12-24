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
#include "app_cloud.h"
#include "lwip/apps/mqtt.h"
#include "lwip/inet.h"
#include "app_msg.h"
#include "app_pack.h"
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
static uint32_t            s_pub_cnt = 0;
static uint32_t            s_last_seq = 0;
static char                s_json[APP_PACK_JSON_SIZE];
static char                s_rx[MQTT_RX_MAX];
static uint16_t            s_rx_len = 0;

static void mqtt_conn_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status);
static void mqtt_inpub_cb(void *arg, const char *topic, u32_t tot_len);
static void mqtt_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags);
static void mqtt_sub_req_cb(void *arg, err_t err);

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
        app_cloud_handle_payload(s_rx, (int)s_rx_len);
        s_rx_len = 0;
    }
}

/* ---------------------------- 状态机 tick --------------------------------- */
void app_mqtt_step(void)
{
    switch (s_state)
    {
        case MQTT_ST_DISCONNECTED:
        {
            /* 重连节流：broker 不在线时不刷屏 */
            uint32_t now = (uint32_t)xTaskGetTickCount();
            if ((now - s_last_attempt_tick) >= MQTT_RECONNECT_MS)
            {
                mqtt_attempt_connect();
            }
            break;
        }

        case MQTT_ST_CONNECTING:
            /* 等 conn_cb（MQTT_CONNECT_TIMEOUT 默认 10s 后回调超时） */
            break;

        case MQTT_ST_CONNECTED:
        {
            /* 上报节拍由 app_cloud 的周期统一管理（GUI / 云端 interval 改的是同一个值），
             * 到点取最新快照发一帧；没有新采样就跳过但节拍照常推进。 */
            uint32_t now = (uint32_t)xTaskGetTickCount();
            uint32_t interval_ms = app_cloud_get_pub_interval_s() * 1000u;

            if ((now - s_last_pub_tick) >= interval_ms)
            {
                sensor_msg_t msg;
                s_last_pub_tick = now;

                if (app_sensor_fetch_latest(&msg, &s_last_seq, NULL) && msg.valid)
                {
                    int len = app_pack_sensor_json(&msg, s_json, sizeof(s_json));
                    if (len > 0)
                    {
                        err_t err = mqtt_publish(s_client, MQTT_TOPIC,
                                                 s_json, (u16_t)len,
                                                 0 /* QoS0 */, 0 /* retain */,
                                                 NULL, NULL);
                        if (err == ERR_OK)
                        {
                            s_pub_cnt++;
                            if ((s_pub_cnt % 10u) == 1u)
                            {
                                log_printf("[MQTT] pub #%lu: %s\r\n",
                                           (unsigned long)s_pub_cnt, s_json);
                            }
                        }
                        else
                        {
                            log_printf("[MQTT] publish err=%d\r\n", (int)err);
                        }
                    }
                }
            }
            break;
        }

        default:
            s_state = MQTT_ST_DISCONNECTED;
            break;
    }
}

uint8_t app_mqtt_is_online(void)
{
    return (uint8_t)(s_state == MQTT_ST_CONNECTED);
}

#endif /* APP_NET_ETH */
