#include "eth_sntp.h"
#include "app_config.h"
#include "app_time.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>
#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/ip4_addr.h"

#define SNTP_TIMEOUT_MS 1500u
#define SNTP_PERIOD_MS  60000u
#define SNTP_EPOCH_DELTA 2208988800u
#define SNTP_PACKET_SIZE 48u
#define SNTP_SERVER_COUNT 3u

static const char *const s_servers[SNTP_SERVER_COUNT] = {
    NTP_IP_1, NTP_IP_2, NTP_IP_3
};

static struct udp_pcb *s_pcb;
static ip4_addr_t s_server;
static uint8_t s_got_reply;
static uint32_t s_epoch;
static uint16_t s_epoch_ms;
static uint8_t s_server_index;
static uint32_t s_deadline;
static uint8_t s_wait_period;
static uint32_t s_finished_at;
static eth_sntp_stats_t s_stats;

static void receive_time(void *arg, struct udp_pcb *pcb, struct pbuf *packet,
                         const ip_addr_t *address, u16_t port)
{
    uint8_t bytes[SNTP_PACKET_SIZE];
    (void)arg;
    if (packet == NULL) return;
    /* Accept only a synchronized NTPv3/v4 server for the current query. */
    if (pcb == s_pcb && !s_got_reply && port == NTP_PORT &&
        address != NULL && ip_addr_cmp(address, &s_server) &&
        packet->tot_len >= SNTP_PACKET_SIZE &&
        pbuf_copy_partial(packet, bytes, SNTP_PACKET_SIZE, 0u) == SNTP_PACKET_SIZE &&
        (bytes[0] >> 6) != 3u && (bytes[0] & 7u) == 4u &&
        ((bytes[0] & 0x38u) == 0x18u || (bytes[0] & 0x38u) == 0x20u) &&
        bytes[1] > 0u && bytes[1] < 16u)
    {
        uint32_t seconds = ((uint32_t)bytes[40] << 24) |
                           ((uint32_t)bytes[41] << 16) |
                           ((uint32_t)bytes[42] << 8) | bytes[43];
        if (seconds > SNTP_EPOCH_DELTA)
        {
            uint32_t fraction = ((uint32_t)bytes[44] << 24) |
                                ((uint32_t)bytes[45] << 16) |
                                ((uint32_t)bytes[46] << 8) | bytes[47];
            s_epoch_ms = (uint16_t)(((uint64_t)fraction * 1000u) >> 32);
            s_epoch = seconds - SNTP_EPOCH_DELTA;
            s_got_reply = 1u;
        }
    }
    pbuf_free(packet);
}

static void close_query(void)
{
    if (s_pcb != NULL)
    {
        udp_remove(s_pcb);
        s_pcb = NULL;
    }
    s_got_reply = 0u;
}

static int start_query(uint32_t now)
{
    if (ip4addr_aton(s_servers[s_server_index], &s_server) == 0)
    {
        ++s_server_index;
        return -1;
    }

    ++s_stats.requests;
    s_pcb = udp_new();
    if (s_pcb == NULL)
    {
        ++s_stats.alloc_errors;
        ++s_server_index;
        return -1;
    }
    udp_recv(s_pcb, receive_time, NULL);

    struct pbuf *packet = pbuf_alloc(PBUF_TRANSPORT, SNTP_PACKET_SIZE, PBUF_RAM);
    if (packet == NULL)
    {
        ++s_stats.alloc_errors;
        close_query();
        ++s_server_index;
        return -1;
    }
    memset(packet->payload, 0, SNTP_PACKET_SIZE);
    ((uint8_t *)packet->payload)[0] = 0x1Bu;

    s_got_reply = 0u;
    err_t result = udp_sendto(s_pcb, packet, &s_server, NTP_PORT);
    /* udp_sendto() borrows the caller's pbuf for both success and failure. */
    pbuf_free(packet);
    ++s_stats.pbuf_frees;
    if (result != ERR_OK)
    {
        ++s_stats.send_errors;
        close_query();
        ++s_server_index;
        return -1;
    }

    ++s_stats.sent;
    s_deadline = now + pdMS_TO_TICKS(SNTP_TIMEOUT_MS);
    return 0;
}

int eth_sntp_step(uint8_t link_up)
{
    uint32_t now = xTaskGetTickCount();
    if (!link_up)
    {
        close_query();
        s_server_index = 0u;
        s_wait_period = 0u;
        return 0;
    }

    if (s_wait_period && now - s_finished_at < pdMS_TO_TICKS(SNTP_PERIOD_MS)) return 0;
    s_wait_period = 0u;
    if (s_got_reply)
    {
        close_query();
        ++s_stats.replies;
        int result = app_time_set_beijing_frac(s_epoch, s_epoch_ms);
        s_finished_at = now;
        s_wait_period = 1u;
        s_server_index = 0u;
        if (result == 0)
        {
            app_time_t local;
            if (app_time_get(&local))
            {
                log_printf("[NTP] synced %04u-%02u-%02u %02u:%02u:%02u\r\n",
                           (unsigned)local.year, (unsigned)local.month, (unsigned)local.day,
                           (unsigned)local.hour, (unsigned)local.min, (unsigned)local.sec);
            }
            return 1;
        }
        log_printf("[NTP] rtc set failed\r\n");
        return -1;
    }

    if (s_pcb != NULL)
    {
        if ((int32_t)(now - s_deadline) < 0) return 0;
        close_query();
        ++s_stats.timeouts;
        ++s_server_index;
    }

    while (s_server_index < SNTP_SERVER_COUNT)
    {
        if (start_query(now) == 0) return 0;
    }

    s_server_index = 0u;
    s_finished_at = now;
    s_wait_period = 1u;
    log_printf("[NTP] sync failed (no reply)\r\n");
    return -1;
}

void eth_sntp_get_stats(eth_sntp_stats_t *out)
{
    if (out != NULL) *out = s_stats;
}
