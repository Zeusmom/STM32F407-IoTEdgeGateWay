/**
  ******************************************************************************
  * @file    app_mqtt.c
  * @brief   MQTT 业务层骨架实现（Step15b）
  *  状态机：DISCONNECTED --(5s节流重连)--> CONNECTING --(conn_cb)--> CONNECTED
  *  CONNECTED：订阅下行 topic；发布订阅模型取最新采样 → publish QoS0
  *  断线（MQTT_DISCONNECTED/CONNECT_TIMEOUT）→ 回 DISCONNECTED 重连
  *  日志降噪：状态变化才打印；发布每 10 条打 1 条。
  *  调用约束：只能在 vNetTask（跑 MX_LWIP_Process 的任务）调用。
  * ******************************************************************************
  */
#include "app_config.h"

#if APP_NET_ETH          /* 以太网通道关闭时不参与编译（当前走 ESP8266） */

#include "app_mqtt.h"
#include "lwip/apps/mqtt.h"
#include "lwip/inet.h"
#include "app_msg.h"
#include "app_pack.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* ============ 连接参数（Step13 接 OneNET 时只改这里） ============ */
#define MQTT_BROKER_IP      "192.168.0.1"     /* 本地 mosquitto；OneNET 换域名 */
#define MQTT_BROKER_PORT    1883u
#define MQTT_CLIENT_ID      "edge-gw-001"
#define MQTT_KEEPALIVE_S    30u
#define MQTT_TOPIC_POST     "edge/property/post"   /* 上行：物模型属性 */
#define MQTT_TOPIC_SET      "edge/property/set"    /* 下行：属性设置/命令 */
#define MQTT_RECONNECT_MS   5000u

/* ============================ 状态机 ============================ */
typedef enum
{
    MQTT_ST_DISCONNECTED = 0,
    MQTT_ST_CONNECTING,
    MQTT_ST_CONNECTED,
} mqtt_state_t;

static mqtt_client_t *s_client = NULL;            /* LwIP mqtt 客户端（不透明类型，堆分配） */
static mqtt_state_t  s_state = MQTT_ST_DISCONNECTED;
static uint32_t      s_last_attempt_tick = 0;     /* 上次发起连接时刻（ms） */
static uint32_t      s_mqtt_last_seq = 0;         /* 发布消费者序号 */
static uint32_t      s_pub_cnt = 0;
static char          s_json[APP_PACK_JSON_SIZE];  /* 发布缓冲（静态，不占栈） */

/* 前向声明 */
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
    ci.keep_alive = MQTT_KEEPALIVE_S;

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
                   MQTT_BROKER_IP, MQTT_BROKER_PORT, MQTT_CLIENT_ID);
    }
    else
    {
        /* 立即失败（pbuf/pcb 不足等）：状态不变，5s 后重试 */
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
        log_printf("[MQTT] connected\r\n");

        /* 注册下行数据处理，再订阅下行 topic（QoS1） */
        mqtt_set_inpub_callback(client, mqtt_inpub_cb, mqtt_data_cb, NULL);
        err_t err = mqtt_subscribe(client, MQTT_TOPIC_SET, 1, mqtt_sub_req_cb, NULL);
        if (err != ERR_OK)
        {
            log_printf("[MQTT] subscribe send failed err=%d\r\n", (int)err);
        }
    }
    else /* MQTT_CONNECT_DISCONNECTED / MQTT_CONNECT_TIMEOUT / 被 broker 拒绝 */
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
        log_printf("[MQTT] subscribed \"%s\" (qos1)\r\n", MQTT_TOPIC_SET);
    }
    else
    {
        log_printf("[MQTT] subscribe nacked err=%d\r\n", (int)err);
    }
}

/* ---------------------------- 下行数据回调（骨架：回显） ------------------- */
static void mqtt_inpub_cb(void *arg, const char *topic, u32_t tot_len)
{
    (void)arg;
    log_printf("[MQTT] rx topic \"%s\" (%lu B)\r\n", topic, (unsigned long)tot_len);
}

static void mqtt_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags)
{
    (void)arg;
    /* 骨架：直接回显。Step16+ 在此解析命令（改采样周期/阈值等）
     * 注意：本回调运行在 vNetTask 上下文，勿阻塞、勿直接调 lv_* */
    if ((flags & MQTT_DATA_FLAG_LAST) != 0)
    {
        log_printf("[MQTT] rx payload: %.*s\r\n", (int)len, (const char *)data);
    }
}

/* ---------------------------- 状态机 tick --------------------------------- */
void app_mqtt_step(void)
{
    switch (s_state)
    {
        case MQTT_ST_DISCONNECTED:
        {
            /* 重连节流：距上次尝试超过 5s 才发起（broker 不在线时不刷屏） */
            uint32_t now = (uint32_t)xTaskGetTickCount();
            if ((now - s_last_attempt_tick) >= MQTT_RECONNECT_MS)
            {
                mqtt_attempt_connect();
            }
            break;
        }

        case MQTT_ST_CONNECTING:
            /* 等 conn_cb 回调（MQTT_CONNECT_TIMEOUT 默认 10s 后回调超时） */
            break;

        case MQTT_ST_CONNECTED:
        {
            /* 发布订阅模型取最新采样，有新值才发（与 UDP/GUI 各自独立） */
            sensor_msg_t msg;
            if (app_sensor_fetch_latest(&msg, &s_mqtt_last_seq, NULL) && msg.valid)
            {
                int len = app_pack_sensor_json(&msg, s_json, sizeof(s_json));
                if (len > 0)
                {
                    err_t err = mqtt_publish(s_client, MQTT_TOPIC_POST,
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
            break;
        }

        default:
            s_state = MQTT_ST_DISCONNECTED;
            break;
    }
}

#endif /* APP_NET_ETH */
