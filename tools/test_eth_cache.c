/**
  ******************************************************************************
  * @file    test_eth_cache.c
  * @brief   网络会话、遥测、断网缓存与下行命令的联合测试
  *
  *  - 模拟网络回调、时钟和存储，分别控制实时与补传报文的确认顺序。
  *  - 覆盖连接失败、断电重扫、改址授权、配置恢复和新固件确认条件。
  ******************************************************************************
  */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_config.h"
#include "app_msg.h"
#include "bsp_spi1_w25q.h"
#include "eth_sntp.h"
#include "cJSON.h"

typedef void *TaskHandle_t;
typedef uint32_t TickType_t;
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
typedef int8_t err_t;
typedef uint32_t ip4_addr_t, ip_addr_t;
struct mqtt_client_s { int allocated; };
#include "lwip/apps/mqtt.h"

#define ERR_OK 0
#define ERR_MEM (-1)
#define configTICK_RATE_HZ 1000u
#define pdMS_TO_TICKS(n) (n)
#define xTaskGetTickCount() tick
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#include "bsp_log.h"
void log_write(log_level_t level, const char *fmt, ...) { (void)level; (void)fmt; }
#define pvPortMalloc malloc
#define vPortFree free
#define LED0_IS_ON() led
#define BEEP_IS_ON() beep
#define LED0_ON() (led = 1)
#define LED0_OFF() (led = 0)
#define LED0_TOGGLE() (led = !led)
#define BEEP_ON() (beep = 1)
#define BEEP_OFF() (beep = 0)

static uint32_t tick;
static int led, beep, ota_pending, confirmed, write_error, writes, stale, trial, invalid;
static uint8_t flash[W25_TOTAL_SIZE], eeprom[8];
volatile uint32_t g_eth_rx_cnt, g_eth_tx_ok, g_eth_tx_err, g_eth_last_st, g_eth_errcode;

uint8_t w25_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    memcpy(buf, flash + addr, len);
    return 0;
}
uint8_t w25_erase_sector(uint32_t addr)
{
    memset(flash + addr, 0xff, W25_SECTOR_SIZE);
    return 0;
}
uint8_t w25_write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    while (len--) flash[addr++] &= *buf++;
    return 0;
}
uint8_t at24c02_read(uint8_t addr, uint8_t *buf, uint16_t len)
{
    assert(addr == 0x40 && len == sizeof(eeprom));
    memcpy(buf, eeprom, len);
    return 0;
}
uint8_t at24c02_write(uint8_t addr, const uint8_t *buf, uint16_t len)
{
    assert(addr == 0x40 && len == sizeof(eeprom));
    ++writes;
    if (write_error) return 1;
    memcpy(eeprom, buf, len);
    return 0;
}
int app_time_get_utc_frac(uint32_t *s, uint16_t *ms)
{
    *s = 1798164940u;
    *ms = 459;
    return 1;
}
uint8_t app_sensor_fetch_latest(sensor_msg_t *msg, uint32_t *seq, uint32_t *lost)
{
    (void)lost;
    *msg = (sensor_msg_t){.seq = ++*seq, .tick_ms = tick, .lux_valid = 1,
                          .lux = 24, .press_valid = 1, .press_pa = 103090};
    if (invalid) msg->lux_valid = msg->press_valid = 0;
    return !stale;
}
int app_tasks_diag_json(char *buf, size_t cap)
{
    return snprintf(buf, cap, "\"reset\":\"software\",\"heap_total\":32768,"
                    "\"heap_free\":14300,\"heap_min\":13000,\"lv_total\":65536,"
                    "\"log_dropped\":0,"
                    "\"lv_free\":24000,\"stack_words\":{\"key\":362,\"sensor\":322,"
                    "\"cloud\":717,\"gui\":1538,\"wdg\":233}");
}
void app_tasks_log_mem(void) {}
void eth_sntp_get_stats(eth_sntp_stats_t *s) { *s = (eth_sntp_stats_t){0}; }
uint32_t app_ota_boot_state(void) { return 0; }
uint32_t app_ota_boot_crc(void) { return 0; }
uint32_t app_ota_boot_seq(void) { return 0; }
void app_ota_confirm_boot(void) { ++confirmed; }
int app_ota_trial_active(void) { return trial; }
int app_ota_pending(void) { return ota_pending; }
void app_ota_request(const char *host, uint16_t port, uint32_t size, uint32_t crc)
{
    assert(!strcmp(host, "192.168.10.1") && port == 9000);
    assert(size == 445000 && crc == 0xFEDCBA98u);
    ota_pending = 1;
}

static mqtt_client_t client;
static mqtt_connection_cb_t connected_cb;
static mqtt_incoming_publish_cb_t start_cb;
static mqtt_incoming_data_cb_t data_cb;
static mqtt_request_cb_t sub_cb;
static void *sub_arg;
static err_t connect_error, sub_error, publish_error;
static char ack[256], diag[1536];
typedef struct {
    char json[300];
    mqtt_request_cb_t done;
    void *arg;
} request_t;
static request_t live, replay;

static int ip4addr_aton(const char *text, ip4_addr_t *out)
{
    assert(!strcmp(text, "192.168.10.1"));
    *out = 1;
    return 1;
}
mqtt_client_t *mqtt_client_new(void)
{
    assert(!client.allocated);
    client.allocated = 1;
    return &client;
}
void mqtt_client_free(mqtt_client_t *c)
{
    assert(c == &client && c->allocated);
    c->allocated = 0;
}
err_t mqtt_client_connect(mqtt_client_t *c, const ip_addr_t *ip, u16_t port,
                          mqtt_connection_cb_t cb, void *arg,
                          const struct mqtt_connect_client_info_t *info)
{
    assert(c == &client && *ip && port == 1883 && !arg);
    assert(!strcmp(info->client_id, "stm32-edgegw-eth") && info->keep_alive == 30);
    connected_cb = cb;
    return connect_error;
}
void mqtt_disconnect(mqtt_client_t *c)
{
    live.done = replay.done = NULL; /* 模拟断线时协议栈直接丢弃挂起的请求，不调用完成回调。 */
    connected_cb(c, NULL, MQTT_CONNECT_DISCONNECTED);
}
void mqtt_set_inpub_callback(mqtt_client_t *c, mqtt_incoming_publish_cb_t start,
                             mqtt_incoming_data_cb_t data, void *arg)
{
    assert(c == &client && !arg);
    start_cb = start;
    data_cb = data;
}
err_t mqtt_sub_unsub(mqtt_client_t *c, const char *topic, u8_t qos,
                     mqtt_request_cb_t cb, void *arg, u8_t sub)
{
    assert(c == &client && !strcmp(topic, "edge/cmd") && qos == 0 && sub);
    sub_cb = cb;
    sub_arg = arg;
    return sub_error;
}
err_t mqtt_publish(mqtt_client_t *c, const char *topic, const void *payload,
                   u16_t len, u8_t qos, u8_t retain, mqtt_request_cb_t cb, void *arg)
{
    assert(c == &client && !retain);
    if (publish_error) return publish_error;
    cJSON *doc = cJSON_ParseWithLength(payload, len);
    assert(doc);
    if (!strcmp(topic, "edge/diag"))
    {
        assert(!qos && len < sizeof(diag) && !cb);
        assert(cJSON_GetObjectItem(doc, "sntp") && cJSON_GetObjectItem(doc, "lwip_heap"));
        memcpy(diag, payload, len);
        diag[len] = 0;
    }
    else if (!strcmp(topic, "edge/ack"))
    {
        assert(qos == 1 && len < sizeof(ack));
        memcpy(ack, payload, len);
        ack[len] = 0;
    }
    else
    {
        assert(!strcmp(topic, "edge/property") && qos == 1 && cb);
        request_t *r = cJSON_IsTrue(cJSON_GetObjectItem(doc, "replay")) ? &replay : &live;
        assert(!r->done && len < sizeof(r->json));
        memcpy(r->json, payload, len);
        r->json[len] = 0;
        r->done = cb;
        r->arg = arg;
    }
    cJSON_Delete(doc);
    return ERR_OK;
}

#include "device_control.c"
#include "alarm_service.c"
#include "app_pack.c"
#include "runtime_config.c"
#include "command.c"
#include "telemetry.c"
#include "eth_mqtt.c"
#include "network_diag.c"

static void complete(request_t *r, err_t err)
{
    assert(r->done);
    r->done(r->arg, err);
    r->done = NULL;
}
static void connect_ok(void)
{
    eth_mqtt_step(1, 0);
    assert(eth_mqtt_state() == ETH_MQTT_CONNECTING);
    connected_cb(&client, NULL, MQTT_CONNECT_ACCEPTED);
    assert(eth_mqtt_state() == ETH_MQTT_SUBSCRIBING);
    sub_cb(sub_arg, ERR_OK);
    assert(eth_mqtt_state() == ETH_MQTT_ONLINE);
}
static void test_cache(void)
{
    memset(flash, 0xff, sizeof(flash));
    offline_cache_init();
    runtime_config_set_interval_s(1);
    connect_ok();
    tick = 1000;
    telemetry_step(tick, 1);
    assert(strstr(live.json, "\"temp\":\"null\"") && strstr(live.json, "\"humi\":\"null\""));
    assert(strstr(live.json, "\"lux\":\"24\"") && strstr(live.json, "\"press\":\"1030.9\""));
    assert(strstr(live.json, "\"ms\":459"));
    complete(&live, ERR_OK);
    tick = 2000;
    telemetry_step(tick, 1);
    assert(!offline_cache_count() && live.done);
    eth_mqtt_step(0, 0);
    telemetry_step(tick, 0);
    assert(!strcmp(eth_mqtt_last_disconnect(), "phy") && offline_cache_count() == 1);
    tick = 3000;
    telemetry_step(tick, 0);
    offline_cache_init(); /* 重启扫描后，原扇区末尾会留下未使用的槽位。 */
    tick = 4000;
    telemetry_step(tick, 0);
    assert(offline_cache_count() == 3);
    connect_ok();
    telemetry_step(tick, 1);
    assert(strstr(replay.json, "\"replay\":true,\"id\":\"2\""));
    complete(&replay, ERR_MEM);
    telemetry_step(tick + 249, 1);
    assert(!replay.done && offline_cache_count() == 3);
    for (unsigned i = 2; i <= 4; ++i)
    {
        tick += 250;
        telemetry_step(tick, 1);
        char id[16];
        snprintf(id, sizeof(id), "\"id\":\"%u\"", i);
        assert(replay.done && strstr(replay.json, id) && offline_cache_count() == 5 - i);
        complete(&replay, ERR_OK);
    }
    telemetry_step(tick, 1);
    offline_cache_init();
    assert(!telemetry_live_acked()); /* 本次连接只收到了补传确认，实时确认标志应保持清零。 */
    assert(!offline_cache_count());
    publish_error = ERR_MEM;
    tick = 5000;
    telemetry_step(tick, 1);
    assert(offline_cache_count() == 1 && !live.done);
    for (unsigned i = 1; i < offline_cache_capacity(); ++i)
        assert(offline_cache_push("{}", 2) == 0);
    assert(offline_cache_push("{}", 2) == -2);
    assert(offline_cache_pop() == 0 && offline_cache_push("{}", 2) == -2);
    offline_cache_init();
    assert(offline_cache_count() == offline_cache_capacity() - 1);
    memset(flash, 0xff, sizeof(flash));
    offline_cache_init();
    publish_error = ERR_OK;
    tick = 6000;
    telemetry_step(tick, 1);
    complete(&live, ERR_MEM);
    telemetry_step(++tick, 1);
    assert(offline_cache_count() == 1 && replay.done);
    complete(&replay, ERR_OK);
    tick = 7000;
    telemetry_step(tick, 1);
    assert(live.done && !offline_cache_count());
    tick += 1000;
    telemetry_step(tick, 1);
    assert(strstr(live.json, "\"id\":\"7\"") && offline_cache_count() == 1);
    tick += 24000;
    assert(!telemetry_has_timed_out(tick - 1) && telemetry_has_timed_out(tick));
    eth_mqtt_step(1, telemetry_has_timed_out(tick));
    telemetry_step(tick, 0);
    assert(!strcmp(eth_mqtt_last_disconnect(), "puback_timeout"));
    assert(offline_cache_count() == 3 && !telemetry_has_timed_out(tick));
    tick += 1000;
    connect_ok();
    telemetry_step(tick, 1);
    complete(&live, ERR_OK);
    assert(replay.done && telemetry_has_timed_out(tick + 25000));
    tick += 25000;
    eth_mqtt_step(1, telemetry_has_timed_out(tick));
    telemetry_step(tick, 0);
    assert(offline_cache_count() == 4); /* 队首未获确认，断线后仍应保留。 */
    puts("PASS: live/replay PUBACK, sensor isolation, restart, FIFO and full ring");
}
static void retry_after(uint32_t ms)
{
    tick += ms - 1;
    eth_mqtt_step(1, 0);
    assert(eth_mqtt_state() == ETH_MQTT_DISCONNECTED);
    ++tick;
}
static void test_session(void)
{
    retry_after(1000);
    eth_mqtt_step(1, 0);
    connected_cb(&client, NULL, MQTT_CONNECT_ACCEPTED);
    assert(eth_mqtt_state() == ETH_MQTT_SUBSCRIBING);
    sub_cb(sub_arg, ERR_MEM);
    eth_mqtt_step(1, 0);
    assert(!strcmp(eth_mqtt_last_disconnect(), "subscribe"));
    retry_after(2000);
    eth_mqtt_step(1, 0);
    sub_error = ERR_MEM;
    connected_cb(&client, NULL, MQTT_CONNECT_ACCEPTED);
    eth_mqtt_step(1, 0);
    sub_error = ERR_OK;
    retry_after(4000);
    eth_mqtt_step(1, 0);
    tick += 14999;
    eth_mqtt_step(1, 0);
    assert(eth_mqtt_state() == ETH_MQTT_CONNECTING);
    ++tick;
    eth_mqtt_step(1, 0);
    assert(!strcmp(eth_mqtt_last_disconnect(), "setup_timeout"));
    retry_after(8000);
    connect_error = ERR_MEM;
    const unsigned delays[] = {16000, 30000, 30000};
    for (unsigned i = 0; i < 3; ++i)
    {
        eth_mqtt_step(1, 0);
        assert(!client.allocated);
        retry_after(delays[i]);
    }
    connect_error = ERR_OK;
    connect_ok();
    tick = UINT32_MAX - 500;
    connected_cb(&client, NULL, MQTT_CONNECT_DISCONNECTED);
    retry_after(1000);
    connect_ok();
    puts("PASS: SUBACK, setup timeout, exponential backoff and tick wrap");
}
static void receive(const char *json)
{
    size_t len = strlen(json);
    start_cb(NULL, "edge/cmd", len);
    data_cb(NULL, (const u8_t *)json, 2, 0);
    data_cb(NULL, (const u8_t *)json + 2, len - 2, MQTT_DATA_FLAG_LAST);
}
static void test_commands(void)
{
    const char *on = "{\"cmd_id\":17,\"cmd\":\"led\",\"val\":1}";
    start_cb(NULL, "edge/property", strlen(on));
    data_cb(NULL, (const u8_t *)on, strlen(on), MQTT_DATA_FLAG_LAST);
    start_cb(NULL, "edge/cmd", CLOUD_COMMAND_MAX_PAYLOAD);
    data_cb(NULL, (const u8_t *)on, strlen(on), MQTT_DATA_FLAG_LAST);
    start_cb(NULL, "edge/cmd", strlen(on) + 1);
    data_cb(NULL, (const u8_t *)on, strlen(on), MQTT_DATA_FLAG_LAST);
    command_step(1);
    assert(!led && !ack[0]);
    receive("{\"cmd\":\"led\",\"val\":1}");
    command_step(1);
    assert(!led && !ack[0]);
    receive(on);
    command_step(0);
    command_step(1);
    assert(!led && !ack[0]);
    receive(on);
    receive("{\"cmd_id\":18,\"cmd\":\"interval\",\"val\":301}");
    receive("{\"cmd_id\":19,\"cmd\":\"interval\",\"val\":5}");
    receive("{\"cmd_id\":20,\"cmd\":\"beep\",\"val\":1}");
    assert(!led && command_enqueue(on, strlen(on)) == -1);
    command_step(1);
    assert(led && strstr(ack, "\"cmd_id\":17") && strstr(ack, "\"led\":1"));
    command_step(1);
    assert(strstr(ack, "rejected") && runtime_config_interval_s() == 1);
    command_step(1);
    assert(strstr(ack, "executed") && strstr(ack, "\"interval\":5"));
    command_step(1);
    assert(beep && strstr(ack, "\"beep\":1"));
    tick += 200;
    command_step(0);
    device_control_step();
    assert(!beep);
    /* 报警接管后，命令回执应反映实际输出，不能用普通关断请求静音。 */
    alarm_update(&(sensor_msg_t){.valid = 1, .temp_x10 = -5});
    receive("{\"cmd_id\":23,\"cmd\":\"beep\",\"val\":0}");
    command_step(1);
    assert(beep && strstr(ack, "rejected") && strstr(ack, "\"beep\":1"));
    alarm_update(&(sensor_msg_t){0});
    assert(!beep);
    const char *write_addr = "{\"cmd_id\":32,\"cmd\":\"rs485_set_addr\",\"old_addr\":1,"
                             "\"new_addr\":2,\"isolated\":true,\"val\":31}";
    rs_action_t action;
    receive(write_addr);
    command_step(1);
    assert(!command_rs_take(&action) && strstr(ack, "rejected"));
    receive("{\"cmd_id\":31,\"cmd\":\"rs485_probe\"}");
    command_step(1);
    assert(command_rs_take(&action) && action == RS_PROBE);
    command_rs_finish("probe_ok");
    command_step(1);
    assert(strstr(ack, "probe_ok"));
    receive(write_addr);
    command_step(1);
    assert(command_rs_take(&action) && action == RS_WRITE);
    command_rs_finish("power_cycle");
    command_step(1);
    assert(strstr(ack, "power_cycle") && strstr(ack, "\"cmd_id\":32"));
    receive(write_addr);
    command_step(1);
    assert(!command_rs_take(&action) && strstr(ack, "rejected"));
    receive("{\"cmd_id\":33,\"cmd\":\"rs485_verify\"}");
    command_step(1);
    command_step(0);
    assert(!command_rs_take(&action));
    receive("{\"cmd_id\":21,\"cmd\":\"ota\",\"host\":\"192.168.10.1\",\"port\":9000,"
            "\"size\":445000,\"crc\":\"0xFEDCBA98\"}");
    command_step(1);
    assert(!ota_pending && strstr(ack, "rejected"));
    receive("{\"cmd_id\":22,\"cmd\":\"ota\",\"proto\":\"chunk1\",\"host\":\"192.168.10.1\","
            "\"port\":9000,\"size\":445000,\"crc\":\"0xFEDCBA98\"}");
    command_step(1);
    assert(ota_pending && strstr(ack, "accepted"));
    puts("PASS: command fragments, session reset, queue, GPIO, interval, chunk1 and ACK");
}
static void test_config(void)
{
    write_error = 1;
    runtime_config_step();
    write_error = 0;
    tick += 4999;
    runtime_config_step();
    assert(writes == 1);
    ++tick;
    runtime_config_step();
    const uint8_t expected[] = {0x45, 0x47, 0, 5, 0, 0, 0, 0xeb};
    assert(writes == 2 && !memcmp(eeprom, expected, sizeof(expected)));
    runtime_config_set_interval_s(1);
    eeprom[2] = 1;
    runtime_config_init();
    assert(runtime_config_interval_s() == 1); /* 校验和错误，保留当前周期。 */
    ++eeprom[7];
    runtime_config_init();
    assert(runtime_config_interval_s() == 5); /* 忽略旧记录的档位字节，仍应读取其中的周期。 */
    puts("PASS: v0.14 EEPROM record, checksum and paced retry");
}
/* 逐项改变确认条件，区分实时上报已确认、只有补传成功以及采样过期的情况。 */
static void test_diag(void)
{
    trial = 1;
    runtime_config_set_interval_s(300);
    s_last_sample_tick = tick;
    assert(!telemetry_live_acked());
    network_diag_step(tick, 1, 0);
    assert(!confirmed);
    tick += 5000;
    telemetry_step(tick, 1);
    assert(live.done && !telemetry_live_acked());
    complete(&live, ERR_OK);
    telemetry_step(tick, 1);
    assert(telemetry_live_acked() && runtime_config_interval_s() == 300);
    tick += 5000;
    telemetry_step(tick, 1);
    assert(!live.done);
    network_diag_step(tick, 1, 0);
    assert(strstr(diag, "\"sync_ok\":-1") && strstr(diag, "\"sync_age_s\":-1"));
    assert(strstr(diag, "\"cloud\":717") && confirmed == 1);
    assert(strstr(diag, "\"rs_th\":{\"addr\":1,") && strstr(diag, "\"rs_light\":{\"addr\":2,"));
    tick += 1000;
    network_diag_step(tick, 1, 1);
    assert(confirmed == 1);
    tick += 9000;
    network_diag_step(tick, 1, 0);
    assert(strstr(diag, "\"sync_ok\":1") && strstr(diag, "\"sync_age_s\":9"));
    assert(confirmed == 2);
    tick += 10000;
    stale = 1;
    network_diag_step(tick, 1, -1);
    assert(strstr(diag, "\"sync_ok\":0") && strstr(diag, "\"aht20\":-1") && confirmed == 2);
    assert(!strstr(diag, "\"rs_th\""));
    stale = 0;
    tick += 10000;
    invalid = 1;
    network_diag_step(tick, 1, 0);
    assert(confirmed == 2);
    invalid = 0;
    network_diag_step(tick, 0, 0);
    publish_error = ERR_MEM;
    network_diag_step(tick, 1, 0);
    assert(confirmed == 2);
    telemetry_step(tick, 0);
    assert(!telemetry_live_acked());
    puts("PASS: diagnostic JSON, sync age, freshness and OTA confirmation gating");
}
static void test_fixed(void)
{
    char json[APP_PACK_JSON_SIZE];
    sensor_msg_t msg = {.seq = 1, .valid = 1, .temp_x10 = -5, .humi_x10 = 1000,
                        .rs_valid = 1, .rs_temp_x10 = -23, .rs_humi_x10 = 7};
    assert(app_pack_sensor_json(&msg, json, sizeof(json)) > 0);
    assert(strstr(json, "\"temp\":\"-0.5\"") && strstr(json, "\"temp_ext\":\"-2.3\""));
    assert(strstr(json, "\"humi\":\"100.0\"") && strstr(json, "\"humi_ext\":\"0.7\""));
    assert(strstr(json, "\"lux_ext\":\"null\""));
    msg.rs_lux_valid = 1;
    msg.rs_mlux = 200000000u;
    msg.lux_valid = 1;
    msg.lux = 123;
    msg.temp_x10 = INT16_MIN;
    assert(app_pack_sensor_json(&msg, json, sizeof(json)) > 0);
    assert(strstr(json, "\"temp\":\"-3276.8\""));
    assert(strstr(json, "\"lux_ext\":\"200000.000\"") && strstr(json, "\"lux\":\"123\""));
    puts("PASS: fixed-point sensor JSON");
}

int main(void)
{
    app_pack_init();
    test_fixed();
    test_cache();
    test_session();
    test_commands();
    test_config();
    test_diag();
    return 0;
}
