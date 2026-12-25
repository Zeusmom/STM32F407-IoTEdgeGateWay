/**
  ******************************************************************************
  * @file    app_cloud.c
  * @brief   ESP8266 WiFi 上云任务（AT + 手搓 MQTT，普通模式非透传）
  *
  *  状态机：
  *    PROBE -> WIFI -> TCP -> MQTT_CONN -> SUB -> ONLINE
  *    任一环节失败 -> BACKOFF(5s) -> PROBE（连续 3 次失败 AT+RST）
  *
  *  与原有业务层的衔接：
  *    - 采集侧仍走 app_sensor_publish 的发布/订阅快照
  *    - 上报载荷仍由 app_pack_sensor_json 生成（cJSON 传感器 JSON）
  *    - topic 与 Step15b 完全一致，PC 上的 mosquitto_sub/pub 命令不用改
  ******************************************************************************
  */
#include "app_cloud.h"

extern void probe_inc(uint32_t idx);
#include "app_config.h"
#include "bsp_esp8266.h"
#include "bsp_uart.h"
#include "app_msg.h"
#include "app_pack.h"
#include "app_time.h"
#include "app_offline.h"
#include "app_ota.h"
#include "app_sntp.h"
#include "app_tasks.h"
#include "bsp_gpio.h"
#include "bsp_i2c_at24c02.h"
#include "cJSON.h"
#include "FreeRTOS.h"
#include "task.h"

#if APP_NET_ETH
#include "lwip.h"          /* MX_LWIP_Init / MX_LWIP_Process */
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "app_mqtt.h"      /* LwIP MQTT 客户端（raw API） */

/* ethernetif.c 里的收发计数（诊断用） */
extern struct netif gnetif;          /* 定义在 LWIP/App/lwip.c（lwip.h 未导出） */
extern volatile uint32_t g_eth_tx_err;
extern volatile uint32_t g_eth_last_st;
extern volatile uint32_t g_eth_errcode;
#endif
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define CLOUD_PKT_MAX   384

typedef enum
{
    ST_PROBE = 0,
    ST_WIFI,
    ST_NTP,
    ST_TCP,
    ST_MQTT,
    ST_SUB,
    ST_ONLINE,
    ST_BACKOFF,
} cloud_state_t;

static volatile cloud_state_t s_state = ST_PROBE;
static uint32_t s_next_tick = 0;
static uint32_t s_fail_cnt = 0;

static uint32_t s_last_pub_seq = 0;
static uint32_t s_pub_cnt = 0;
static uint32_t s_last_pub_ms = 0;
static uint32_t s_last_cache_ms = 0;
static volatile uint32_t s_pub_ms = CLOUD_PUB_MS_DEFAULT;  /* 下行 interval 命令 / GUI 可修改 */
static uint32_t s_last_ping = 0;
static uint8_t  s_pong = 0;

/* ======================= 云端档位（GUI 切换 + AT24C02 保存） ============== */
typedef struct
{
    const char *host;
    uint16_t    port;
    const char *client_id;
    const char *topic;
} cloud_profile_def_t;

static const cloud_profile_def_t k_profiles[APP_CLOUD_PROFILE_NUM] =
{
    { EDGE_MQTT_HOST,  EDGE_MQTT_PORT,  EDGE_MQTT_CLIENT,  EDGE_MQTT_TOPIC  },
    { CLOUD_MQTT_HOST, CLOUD_MQTT_PORT, CLOUD_MQTT_CLIENT, CLOUD_MQTT_TOPIC },
};

static const char *const k_profile_name[APP_CLOUD_PROFILE_NUM] = { "RK3568", "巴法云" };

/* AT24C02 布局：0x00~0x07 上电自检区，0x20~0x3D 触摸校准，0x40 起空闲 */
#define CLOUD_CFG_EE_ADDR   0x40u
#define CLOUD_CFG_MAGIC0    0x45u    /* 'E' */
#define CLOUD_CFG_MAGIC1    0x47u    /* 'G' */
#define CLOUD_CFG_SIZE      8u

static volatile uint8_t s_profile = CLOUD_PROFILE_DEFAULT;
static volatile uint8_t s_reconnect_req = 0u;   /* 切档后请求重连 */
static volatile uint8_t s_save_req = 0u;        /* 由云任务落盘，避免 GUI 里写 EEPROM */

static uint8_t cloud_cfg_sum(const uint8_t *b, uint8_t n)
{
    uint8_t s = 0x5Au;
    for (uint8_t i = 0; i < n; i++)
    {
        s = (uint8_t)(s + b[i]);
    }
    return s;
}

/* 只在云任务里调用（EEPROM 页写约 5ms） */
static void cloud_cfg_save(void)
{
    uint8_t b[CLOUD_CFG_SIZE];
    uint32_t sec = s_pub_ms / 1000u;

    b[0] = CLOUD_CFG_MAGIC0;
    b[1] = CLOUD_CFG_MAGIC1;
    b[2] = (uint8_t)s_profile;
    b[3] = (uint8_t)(sec & 0xFFu);
    b[4] = (uint8_t)((sec >> 8) & 0xFFu);
    b[5] = 0u;
    b[6] = 0u;
    b[7] = cloud_cfg_sum(b, 7u);
    (void)at24c02_write(CLOUD_CFG_EE_ADDR, b, sizeof(b));
}

void app_cloud_cfg_init(void)
{
    uint8_t b[CLOUD_CFG_SIZE];
    uint32_t sec;

    if (at24c02_read(CLOUD_CFG_EE_ADDR, b, sizeof(b)) != AT24C02_OK)
    {
        return;
    }
    if (b[0] != CLOUD_CFG_MAGIC0 || b[1] != CLOUD_CFG_MAGIC1 || b[7] != cloud_cfg_sum(b, 7u))
    {
        return;   /* 首次上电或参数损坏：用编译默认值 */
    }
    if (b[2] >= APP_CLOUD_PROFILE_NUM)
    {
        return;
    }
    sec = (uint32_t)b[3] | ((uint32_t)b[4] << 8);
    if (sec < CLOUD_PUB_MIN_S || sec > CLOUD_PUB_MAX_S)
    {
        return;
    }

    s_profile = b[2];
    s_pub_ms = sec * 1000u;
    log_printf("[CFG] profile=%s interval=%lus\r\n",
               k_profile_name[s_profile], (unsigned long)sec);
}

uint8_t app_cloud_get_profile(void)
{
    return s_profile;
}

void app_cloud_set_profile(uint8_t profile)
{
#if APP_NET_ETH
    /* 以太网版只有一条通路（RK3568 网口A），档位切换无意义 */
    (void)profile;
    log_printf("[CFG] eth build: profile fixed to RK3568\r\n");
    return;
#else
    if (profile >= APP_CLOUD_PROFILE_NUM || profile == s_profile)
    {
        return;
    }
    s_profile = profile;
    s_reconnect_req = 1u;   /* 由云任务关 socket 重连 */
    s_save_req = 1u;
    log_printf("[CFG] switch to %s\r\n", k_profile_name[profile]);
#endif
}

const char *app_cloud_profile_name(uint8_t profile)
{
    return (profile < APP_CLOUD_PROFILE_NUM) ? k_profile_name[profile] : "--";
}

const char *app_cloud_profile_host(uint8_t profile)
{
    return (profile < APP_CLOUD_PROFILE_NUM) ? k_profiles[profile].host : "--";
}

static char     s_json[APP_PACK_JSON_SIZE];
static uint8_t  s_pkt[CLOUD_PKT_MAX];
static char     s_ip[20];

static uint32_t now_ms(void)
{
    return (uint32_t)xTaskGetTickCount();
}

uint32_t app_cloud_get_pub_interval_s(void)
{
    return s_pub_ms / 1000u;
}

void app_cloud_set_pub_interval_s(uint32_t sec)
{
    if (sec < CLOUD_PUB_MIN_S) { sec = CLOUD_PUB_MIN_S; }
    if (sec > CLOUD_PUB_MAX_S) { sec = CLOUD_PUB_MAX_S; }
    s_pub_ms = sec * 1000u;
    s_save_req = 1u;        /* 由云任务写 EEPROM，GUI 侧不阻塞 */
}

/* ============================ MQTT 组包 =============================== */

static int mqtt_rem_encode(uint8_t *p, uint32_t rem)
{
    int n = 0;
    do
    {
        uint8_t b = (uint8_t)(rem % 128u);
        rem /= 128u;
        if (rem > 0u) b |= 0x80u;
        p[n++] = b;
    } while (rem > 0u);
    return n;
}

/* CONNECT（MQTT 3.1.1，clean session，无用户名密码） */
static int mqtt_build_connect(uint8_t *buf, int cap)
{
    const char *cid = k_profiles[s_profile].client_id;
    int idlen = (int)strlen(cid);
    uint32_t rem = 10u + 2u + (uint32_t)idlen;
    int pos = 0;

    if (cap < (int)(2u + rem)) return -1;

    buf[pos++] = 0x10;
    pos += mqtt_rem_encode(&buf[pos], rem);

    buf[pos++] = 0x00;
    buf[pos++] = 0x04;
    memcpy(&buf[pos], "MQTT", 4); pos += 4;
    buf[pos++] = 0x04;                                  /* 协议级别 3.1.1 */
    buf[pos++] = 0x02;                                  /* clean session */
    buf[pos++] = (uint8_t)((CLOUD_KEEPALIVE_S >> 8) & 0xFFu);
    buf[pos++] = (uint8_t)(CLOUD_KEEPALIVE_S & 0xFFu);

    buf[pos++] = 0x00;
    buf[pos++] = (uint8_t)idlen;
    memcpy(&buf[pos], cid, (size_t)idlen); pos += idlen;

    return pos;
}

/* SUBSCRIBE（QoS0） */
static int mqtt_build_subscribe(uint8_t *buf, int cap, const char *topic)
{
    int tl = (int)strlen(topic);
    uint32_t rem = 2u + 2u + (uint32_t)tl + 1u;
    int pos = 0;

    if (cap < (int)(2u + rem)) return -1;

    buf[pos++] = 0x82;
    pos += mqtt_rem_encode(&buf[pos], rem);
    buf[pos++] = 0x00;
    buf[pos++] = 0x01;                                  /* packet id */
    buf[pos++] = 0x00;
    buf[pos++] = (uint8_t)tl;
    memcpy(&buf[pos], topic, (size_t)tl); pos += tl;
    buf[pos++] = 0x00;                                  /* requested QoS0 */

    return pos;
}

/* PUBLISH（QoS0） */
static int mqtt_build_publish(uint8_t *buf, int cap, const char *topic,
                              const char *payload, int plen)
{
    int tl = (int)strlen(topic);
    uint32_t rem = 2u + (uint32_t)tl + (uint32_t)plen;
    int pos = 0;

    if (cap < (int)(2u + rem)) return -1;

    buf[pos++] = 0x30;
    pos += mqtt_rem_encode(&buf[pos], rem);
    buf[pos++] = 0x00;
    buf[pos++] = (uint8_t)tl;
    memcpy(&buf[pos], topic, (size_t)tl); pos += tl;
    memcpy(&buf[pos], payload, (size_t)plen); pos += plen;

    return pos;
}

/* 读一个完整 MQTT 包（固定头 + 变长长度 + 载荷）。
 * 一旦开始读就必须读完，半包超时返回负值（调用方按断链处理）。 */
static int mqtt_read_packet(uint8_t *buf, int cap, uint32_t timeout_ms)
{
    uint32_t start = now_ms();
    uint32_t rem = 0, mul = 1;
    uint8_t  b;
    int      n = 0;
    int      cnt = 0;

    while (esp_mqtt_read(&b) == 0)
    {
        if ((now_ms() - start) > timeout_ms) return -1;
        esp_process();
        vTaskDelay(1);
    }
    buf[n++] = b;

    do
    {
        while (esp_mqtt_read(&b) == 0)
        {
            if ((now_ms() - start) > timeout_ms) return -2;
            esp_process();
            vTaskDelay(1);
        }
        if (n < cap) buf[n++] = b;
        rem += (uint32_t)(b & 0x7Fu) * mul;
        mul *= 128u;
        cnt++;
        if (cnt > 4) return -3;
    } while ((b & 0x80u) != 0u);

    while (rem > 0u)
    {
        while (esp_mqtt_read(&b) == 0)
        {
            if ((now_ms() - start) > timeout_ms) return -4;
            esp_process();
            vTaskDelay(1);
        }
        if (n < cap) buf[n++] = b;
        rem--;
    }

    return n;
}

/* 判断下行 val 是否表示“开” */
static int cmd_val_on(const cJSON *val)
{
    if (val == NULL) return 0;
    if (cJSON_IsNumber(val)) return (val->valueint != 0);
    if (cJSON_IsBool(val))   return cJSON_IsTrue(val);
    if (cJSON_IsString(val))
    {
        return (strcmp(val->valuestring, "on") == 0 ||
                strcmp(val->valuestring, "1") == 0);
    }
    return 0;
}

/* 兼容巴法云控制台的转义格式："{\"\"cmd\"\":...}" → {"cmd":...} */
static void cloud_cmd_unescape(char *s)
{
    size_t n = strlen(s);
    char *p;

    if (n >= 2u && s[0] == '"' && s[n - 1u] == '"')
    {
        memmove(s, s + 1, n - 2u);
        s[n - 2u] = '\0';
    }
    p = s;
    while ((p = strstr(p, "\"\"")) != NULL)
    {
        *p = '"';
        memmove(p + 1, p + 2, strlen(p + 2) + 1u);
    }
}

/* 下行命令：
 *   {"cmd":"led","val":1}        LED0 开/关
 *   {"cmd":"beep","val":1}       蜂鸣器响 200ms
 *   {"cmd":"interval","val":30}  上报周期改为 30s（限制 10~300s）
 *   纯文本 "on" / "off"          直接控制 LED0
 */
static void cloud_handle_cmd(const char *payload, int len)
{
    char buf[160];
    cJSON *root;
    cJSON *cmd;
    cJSON *val;

    if (len <= 0) return;
    if (len >= (int)sizeof(buf)) len = (int)sizeof(buf) - 1;
    memcpy(buf, payload, (size_t)len);
    buf[len] = '\0';

    root = cJSON_Parse(buf);
    if (root == NULL)
    {
        /* 巴法云控制台会把 JSON 再包一层引号并双写内部引号 */
        cloud_cmd_unescape(buf);
        root = cJSON_Parse(buf);
    }
    if (root == NULL)
    {
        if (strcmp(buf, "on") == 0)       { LED0_ON();  log_printf("[CMD] led=1\r\n"); }
        else if (strcmp(buf, "off") == 0) { LED0_OFF(); log_printf("[CMD] led=0\r\n"); }
        return;
    }

    cmd = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    val = cJSON_GetObjectItemCaseSensitive(root, "val");

    if (cJSON_IsString(cmd) && cmd->valuestring != NULL)
    {
        if (strcmp(cmd->valuestring, "led") == 0)
        {
            if (cmd_val_on(val)) { LED0_ON();  log_printf("[CMD] led=1\r\n"); }
            else                 { LED0_OFF(); log_printf("[CMD] led=0\r\n"); }
        }
        else if (strcmp(cmd->valuestring, "beep") == 0)
        {
            /* 缺省 val 视为响一声 */
            if ((val == NULL) || cmd_val_on(val))
            {
                BEEP_ON();
                vTaskDelay(pdMS_TO_TICKS(200));
                BEEP_OFF();
                log_printf("[CMD] beep\r\n");
            }
            else
            {
                BEEP_OFF();
            }
        }
        else if (strcmp(cmd->valuestring, "interval") == 0 && cJSON_IsNumber(val))
        {
            int sec = val->valueint;
            app_cloud_set_pub_interval_s((sec < 0) ? 0u : (uint32_t)sec);
            log_printf("[CMD] interval=%lus\r\n",
                       (unsigned long)app_cloud_get_pub_interval_s());
        }
        else if (strcmp(cmd->valuestring, "mem") == 0)
        {
            app_tasks_log_mem();
        }
        else if (strcmp(cmd->valuestring, "ota") == 0)
        {
            cJSON *host = cJSON_GetObjectItemCaseSensitive(root, "host");
            cJSON *port = cJSON_GetObjectItemCaseSensitive(root, "port");
            cJSON *size = cJSON_GetObjectItemCaseSensitive(root, "size");
            cJSON *crcj = cJSON_GetObjectItemCaseSensitive(root, "crc");
            uint32_t crc = 0u;
            int ok = 1;
#if APP_NET_ETH
            cJSON *proto = cJSON_GetObjectItemCaseSensitive(root, "proto");
            if (!cJSON_IsString(proto) || strcmp(proto->valuestring, "chunk1") != 0)
                ok = 0;
#endif

            if (cJSON_IsString(crcj) && (crcj->valuestring != NULL))
            {
                crc = (uint32_t)strtoul(crcj->valuestring, NULL, 0);
            }
            else if (cJSON_IsNumber(crcj))
            {
                crc = (uint32_t)crcj->valuedouble;
            }
            else
            {
                ok = 0;
            }

            if (!cJSON_IsString(host) || (host->valuestring == NULL) ||
                !cJSON_IsNumber(port) || !cJSON_IsNumber(size))
            {
                ok = 0;
            }

            if (ok)
            {
                app_ota_request(host->valuestring, (uint16_t)port->valueint,
                                (uint32_t)size->valueint, crc);
            }
            else
            {
                log_printf("[OTA] bad cmd\r\n");
            }
        }
        else
        {
            log_printf("[CMD] unknown\r\n");
        }
    }

    cJSON_Delete(root);
}

/* 下行命令的公共入口：AT 通道（handle_publish）与以太网通道（app_mqtt.c 回调）共用 */
void app_cloud_handle_payload(const char *payload, int len)
{
    cloud_handle_cmd(payload, len);
}

#if !APP_NET_ETH
/* 处理下行 PUBLISH：打印主题与载荷，并执行命令 */
static void handle_publish(const uint8_t *pkt, int n)
{
    int pos = 1;
    int tpos;
    int tl;
    int qos;

    while (pos < n && (pkt[pos] & 0x80u) != 0u) pos++;
    pos++;                                  /* 跳过剩余长度最后一个字节 */
    if (pos + 2 > n) return;

    tpos = pos;
    tl = ((int)pkt[tpos] << 8) | (int)pkt[tpos + 1];
    pos = tpos + 2;
    if (pos + tl > n) return;

    qos = (pkt[0] >> 1) & 0x03;
    pos += tl;                              /* 跳过主题，pos 才是 payload 起点 */
    if (qos > 0) pos += 2;                  /* 跳过 packet id */
    if (pos > n) return;

    log_printf("[CLOUD] rx \"%.*s\": %.*s\r\n",
               tl, (const char *)&pkt[tpos + 2],
               n - pos, (const char *)&pkt[pos]);

    cloud_handle_cmd((const char *)&pkt[pos], n - pos);
}

/* ============================ 各阶段动作 ============================== */

static int cloud_probe(void)
{
    esp_escape();               /* 若残留透传态，先退出来 */
    esp_flush();

    if (esp_cmd("AT\r\n", "OK", 800) != 0)
    {
        log_printf("[ESP] no response\r\n");
        return -1;
    }

    if (esp_cmd("AT+GMR\r\n", "OK", 1500) == 0)
    {
        log_printf("[ESP] %s\r\n",
                   (esp_version()[0] != '\0') ? esp_version() : "AT ok");
    }

    /* 关键顺序：先关残留 socket，再 CIPMODE=0，最后 CIPMUX=0。
     * ESP 不随 MCU 复位，可能还留着旧连接；已连接时 CIPMUX 会失败。 */
    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 1000u);
    esp_clear_link_lost();

    /* 普通模式（非透传）：AT 随时可响应，下行 +IPD 明确分帧 */
    if (esp_cmd("AT+CIPMODE=0\r\n", "OK", 1000) != 0)
    {
        log_printf("[ESP] CIPMODE failed (%s)\r\n", esp_last_line());
        return -1;
    }
    if (esp_cmd("AT+CWMODE=1\r\n", "OK", 1500) != 0)
    {
        log_printf("[ESP] CWMODE failed (%s)\r\n", esp_last_line());
        return -1;
    }
    if (esp_cmd("AT+CIPMUX=0\r\n", "OK", 1500) != 0)
    {
        log_printf("[ESP] CIPMUX failed (%s)\r\n", esp_last_line());
        return -1;
    }

    log_printf("[ESP] AT ok\r\n");
    return 0;
}

static int cloud_wifi(void)
{
    char cmd[160];
    int r;

    (void)snprintf(cmd, sizeof(cmd),
                   "AT+CWJAP=\"%s\",\"%s\"\r\n", WIFI_SSID, WIFI_PASS);

    r = esp_cmd(cmd, "OK", 20000u);
    if (r != 0)
    {
        log_printf("[WIFI] join failed (r=%d, %s)\r\n", r, esp_last_line());
        return -1;
    }

    vTaskDelay(pdMS_TO_TICKS(200));

    s_ip[0] = '\0';
    if (esp_cmd("AT+CIFSR\r\n", "OK", 3000u) == 0 &&
        esp_sta_ip(s_ip, (uint8_t)sizeof(s_ip)) != 0)
    {
        log_printf("[WIFI] connected, ip=%s\r\n", s_ip);
    }
    else
    {
        log_printf("[WIFI] connected (ip unknown)\r\n");
    }
    return 0;
}

/* NTP 授时：临时 UDP 连 NTP 服务器，发 48B 请求收 48B 应答，
 * 取 Transmit Timestamp（偏移 40，NTP 纪元）换算 UTC 秒写 RTC。
 * 失败不阻断上云流程（下次重连自动重试），故无返回值。 */
static void cloud_ntp_sync(void)
{
    static uint8_t req[48];               /* 全 0 + 首字节，static 免 memset */
    uint8_t rsp[48];
    char cmd[96];
    uint32_t start, tx, epoch;
    int got;

    esp_flush();                          /* 清残留字节，避免 +IPD 计数错位 */

    (void)snprintf(cmd, sizeof(cmd),
                   "AT+CIPSTART=\"UDP\",\"%s\",%u\r\n", NTP_SERVER, (unsigned)NTP_PORT);
    if (esp_cmd(cmd, "OK", 10000u) != 0)
    {
        log_printf("[NTP] udp connect failed (%s)\r\n", esp_last_line());
        return;
    }
    esp_clear_link_lost();

    req[0] = 0x1Bu;                       /* LI=0 VN=3 MODE=3(client) */
    if (esp_tcp_send(req, 48) != 0)       /* CIPSEND 对 UDP 同样适用 */
    {
        log_printf("[NTP] tx failed\r\n");
        goto close;
    }

    got = 0;
    start = now_ms();
    while (got < 48 && (now_ms() - start) < 3000u)
    {
        esp_process();
        int n = esp_mqtt_read_buf(&rsp[got], 48 - got);
        if (n > 0) got += n;
        else vTaskDelay(1);
    }
    if (got < 48)
    {
        log_printf("[NTP] rx timeout (%d/48)\r\n", got);
        goto close;
    }

    tx = ((uint32_t)rsp[40] << 24) | ((uint32_t)rsp[41] << 16) |
         ((uint32_t)rsp[42] << 8)  | (uint32_t)rsp[43];
    if (tx < 2208988800u + 1735689600u)   /* 早于 2025-01-01：模块未同步 */
    {
        log_printf("[NTP] bad tx timestamp\r\n");
        goto close;
    }
    epoch = tx - 2208988800u;             /* NTP 纪元 -> Unix 纪元 */
    if (app_time_set_beijing(epoch) == 0)
    {
        app_time_t t;
        (void)app_time_get(&t);
        log_printf("[NTP] synced %04u-%02u-%02u %02u:%02u:%02u\r\n",
                   t.year, t.month, t.day, t.hour, t.min, t.sec);
    }
    else
    {
        log_printf("[NTP] rtc set failed\r\n");
    }

close:
    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 2000u);
    esp_clear_link_lost();   /* 主动关闭的 CLOSED 不是掉线 */
}

static int cloud_tcp(void)
{
    char cmd[96];
    int r;
    const cloud_profile_def_t *p = &k_profiles[s_profile];

    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 1000u);   /* 清理残留 socket */
    esp_clear_link_lost();   /* 主动关闭返回的 "CLOSED" 不是掉线 */

    (void)snprintf(cmd, sizeof(cmd),
                   "AT+CIPSTART=\"TCP\",\"%s\",%d\r\n",
                   p->host, (int)p->port);

    r = esp_cmd(cmd, "OK", 15000u);
    if (r != 0)
    {
        log_printf("[TCP] connect failed (r=%d, %s)\r\n", r, esp_last_line());
        return -1;
    }

    log_printf("[TCP] connected %s:%d (%s)\r\n", p->host, (int)p->port,
               k_profile_name[s_profile]);
    return 0;
}

static int cloud_mqtt_connect(void)
{
    int n;
    int r;

    esp_clear_link_lost();   /* CIPSTART 已成功，清掉连接阶段残留事件 */

    n = mqtt_build_connect(s_pkt, (int)sizeof(s_pkt));
    if (n <= 0) return -1;

    if (esp_tcp_send(s_pkt, (uint16_t)n) != 0)
    {
        log_printf("[MQTT] CONNECT tx failed\r\n");
        return -1;
    }

    r = mqtt_read_packet(s_pkt, (int)sizeof(s_pkt), 5000u);
    if (r < 4 || s_pkt[0] != 0x20)
    {
        log_printf("[MQTT] no CONNACK (r=%d)\r\n", r);
        return -1;
    }
    if (s_pkt[3] != 0x00)
    {
        log_printf("[MQTT] CONNACK refused rc=%d\r\n", (int)s_pkt[3]);
        return -1;
    }

    log_printf("[MQTT] connack ok\r\n");
    return 0;
}

static int cloud_subscribe(void)
{
    int n;
    int r;
    const char *topic = k_profiles[s_profile].topic;

    n = mqtt_build_subscribe(s_pkt, (int)sizeof(s_pkt), topic);
    if (n <= 0) return -1;

    if (esp_tcp_send(s_pkt, (uint16_t)n) != 0)
    {
        log_printf("[MQTT] SUBSCRIBE tx failed\r\n");
        return -1;
    }

    /* 等 SUBACK；期间若先来 PUBLISH 也照样处理 */
    for (;;)
    {
        r = mqtt_read_packet(s_pkt, (int)sizeof(s_pkt), 3000u);
        if (r < 2)
        {
            log_printf("[MQTT] no SUBACK (r=%d)\r\n", r);
            return -1;
        }
        if ((s_pkt[0] & 0xF0u) == 0x90u)
        {
            log_printf("[MQTT] subscribed \"%s\"\r\n", topic);
            return 0;
        }
        if ((s_pkt[0] & 0xF0u) == 0x30u)
        {
            handle_publish(s_pkt, r);
        }
    }
}

/* 离线期间按上报周期缓存最新采样（online 时不走这里） */
static void cloud_cache_sample_due(void)
{
    uint32_t now = now_ms();
    sensor_msg_t msg;
    int jl;
    int r;

    if ((now - s_last_cache_ms) < s_pub_ms) return;
    if (!app_sensor_fetch_latest(&msg, &s_last_pub_seq, NULL)) return;

    jl = app_pack_sensor_json(&msg, s_json, sizeof(s_json));
    if (jl <= 0) return;

    r = offline_cache_push(s_json, jl);
    s_last_cache_ms = now;   /* 失败也按周期重试，避免硬件错误时刷屏 */
    if (r == 0)
    {
        log_printf("[CACHE] save pending=%lu\r\n",
                   (unsigned long)offline_cache_count());
    }
    else if (r == -2)
    {
        if ((offline_cache_dropped() % 10u) == 1u)
        {
            log_printf("[CACHE] full, dropped=%lu\r\n",
                       (unsigned long)offline_cache_dropped());
        }
    }
    else
    {
        log_printf("[CACHE] save err=%d\r\n", r);
    }
}

/* 在线态一次 tick：优先补传缓存，无缓存再发新采样；周期心跳、顺带收下行 */
static int cloud_online(void)
{
    uint32_t now = now_ms();
    sensor_msg_t msg;
    int n;
    int guard;

    /* OTA 优先级最高：关闭 MQTT、下载、写元数据、复位。
     * 成功不返回；失败返回 -1，交给 BACKOFF 重连云端。 */
    if (app_ota_pending())
    {
        log_printf("[OTA] begin\r\n");
        if (app_ota_run() != 0)
        {
            return -1;
        }
    }

    esp_process();                 /* 先把已到达的 AT/下行字节处理掉 */

    if (esp_take_link_lost())
    {
        log_printf("[CLOUD] link lost (CLOSED)\r\n");
        return -1;
    }

    /* 上行：优先补传缓存；无缓存时才发最新采样（发布/订阅快照，不抢消息） */
    if ((now - s_last_pub_ms) >= s_pub_ms)
    {
        int clen = 0;
        uint32_t cseq = 0;
        int has_cached = offline_cache_peek(s_json, (int)sizeof(s_json), &clen, &cseq);

        if (has_cached > 0)
        {
            n = mqtt_build_publish(s_pkt, (int)sizeof(s_pkt),
                                   k_profiles[s_profile].topic, s_json, clen);
            if (n <= 0 || esp_tcp_send(s_pkt, (uint16_t)n) != 0)
            {
                log_printf("[CACHE] replay tx failed, pending=%lu\r\n",
                           (unsigned long)offline_cache_count());
                return -1;   /* 不 pop，重连后再补 */
            }
            (void)offline_cache_pop();
            s_last_pub_ms = now;
            log_printf("[CACHE] replay seq=%lu left=%lu\r\n",
                       (unsigned long)cseq, (unsigned long)offline_cache_count());
        }
        else if (app_sensor_fetch_latest(&msg, &s_last_pub_seq, NULL))
        {
            int jl = app_pack_sensor_json(&msg, s_json, sizeof(s_json));
            if (jl > 0)
            {
                n = mqtt_build_publish(s_pkt, (int)sizeof(s_pkt),
                                       k_profiles[s_profile].topic, s_json, jl);
                if (n > 0)
                {
                    if (esp_tcp_send(s_pkt, (uint16_t)n) != 0)
                    {
                        int cr = offline_cache_push(s_json, jl);
                        log_printf("[MQTT] publish failed, cache=%d pending=%lu\r\n",
                                   cr, (unsigned long)offline_cache_count());
                        return -1;
                    }
                    s_last_pub_ms = now;
                    s_pub_cnt++;
                    if ((s_pub_cnt % 10u) == 1u)
                    {
                        log_printf("[MQTT] pub #%lu: %s\r\n",
                                   (unsigned long)s_pub_cnt, s_json);
                    }
                }
            }
        }
    }

    /* 心跳：keepalive 30s，20s 发一次 PINGREQ */
    if ((now - s_last_ping) >= CLOUD_PING_MS)
    {
        uint8_t ping[2] = { 0xC0, 0x00 };
        if (esp_tcp_send(ping, 2) != 0)
        {
            log_printf("[MQTT] ping tx failed\r\n");
            return -1;
        }
        s_last_ping = now;
        s_pong = 0;
    }

    /* 下行：只处理已经到齐的包，避免空等 */
    guard = 0;
    while (guard++ < 4 && esp_mqtt_available())
    {
        n = mqtt_read_packet(s_pkt, (int)sizeof(s_pkt), 300u);
        if (n < 2)
        {
            /* 已经开始读却收不全：链路异常，按断开处理 */
            return -1;
        }
        if ((s_pkt[0] & 0xF0u) == 0xD0u)
        {
            s_pong = 1;
        }
        else if ((s_pkt[0] & 0xF0u) == 0x30u)
        {
            handle_publish(s_pkt, n);
        }
        /* SUBACK/PUBACK 等：读完即丢 */
    }

    /* 发了心跳 15s 还没 PINGRESP：判断链 */
    if (s_pong == 0 && (now - s_last_ping) > 15000u)
    {
        log_printf("[MQTT] ping timeout\r\n");
        return -1;
    }

    return 0;
}

/* ============================ 任务主循环 ============================== */

static void cloud_backoff(void)
{
    s_next_tick = now_ms() + CLOUD_RECONNECT_MS;
    s_state = ST_BACKOFF;
}
#endif /* !APP_NET_ETH */

app_cloud_state_t app_cloud_get_state(void)
{
    app_ota_state_t ota = app_ota_get_state();
    if (ota == APP_OTA_DOWNLOAD || ota == APP_OTA_READY) return APP_CLOUD_OTA;
    switch (s_state)
    {
        case ST_PROBE:
        case ST_WIFI:
        case ST_NTP:   return APP_CLOUD_WIFI;
        case ST_TCP:
        case ST_MQTT:    return APP_CLOUD_TCP;
        case ST_SUB:     return APP_CLOUD_MQTT;
        case ST_ONLINE:  return APP_CLOUD_ONLINE;
        case ST_BACKOFF: return APP_CLOUD_RETRY;
        default:         return APP_CLOUD_BOOT;
    }
}

const char *app_cloud_ip(void)
{
    return s_ip;
}

const char *app_cloud_host(void)
{
#if APP_NET_ETH
    return EDGE_MQTT_HOST;
#else
    return k_profiles[s_profile].host;
#endif
}

const char *app_cloud_topic(void)
{
#if APP_NET_ETH
    return EDGE_MQTT_TOPIC;
#else
    return k_profiles[s_profile].topic;
#endif
}

void vCloudTask(void *pvParameters)
{
    (void)pvParameters;
    app_ota_boot_init();

#if APP_NET_ETH
    /* ===== 以太网（LwIP raw API / NO_SYS=1）：协议栈由本任务独占 ===== */
    app_pack_init();           /* 幂等：确保 cJSON 钩子已挂 FreeRTOS 堆 */
    offline_cache_init();
    log_printf("[CACHE] eth pending=%lu\r\n", (unsigned long)offline_cache_count());
    (void)strncpy(s_ip, NET_LOCAL_IP, sizeof(s_ip) - 1u);
    s_ip[sizeof(s_ip) - 1u] = '\0';
    MX_LWIP_Init();            /* lwip_init + netif_add + netif_up（静态 IP） */
    log_printf("[NET] eth up %s -> broker %s:%u topic \"%s\"\r\n",
               NET_LOCAL_IP, EDGE_MQTT_HOST, (unsigned)EDGE_MQTT_PORT, EDGE_MQTT_TOPIC);

    for (;;)
    {
        probe_inc(9u);         /* cloud 任务探针（BKP9R） */

        if (s_save_req)        /* GUI 改周期后落盘：EEPROM 写在云任务，不阻塞 GUI */
        {
            s_save_req = 0u;
            cloud_cfg_save();
        }
        s_reconnect_req = 0u;  /* 以太网版只有一条通路，档位切换请求直接丢弃 */

        if (app_ota_pending())   /* OTA 优先级最高：成功不返回（复位），失败继续上报 */
        {
            log_printf("[OTA] begin\r\n");
            (void)app_ota_run();
        }

        MX_LWIP_Process();     /* 收包 + 协议栈超时 + link 状态检测 */
        app_mqtt_step(netif_is_link_up(&gnetif) != 0);

        /* 网口版授时：上电联网后对一次；之后每 60s 校准一次
         * （HSE 约 ±20ppm，60s 内漂移仅约 1.2ms，比攒到 6h 再跳更稳，也让 ts 长期贴住 RK） */
        {
            static uint32_t s_last_ntp = 0u;
            static uint8_t  s_ntp_once = 0u;

            if (app_mqtt_is_online() != 0)
            {
                uint32_t t = now_ms();
                uint8_t  need = 0u;

                if (s_ntp_once == 0u)
                {
                    need = 1u;
                }
                else
                {
                    /* 失败即当重试、成功即追漂移，两者节奏一致，都 60s */
                    need = ((t - s_last_ntp) >= 60000u) ? 1u : 0u;
                }

                if (need != 0u)
                {
                    s_ntp_once = 1u;
                    s_last_ntp = t;
                    app_mqtt_note_sync(app_sntp_sync() == 0);
                }
            }
        }

        /* 诊断（精简）：只在链路变化、发送失败时各打一行，不周期刷屏 */
        {
            static uint8_t  s_link_prev = 0xFFu;
            static uint32_t s_err_prev  = 0u;
            uint8_t link = netif_is_link_up(&gnetif) ? 1u : 0u;

            if (link != s_link_prev)
            {
                s_link_prev = link;
                log_printf("[NET] link %s ip=%s\r\n", link ? "UP" : "DOWN",
                           ip4addr_ntoa(netif_ip4_addr(&gnetif)));
            }
            if (g_eth_tx_err != s_err_prev)
            {
                s_err_prev = g_eth_tx_err;
                log_printf("[NET] tx fail #%lu st=%lu ec=%lu\r\n",
                           (unsigned long)g_eth_tx_err,
                           (unsigned long)g_eth_last_st, (unsigned long)g_eth_errcode);
            }
        }

        s_state = app_mqtt_is_online() ? ST_ONLINE : ST_BACKOFF;

        vTaskDelay(pdMS_TO_TICKS(2));
    }
#else
    esp_init();
    app_pack_init();           /* 幂等：确保 cJSON 钩子已挂 FreeRTOS 堆 */
    offline_cache_init();      /* 扫描 W25Q，重建断网缓存读写指针 */
    log_printf("[CACHE] init pending=%lu\r\n", (unsigned long)offline_cache_count());
    log_printf("[CLOUD] ESP8266 task start (USART6 115200)\r\n");

    for (;;)
    {
        probe_inc(9u);   /* cloud 任务探针（BKP9R） */
        if (s_state == ST_ONLINE) app_ota_confirm_boot();

        /* GUI 改档 / 改周期后置位：EEPROM 落盘与断链重连都在本任务做，
         * 避免 GUI 回调里做阻塞写或打断 MQTT 事务。 */
        if (s_save_req)
        {
            s_save_req = 0u;
            cloud_cfg_save();
        }
        if (s_reconnect_req)
        {
            s_reconnect_req = 0u;
            (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 1000u);
            esp_clear_link_lost();          /* 主动关闭的 CLOSED 不算掉线 */
            s_fail_cnt = 0;
            s_state = ST_BACKOFF;
            s_next_tick = now_ms();         /* 立即重连，不等退避 */
        }

        /* 非在线状态也持续缓存最新采样，恢复后按 FIFO 补传 */
        if (s_state != ST_ONLINE)
        {
            cloud_cache_sample_due();
        }

        switch (s_state)
        {
            case ST_PROBE:
                if (cloud_probe() == 0)
                {
                    s_state = ST_WIFI;
                }
                else
                {
                    s_fail_cnt++;
                    log_printf("[CLOUD] probe fail (#%lu), retry %us\r\n",
                               (unsigned long)s_fail_cnt,
                               (unsigned)(CLOUD_RECONNECT_MS / 1000u));
                    cloud_backoff();
                }
                break;

            case ST_WIFI:
                if (cloud_wifi() == 0) s_state = ST_NTP;
                else { s_fail_cnt++; cloud_backoff(); }
                break;

            case ST_NTP:
                cloud_ntp_sync();         /* 失败也继续上云，下次重连再试 */
                s_state = ST_TCP;
                break;

            case ST_TCP:
                if (cloud_tcp() == 0) s_state = ST_MQTT;
                else { s_fail_cnt++; cloud_backoff(); }
                break;

            case ST_MQTT:
                if (cloud_mqtt_connect() == 0) s_state = ST_SUB;
                else { s_fail_cnt++; (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 1000u); cloud_backoff(); }
                break;

            case ST_SUB:
                if (cloud_subscribe() == 0)
                {
                    esp_clear_link_lost();   /* SUBACK 已确认链路，清掉残留事件 */
                    s_state = ST_ONLINE;
                    s_fail_cnt = 0;
                    s_last_ping = now_ms();
                    s_last_pub_ms = now_ms() - s_pub_ms;   /* 上线后立即发第一条 */
                    s_pong = 1;
                    log_printf("[CLOUD] online\r\n");
                }
                else
                {
                    s_fail_cnt++;
                    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 1000u);
                    cloud_backoff();
                }
                break;

            case ST_ONLINE:
                if (cloud_online() != 0)
                {
                    s_fail_cnt++;
                    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 1000u);
                    cloud_backoff();
                }
                break;

            case ST_BACKOFF:
                if ((int32_t)(now_ms() - s_next_tick) >= 0)
                {
                    if (s_fail_cnt >= 3u)
                    {
                        log_printf("[CLOUD] reset module (AT+RST)\r\n");
                        (void)esp_cmd("AT+RST\r\n", "ready", 5000u);
                        s_fail_cnt = 0;
                    }
                    s_state = ST_PROBE;
                }
                break;

            default:
                s_state = ST_PROBE;
                break;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
#endif /* APP_NET_ETH */
}
