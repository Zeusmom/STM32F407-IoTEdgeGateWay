/**
  ******************************************************************************
  * @file    app_sntp.c
  * @brief   网口版 SNTP 授时实现
  *
  *  - 48 字节标准 SNTP 请求，模式 3（client）
  *  - 应答取 offset 40 的 Transmit Timestamp：40..43 为秒（减 1900~1970 的
  *    2208988800），44..47 为 1/2^32 秒的小数，换算成毫秒一起交给 app_time，
  *    用来把 RTC 对齐到真实秒边界（否则 RTC 会稳定慢 0~999ms）
  *  - 成功写 RTC（app_time_set_beijing，东八区），失败保留未授时状态
  *  - 无 DNS：直接连 app_config.h 里的公网 IPv4，逐个尝试
  ******************************************************************************
  */
#include "app_sntp.h"
#include "app_config.h"
#include "app_time.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx.h"
#include <string.h>

#if APP_NET_ETH
#include "lwip.h"
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip4_addr.h"

#define SNTP_TIMEOUT_MS    1500u
#define SNTP_EPOCH_DELTA   2208988800u    /* 1900-01-01 -> 1970-01-01 */
#define SNTP_PKT_LEN       48u

static const char *const k_ntp_ip[3] =
{
    NTP_IP_1, NTP_IP_2, NTP_IP_3
};

static volatile uint8_t  s_got;
static volatile uint32_t s_epoch;
static volatile uint16_t s_epoch_ms;      /* 秒内小数（毫秒），用于把 RTC 对齐到真实秒边界 */
static app_sntp_stats_t s_stats;

static void sntp_recv_cb(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                         const ip_addr_t *addr, u16_t port)
{
    uint8_t  buf[SNTP_PKT_LEN];
    uint32_t sec;
    uint32_t frac;

    (void)arg;
    (void)pcb;
    (void)addr;
    (void)port;

    if (p == NULL)
    {
        return;
    }
    if ((p->tot_len >= SNTP_PKT_LEN) &&
        (pbuf_copy_partial(p, buf, SNTP_PKT_LEN, 0u) == SNTP_PKT_LEN))
    {
        sec = ((uint32_t)buf[40] << 24) | ((uint32_t)buf[41] << 16) |
              ((uint32_t)buf[42] << 8)  |  (uint32_t)buf[43];
        if (sec > SNTP_EPOCH_DELTA)          /* 剥掉 1900~1970 段 */
        {
            /* 44..47 是 1/2^32 秒的小数部分，换算成毫秒（RTC 只到秒，靠它修毫秒锚点） */
            frac = ((uint32_t)buf[44] << 24) | ((uint32_t)buf[45] << 16) |
                   ((uint32_t)buf[46] << 8)  |  (uint32_t)buf[47];
            s_epoch_ms = (uint16_t)(((uint64_t)frac * 1000u) >> 32);
            s_epoch = sec - SNTP_EPOCH_DELTA;
            s_got = 1u;
        }
    }
    pbuf_free(p);
}

/* 单台服务器查询：成功返回 0 且已写 RTC */
static int sntp_query(const char *ip_str)
{
    ip4_addr_t      ip;
    struct udp_pcb *pcb;
    struct pbuf    *p;
    uint8_t         req[SNTP_PKT_LEN];
    uint32_t        t0;
    err_t           err;

    if (ip4addr_aton(ip_str, &ip) == 0)
    {
        return -1;
    }

    s_stats.requests++;
    pcb = udp_new();
    if (pcb == NULL)
    {
        s_stats.alloc_errors++;
        return -1;
    }
    udp_recv(pcb, sntp_recv_cb, NULL);

    p = pbuf_alloc(PBUF_TRANSPORT, SNTP_PKT_LEN, PBUF_RAM);
    if (p == NULL)
    {
        s_stats.alloc_errors++;
        udp_remove(pcb);
        return -1;
    }

    memset(req, 0, sizeof(req));
    req[0] = 0x1Bu;                   /* LI=0, VN=3, Mode=3(客户端) */
    memcpy(p->payload, req, SNTP_PKT_LEN);

    s_got = 0u;
    err = udp_sendto(pcb, p, &ip, NTP_PORT);
    /* udp_sendto() borrows the caller's pbuf; ownership remains here. */
    pbuf_free(p);
    s_stats.pbuf_frees++;
    if (err != ERR_OK)
    {
        s_stats.send_errors++;
        udp_remove(pcb);
        return -1;
    }
    s_stats.sent++;

    t0 = (uint32_t)xTaskGetTickCount();
    while ((s_got == 0u) &&
           (((uint32_t)xTaskGetTickCount() - t0) <= pdMS_TO_TICKS(SNTP_TIMEOUT_MS)))
    {
        MX_LWIP_Process();
        IWDG->KR = 0xAAAAu;
        vTaskDelay(1);
    }

    udp_remove(pcb);

    if (s_got == 0u)
    {
        s_stats.timeouts++;
        return -1;
    }
    s_stats.replies++;
    return (app_time_set_beijing_frac(s_epoch, s_epoch_ms) == 0) ? 0 : -1;
}

int app_sntp_sync(void)
{
    app_time_t t;

    for (uint32_t i = 0u; i < (uint32_t)(sizeof(k_ntp_ip) / sizeof(k_ntp_ip[0])); i++)
    {
        if (sntp_query(k_ntp_ip[i]) == 0)
        {
            if (app_time_get(&t))
            {
                log_printf("[NTP] synced %04u-%02u-%02u %02u:%02u:%02u\r\n",
                           (unsigned)t.year, (unsigned)t.month, (unsigned)t.day,
                           (unsigned)t.hour, (unsigned)t.min, (unsigned)t.sec);
            }
            return 0;
        }
    }

    log_printf("[NTP] sync failed (no reply)\r\n");
    return -1;
}

void app_sntp_get_stats(app_sntp_stats_t *out)
{
    if (out != NULL)
    {
        *out = s_stats;
    }
}

#else  /* !APP_NET_ETH：WiFi 版走 app_cloud 里的 AT 通道授时 */

int app_sntp_sync(void)
{
    return -1;
}

void app_sntp_get_stats(app_sntp_stats_t *out)
{
    if (out != NULL)
    {
        memset(out, 0, sizeof(*out));
    }
}

#endif /* APP_NET_ETH */
