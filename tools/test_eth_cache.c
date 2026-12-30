/* Host test: real MQTT scheduler, JSON encoder and flash queue, simulated peripherals. */
#include <stdint.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "cJSON.h"
#define APP_NET_ETH 1
#define EDGE_MQTT_HOST "localhost"
#define EDGE_MQTT_PORT 1883
#define EDGE_MQTT_TOPIC "edge/property"
#define EDGE_MQTT_CMD_TOPIC "edge/cmd"
#define EDGE_MQTT_ACK_TOPIC "edge/ack"
#define EDGE_MQTT_DIAG_TOPIC "edge/diag"
#define APP_FW_VERSION "test"
#define configTICK_RATE_HZ 1000
#define LED0_IS_ON() 0
#define BEEP_IS_ON() 0
typedef void *TaskHandle_t;
volatile uint32_t g_eth_rx_cnt,g_eth_tx_ok,g_eth_tx_err,g_eth_last_st,g_eth_errcode;
#include "app_sntp.h"
void app_sntp_get_stats(app_sntp_stats_t *s){ *s=(app_sntp_stats_t){0}; }
int app_tasks_diag_json(char *p,size_t n){return snprintf(p,n,"\"heap_free\":1000");}
uint32_t app_ota_boot_state(void){return 0;}
uint32_t app_ota_boot_crc(void){return 0;}
uint32_t app_ota_boot_seq(void){return 0;}
int app_ota_pending(void){return 0;}
void app_ota_confirm_boot(void){}
#define CLOUD_KEEPALIVE_S 30
#define pvPortMalloc malloc
#define vPortFree free
#define pdMS_TO_TICKS(n) (n)
#define log_printf printf
#define ERR_OK 0
#define MQTT_CONNECT_ACCEPTED 0
#define MQTT_DATA_FLAG_LAST 1
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
typedef int err_t, mqtt_connection_status_t, mqtt_client_t, ip4_addr_t;
struct mqtt_connect_client_info_t { const char *client_id; int keep_alive; };
static uint32_t tick;
#define xTaskGetTickCount() tick
static int client;
#define mqtt_client_new() (&client)
#define mqtt_client_free(c) ((void)0)
#define mqtt_disconnect(c) ((void)0)
#define ip4addr_aton(...) 1
#define mqtt_client_connect(...) 0
#define mqtt_set_inpub_callback(...) ((void)0)
#define mqtt_subscribe(...) 0
static int reject;
static char payload[300];
static int mqtt_publish(mqtt_client_t *c, const char *topic, const char *data, u16_t len,
                        int qos, int retain, void (*cb)(void *, int), void *arg)
{
    if (!strcmp(topic,EDGE_MQTT_DIAG_TOPIC)) {
        assert(qos==0 && len<1000);
        cJSON *doc=cJSON_ParseWithLength(data,len);
        assert(doc && cJSON_GetObjectItem(doc,"sntp"));
        cJSON_Delete(doc);
        return 0;
    }
    assert(qos == 1 && len < sizeof(payload));
    memcpy(payload, data, len);
    payload[len] = 0;
    return reject;
}
#include "app_offline.c"
#include "app_pack.c"
#include "app_mqtt.c"
static uint8_t flash[W25_TOTAL_SIZE];
uint8_t w25_read(uint32_t a, uint8_t *p, uint32_t n) { memcpy(p, flash+a, n); return 0; }
uint8_t w25_erase_sector(uint32_t a) { memset(flash+a, 255, W25_SECTOR_SIZE); return 0; }
uint8_t w25_write(uint32_t a, const uint8_t *p, uint32_t n)
{
    while (n--) flash[a++] &= *p++;
    return 0;
}
int app_time_get_utc_frac(uint32_t *s, uint16_t *ms) { *s=1798164940; *ms=459; return 1; }
uint32_t app_cloud_get_pub_interval_s(void) { return 1; }
void app_cloud_handle_payload(const char *p, int n) {}
uint8_t app_sensor_fetch_latest(sensor_msg_t *m, uint32_t *seq, uint32_t *lost)
{
    *m = (sensor_msg_t){.seq=++*seq, .lux_valid=1, .lux=24, .press_valid=1, .press_pa=103090};
    return 1;
}
int main(void)
{
    memset(flash, 255, sizeof(flash));
    offline_cache_init();
    mqtt_conn_cb(NULL,NULL,0);
    assert(!app_mqtt_is_online());
    mqtt_sub_req_cb(s_client,0);
    assert(app_mqtt_is_online());
    tick=1000; app_mqtt_step(1);
    assert(strstr(payload,"\"temp\":\"null\"") && strstr(payload,"\"humi\":\"null\""));
    assert(strstr(payload,"\"lux\":\"24\"") && strstr(payload,"\"press\":\"1030.9\""));
    publish_done(&s_live,0);
    tick=2000; app_mqtt_step(1);
    assert(!offline_cache_count());
    app_mqtt_step(0); /* link lost before PUBACK */
    tick=3000; app_mqtt_step(0);
    offline_cache_init(); /* restart leaves a hole at end of sector */
    tick=4000; app_mqtt_step(0);
    assert(offline_cache_count()==3);
    mqtt_conn_cb(NULL,NULL,0);
    mqtt_sub_req_cb(s_client,0);
    app_mqtt_step(1);
    assert(strstr(payload,"\"replay\":true,\"id\":\"2\"") && offline_cache_count()==3);
    cJSON *doc=cJSON_Parse(payload);
    assert(doc); cJSON_Delete(doc);
    publish_done(&s_replay,-1);
    tick+=250; app_mqtt_step(1);
    assert(offline_cache_count()==3 && strstr(payload,"\"id\":\"2\""));
    publish_done(&s_replay,0);
    tick+=250; app_mqtt_step(1);
    assert(offline_cache_count()==2 && strstr(payload,"\"id\":\"3\""));
    publish_done(&s_replay,0);
    tick+=250; app_mqtt_step(1);
    assert(offline_cache_count()==1 && strstr(payload,"\"id\":\"4\""));
    publish_done(&s_replay,0); app_mqtt_step(1);
    offline_cache_init(); assert(!offline_cache_count());
    reject=-1; tick=5000; app_mqtt_step(1);
    assert(offline_cache_count()==1);
    for (unsigned i=1; i<OC_SLOTS; ++i) assert(offline_cache_push("{}",2)==0);
    assert(offline_cache_push("{}",2)==-2);
    assert(offline_cache_pop()==0 && offline_cache_push("{}",2)==-2);
    offline_cache_init(); assert(offline_cache_count()==OC_SLOTS-1);
    memset(flash,255,sizeof(flash));
    offline_cache_init();
    reject=0;
    tick=6000; app_mqtt_step(1);
    assert(s_live==TX_WAIT);
    char saved[APP_PACK_JSON_SIZE];
    strcpy(saved,s_json);
    tick+=1000; app_mqtt_step(1);
    assert(app_mqtt_is_online() && !strcmp(saved,s_json) && offline_cache_count()==1);
    tick+=24000; app_mqtt_step(1);
    assert(!app_mqtt_is_online() && offline_cache_count()==3);
    tick+=999; app_mqtt_step(1);
    assert(s_state==MQTT_ST_DISCONNECTED);
    ++tick; app_mqtt_step(1);
    assert(s_state==MQTT_ST_CONNECTING);
    mqtt_conn_cb(s_client,NULL,0);
    mqtt_sub_req_cb(s_client,-1);
    app_mqtt_step(1);
    assert(s_state==MQTT_ST_DISCONNECTED && s_retry_ms==2000);
    puts("PASS: sensor isolation, PUBACK, restart, FIFO, full ring");
}
