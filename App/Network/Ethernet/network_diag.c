/**
  ******************************************************************************
  * @file    network_diag.c
  * @brief   汇总网关运行诊断并检查新固件的启动确认条件
  *
  *  - 上线时立即上报，此后每十秒汇总任务栈、堆、传感器、缓存和网络统计。
  *  - 仅在诊断提交成功、近期有有效板载采样且本会话实时上报已确认时尝试确认启动。
  ******************************************************************************
  */
#include "network_diag.h"
#include "runtime_config.h"
#include "app_config.h"
#include "app_msg.h"
#include "app_offline.h"
#include "app_ota.h"
#include "telemetry.h"
#include "app_tasks.h"
#include "eth_mqtt.h"
#include "eth_sntp.h"
#include "bsp_log.h"
#include "lwip/stats.h"
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"

static uint32_t s_diag_tick;
static uint32_t s_uptime_seconds;
static uint32_t s_sync_seconds;
static int s_sync_result = -1;
static uint8_t s_synced;
extern volatile uint32_t g_eth_rx_cnt;
extern volatile uint32_t g_eth_tx_ok;
extern volatile uint32_t g_eth_tx_err;
extern volatile uint32_t g_eth_last_st;
extern volatile uint32_t g_eth_errcode;

static int station_json(char *buf, size_t capacity, const char *key, unsigned addr,
                        const rs_poll_stats_t *s)
{
    return snprintf(buf, capacity,
        ",\"%s\":{\"addr\":%u,\"total\":%lu,\"ok\":%lu,\"timeout\":%lu,\"crc\":%lu,\"failures\":%u}",
        key, addr, (unsigned long)s->total, (unsigned long)s->ok,
        (unsigned long)s->timeout, (unsigned long)s->crc, (unsigned)s->failures);
}

void network_diag_step(uint32_t now, uint8_t online, int sync_result)
{
    static uint32_t anchor;
    static char json[1536];
    static uint8_t was_online;
    /* 只推进已经过完的整秒，保留余下节拍，避免频繁轮询时反复舍弃不足一秒的时间。 */
    uint32_t elapsed = (now - anchor) / configTICK_RATE_HZ;
    anchor += elapsed * configTICK_RATE_HZ;
    s_uptime_seconds += elapsed;
    if (sync_result != 0)
    {
        s_sync_result = sync_result > 0 ? 1 : 0;
        if (s_sync_result)
        {
            s_sync_seconds = s_uptime_seconds;
            s_synced = 1u;
        }
    }
    if (!online)
    {
        was_online = 0u;
        return;
    }
    if (was_online && now - s_diag_tick < pdMS_TO_TICKS(10000u)) return;
    was_online = 1u;
    s_diag_tick = now;

    sensor_msg_t message;
    /* 每次诊断都从序号零查询当前快照，是否新鲜取决于采样时间，而非上次诊断的读取位置。 */
    uint32_t sequence = 0u;
    int fresh = app_sensor_fetch_latest(&message, &sequence, NULL) &&
                now - message.tick_ms < pdMS_TO_TICKS(3000u);
    json[0] = '{';
    char *p = json + 1;
    size_t left = sizeof(json) - 1u;
    /* 每段格式化后都核对剩余空间，截断时放弃整份报文，避免发送不完整的对象。 */
    int n = app_tasks_diag_json(p, left);
    if (n <= 0 || (size_t)n >= left) return;
    p += n;
    left -= (size_t)n;
    if (fresh) {
        n = station_json(p, left, "rs_th", RS485_TH_ADDR, &message.rs_th_stats);
        if (n <= 0 || (size_t)n >= left) return;
        p += n;
        left -= (size_t)n;
        n = station_json(p, left, "rs_light", RS485_LUX_ADDR, &message.rs_light_stats);
        if (n <= 0 || (size_t)n >= left) return;
        p += n;
        left -= (size_t)n;
    }

#if LWIP_STATS && MEM_STATS
    uint32_t heap_free = (uint32_t)(lwip_stats.mem.avail - lwip_stats.mem.used);
    uint32_t heap_used = (uint32_t)lwip_stats.mem.used;
    uint32_t heap_peak = (uint32_t)lwip_stats.mem.max;
    uint32_t heap_errors = (uint32_t)lwip_stats.mem.err;
#else
    uint32_t heap_free = 0u, heap_used = 0u, heap_peak = 0u, heap_errors = 0u;
#endif
#if LWIP_STATS && MEMP_STATS
    uint32_t tcp_pcb = (uint32_t)lwip_stats.memp[MEMP_TCP_PCB]->used;
    uint32_t tcp_pcb_peak = (uint32_t)lwip_stats.memp[MEMP_TCP_PCB]->max;
    uint32_t tcp_seg = (uint32_t)lwip_stats.memp[MEMP_TCP_SEG]->used;
    uint32_t tcp_seg_peak = (uint32_t)lwip_stats.memp[MEMP_TCP_SEG]->max;
#else
    uint32_t tcp_pcb = 0u, tcp_pcb_peak = 0u, tcp_seg = 0u, tcp_seg_peak = 0u;
#endif
    eth_sntp_stats_t ntp;
    eth_sntp_get_stats(&ntp);
    int written = snprintf(p, left,
        ",\"fw\":\"%s\",\"uptime_s\":%lu,\"interval\":%u,\"cache\":%lu,"
        "\"capacity\":%lu,\"dropped\":%lu,\"reconnects\":%lu,"
        "\"sync_ok\":%d,\"sync_age_s\":%ld,\"aht20\":%d,\"bmp280\":%d,\"bh1750\":%d,"
        "\"ota_state\":%lu,\"ota_crc\":\"0x%08lX\",\"ota_seq\":%lu,"
        "\"lwip_heap\":{\"free\":%lu,\"used\":%lu,\"peak\":%lu,\"errors\":%lu},"
        "\"lwip_tcp\":{\"pcb\":%lu,\"pcb_peak\":%lu,\"seg\":%lu,\"seg_peak\":%lu},"
        "\"eth\":{\"rx\":%lu,\"tx\":%lu,\"tx_err\":%lu,\"last_st\":%lu,\"err\":%lu},"
        "\"last_disconnect\":\"%s\",\"sntp\":{\"req\":%lu,\"sent\":%lu,\"reply\":%lu,"
        "\"timeout\":%lu,\"send_err\":%lu,\"alloc_err\":%lu,\"pbuf_free\":%lu}}",
        APP_FW_VERSION, (unsigned long)s_uptime_seconds,
        (unsigned)runtime_config_interval_s(),
        (unsigned long)offline_cache_count(), (unsigned long)offline_cache_capacity(),
        (unsigned long)offline_cache_dropped(), (unsigned long)eth_mqtt_reconnects(),
        s_sync_result, s_synced ? (long)(s_uptime_seconds - s_sync_seconds) : -1L,
        fresh ? message.valid : -1, fresh ? message.press_valid : -1,
        fresh ? message.lux_valid : -1,
        (unsigned long)app_ota_boot_state(), (unsigned long)app_ota_boot_crc(),
        (unsigned long)app_ota_boot_seq(),
        (unsigned long)heap_free, (unsigned long)heap_used,
        (unsigned long)heap_peak, (unsigned long)heap_errors,
        (unsigned long)tcp_pcb, (unsigned long)tcp_pcb_peak,
        (unsigned long)tcp_seg, (unsigned long)tcp_seg_peak,
        (unsigned long)g_eth_rx_cnt, (unsigned long)g_eth_tx_ok,
        (unsigned long)g_eth_tx_err, (unsigned long)g_eth_last_st,
        (unsigned long)g_eth_errcode, eth_mqtt_last_disconnect(),
        (unsigned long)ntp.requests, (unsigned long)ntp.sent,
        (unsigned long)ntp.replies, (unsigned long)ntp.timeouts,
        (unsigned long)ntp.send_errors, (unsigned long)ntp.alloc_errors,
        (unsigned long)ntp.pbuf_frees);
    /* 诊断提交与实时属性确认是两个条件；启动时间和任务健康由升级模块再次检查。 */
    if (written <= 0 || (size_t)written >= left ||
        eth_mqtt_publish_diag(json, (uint16_t)(p - json + written)) != 0)
    {
        LOG_WARN("[DIAG] skipped\r\n");
    }
    else if (fresh && (message.valid || message.press_valid || message.lux_valid) &&
             telemetry_live_acked())
    {
        app_ota_confirm_boot();
    }
}
