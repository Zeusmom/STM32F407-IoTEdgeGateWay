/**
  ******************************************************************************
  * @file    eth_mqtt.c
  * @brief   以太网 MQTT 会话建立、断线重连和消息分发
  *
  *  - 连接被接受后再订阅命令主题，订阅成功才允许业务层发布报文。
  *  - 接收回调按总长度拼接分片，只把主题匹配且长度完整的命令交给队列。
  *  - 建链超时、链路断开或发布确认超时都会进入退避重连流程。
  ******************************************************************************
  */
#include "app_config.h"
#include "eth_mqtt.h"
#include "command.h"
#include "bsp_log.h"
#include "lwip/inet.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define MQTT_CLIENT_ID "stm32-edgegw-eth"
#define MQTT_SETUP_TIMEOUT_MS 15000u
#define MQTT_RX_MAX CLOUD_COMMAND_MAX_PAYLOAD

static mqtt_client_t *s_client;
static volatile eth_mqtt_state_t s_state;
static uint32_t s_last_attempt;
static uint32_t s_setup_tick;
static uint32_t s_retry_ms;
static uint32_t s_connections;
static const char *s_disconnect_reason = "none";
static uint8_t s_subscribe_failed;
static uint8_t s_drop_payload;
static uint16_t s_rx_length;
static uint32_t s_rx_expected;
static char s_rx[MQTT_RX_MAX];

static void connection_result(mqtt_client_t *client, void *arg,
                              mqtt_connection_status_t status);
static void incoming_start(void *arg, const char *topic, u32_t total_length);
static void incoming_data(void *arg, const u8_t *data, u16_t length, u8_t flags);
static void subscribe_result(void *arg, err_t error);

static void enter_backoff(const char *reason)
{
    s_disconnect_reason = reason;
    s_state = ETH_MQTT_DISCONNECTED;
    s_subscribe_failed = 0u;
    s_drop_payload = 1u;
    s_last_attempt = xTaskGetTickCount();
    /* 失败后从一秒开始逐次加倍，最长等待三十秒，避免服务器离线时频繁建链。 */
    s_retry_ms = s_retry_ms == 0u ? 1000u :
                 (s_retry_ms >= 16000u ? 30000u : s_retry_ms * 2u);
    LOG_WARN("[MQTT] %s, retry in %lu ms\r\n",
               reason, (unsigned long)s_retry_ms);
}

static void attempt_connect(void)
{
    struct mqtt_connect_client_info_t info;
    ip4_addr_t broker;
    memset(&info, 0, sizeof(info));
    info.client_id = MQTT_CLIENT_ID;
    info.keep_alive = CLOUD_KEEPALIVE_S;
#if defined(EDGE_MQTT_USER) && defined(EDGE_MQTT_PASS)
    info.client_user = EDGE_MQTT_USER;
    info.client_pass = EDGE_MQTT_PASS;
#endif

    if (ip4addr_aton(EDGE_MQTT_HOST, &broker) == 0)
    {
        enter_backoff("bad_ip");
        return;
    }
    if (s_client != NULL)
    {
        mqtt_client_free(s_client);
        s_client = NULL;
    }
    s_client = mqtt_client_new();
    if (s_client == NULL)
    {
        enter_backoff("alloc");
        return;
    }

    err_t error = mqtt_client_connect(s_client, &broker, EDGE_MQTT_PORT,
                                      connection_result, NULL, &info);
    if (error != ERR_OK)
    {
        mqtt_client_free(s_client);
        s_client = NULL;
        LOG_WARN("[MQTT] connect err=%d\r\n", (int)error);
        enter_backoff("connect");
        return;
    }
    s_setup_tick = xTaskGetTickCount();
    s_state = ETH_MQTT_CONNECTING;
    LOG_DEBUG("[MQTT] connecting %s:%u (id=%s)...\r\n",
               EDGE_MQTT_HOST, (unsigned)EDGE_MQTT_PORT, MQTT_CLIENT_ID);
}

static void connection_result(mqtt_client_t *client, void *arg,
                              mqtt_connection_status_t status)
{
    (void)arg;
    if (client != s_client) return;
    if (status != MQTT_CONNECT_ACCEPTED)
    {
        if (s_state != ETH_MQTT_DISCONNECTED)
        {
            LOG_WARN("[MQTT] status=%d\r\n", (int)status);
            enter_backoff("transport");
        }
        return;
    }

    if (s_state != ETH_MQTT_CONNECTING) return;
    s_state = ETH_MQTT_SUBSCRIBING;
    ++s_connections;
    mqtt_set_inpub_callback(client, incoming_start, incoming_data, NULL);
    err_t error = mqtt_subscribe(client, EDGE_MQTT_CMD_TOPIC, 0,
                                 subscribe_result, client);
    if (error != ERR_OK)
    {
        s_subscribe_failed = 1u;
        LOG_WARN("[MQTT] subscribe send failed err=%d\r\n", (int)error);
    }
}

static void subscribe_result(void *arg, err_t error)
{
    /* 回调可能晚于会话状态变化，只有当前客户端仍在等待订阅结果时才能转为在线。 */
    if (arg != s_client || s_state != ETH_MQTT_SUBSCRIBING) return;
    if (error != ERR_OK)
    {
        s_subscribe_failed = 1u;
        LOG_WARN("[MQTT] subscribe rejected err=%d\r\n", (int)error);
        return;
    }

    s_retry_ms = 0u;
    s_state = ETH_MQTT_ONLINE;
    LOG_INFO("[MQTT] subscribed \"%s\"\r\n", EDGE_MQTT_CMD_TOPIC);
}

static void incoming_start(void *arg, const char *topic, u32_t total_length)
{
    (void)arg;
    s_rx_length = 0u;
    s_rx_expected = total_length;
    s_drop_payload = (uint8_t)(topic == NULL ||
        strcmp(topic, EDGE_MQTT_CMD_TOPIC) != 0 ||
        total_length == 0u || total_length >= sizeof(s_rx));
}

static void incoming_data(void *arg, const u8_t *data, u16_t length, u8_t flags)
{
    (void)arg;
    if (!s_drop_payload &&
        length <= (u16_t)(sizeof(s_rx) - 1u - s_rx_length))
    {
        if (length != 0u)
        {
            memcpy(&s_rx[s_rx_length], data, length);
            s_rx_length = (uint16_t)(s_rx_length + length);
        }
    }
    else
    {
        s_drop_payload = 1u;
    }

    /* 收到末片仍要核对总长度，不能把截断的报文作为独立命令执行。 */
    if ((flags & MQTT_DATA_FLAG_LAST) != 0u)
    {
        if (!s_drop_payload && s_rx_length == s_rx_expected)
        {
            if (command_enqueue(s_rx, s_rx_length) != 0)
                LOG_WARN("[CMD] enqueue failed\r\n");
        }
        else
        {
            LOG_WARN("[MQTT] command rejected: topic or payload size\r\n");
        }
        s_rx_length = 0u;
        s_drop_payload = 1u;
    }
}

void eth_mqtt_step(uint8_t link_up, int puback_timeout)
{
    uint32_t now = xTaskGetTickCount();
    if (s_state == ETH_MQTT_DISCONNECTED)
    {
        if (link_up && now - s_last_attempt >= pdMS_TO_TICKS(s_retry_ms))
            attempt_connect();
        return;
    }

    const char *reason = NULL;
    if (!link_up) reason = "phy";
    else if (s_subscribe_failed) reason = "subscribe";
    else if (s_state != ETH_MQTT_ONLINE &&
             now - s_setup_tick >= pdMS_TO_TICKS(MQTT_SETUP_TIMEOUT_MS))
        reason = "setup_timeout";
    else if (s_state == ETH_MQTT_ONLINE && puback_timeout) reason = "puback_timeout";

    if (reason != NULL)
    {
        enter_backoff(reason);
        if (s_client != NULL) mqtt_disconnect(s_client);
    }
}

eth_mqtt_state_t eth_mqtt_state(void)
{
    return s_state;
}

const char *eth_mqtt_last_disconnect(void)
{
    return s_disconnect_reason;
}

uint32_t eth_mqtt_reconnects(void)
{
    return s_connections > 0u ? s_connections - 1u : 0u;
}

int eth_mqtt_publish_property(const char *payload, uint16_t length,
                              mqtt_request_cb_t callback, void *arg)
{
    if (s_state != ETH_MQTT_ONLINE) return -1;
    return mqtt_publish(s_client, EDGE_MQTT_TOPIC, payload, length,
                        1, 0, callback, arg) == ERR_OK ? 0 : -1;
}

int eth_mqtt_publish_diag(const char *payload, uint16_t length)
{
    if (s_state != ETH_MQTT_ONLINE) return -1;
    return mqtt_publish(s_client, EDGE_MQTT_DIAG_TOPIC, payload, length,
                        0, 0, NULL, NULL) == ERR_OK ? 0 : -1;
}

int eth_mqtt_publish_ack(const char *payload, uint16_t length)
{
    if (s_state != ETH_MQTT_ONLINE) return -1;
    return mqtt_publish(s_client, EDGE_MQTT_ACK_TOPIC, payload, length,
                        1, 0, NULL, NULL) == ERR_OK ? 0 : -1;
}
