/**
  ******************************************************************************
  * @file    test_sntp.c
  * @brief   非阻塞网络授时及资源释放的主机测试
  *
  *  - 通过可控节拍和模拟应答覆盖超时、服务器切换、断链和计数回绕。
  *  - 分别统计收发缓冲区和连接控制块，检查成功与失败路径能否释放资源。
  ******************************************************************************
  */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "app_config.h"

#define ERR_OK 0
#include "bsp_log.h"
void log_write(log_level_t level, const char *fmt, ...) { (void)level; (void)fmt; }
#define pdMS_TO_TICKS(n) (n)
#define xTaskGetTickCount() tick
#define ip_addr_cmp(a, b) (*(a) == *(b))
#define pbuf_copy_partial(p, b, n, o) (memcpy(b, (p)->payload + (o), n), (n))
#define pbuf_alloc(...) (mode == NO_PBUF ? NULL : (++tx, &sendbuf))
#define pbuf_free(p) ((p) == &sendbuf ? --tx : --rx)
#define udp_new() (mode == NO_PCB ? NULL : (++pcbs, &mock_pcb))
#define udp_remove(p) (--pcbs)
#define udp_recv(p, cb, arg) (on_reply = (cb))

typedef int err_t, ip_addr_t, ip4_addr_t;
typedef uint16_t u16_t;
struct udp_pcb { int unused; } mock_pcb;
struct pbuf { u16_t tot_len; uint8_t payload[48]; } sendbuf, recvbuf;
static void (*on_reply)(void *, struct udp_pcb *, struct pbuf *, const ip_addr_t *, u16_t);
enum { SUCCESS, TIMEOUT, SEND_ERR, NO_PBUF, NO_PCB, RTC_ERR };
static int mode, pcbs, tx, rx, rtc_sets;
static uint32_t tick;
static ip_addr_t peer;

static int ip4addr_aton(const char *text, ip4_addr_t *addr)
{
    *addr = !strcmp(text, NTP_IP_1) ? 1 : (!strcmp(text, NTP_IP_2) ? 2 : 3);
    return 1;
}
static err_t udp_sendto(struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    assert(pcb == &mock_pcb && pcbs == 1 && tx == 1 && port == 123);
    assert(p == &sendbuf && p->payload[0] == 0x1b);
    peer = *addr;
    return mode == SEND_ERR ? -1 : ERR_OK;
}

#include "eth_sntp.c"

int app_time_set_beijing_frac(uint32_t seconds, uint16_t ms)
{
    assert(seconds == 0xe1000000u - 2208988800u && ms == 500);
    assert(!pcbs && !tx && !rx);
    ++rtc_sets;
    return mode == RTC_ERR ? -1 : 0;
}
int app_time_get(app_time_t *t) { (void)t; return 0; }
static void reply(int source, int port, int len, uint8_t flags, uint8_t stratum)
{
    assert(pcbs == 1 && !tx && !rx);
    ++rx;
    recvbuf.tot_len = len;
    recvbuf.payload[0] = flags;
    recvbuf.payload[1] = stratum;
    recvbuf.payload[40] = 0xe1;
    recvbuf.payload[44] = 0x80;
    on_reply(NULL, &mock_pcb, &recvbuf, &source, port);
    assert(!rx);
}
int main(void)
{
    tick = UINT32_MAX - 59999u; /* 让首个六十秒截止时刻恰好回绕到零。 */
    for (mode = SUCCESS; mode <= NO_PCB; ++mode)
    {
        for (int i = 0; i < 1000; ++i)
        {
            int rc = eth_sntp_step(1);
            if (mode == SUCCESS)
            {
                assert(!rc && pcbs == 1 && !tx && peer == 1);
                reply(peer, 123, 48, 0x24, 1);
                assert(eth_sntp_step(1) == 1);
            }
            else if (mode == TIMEOUT)
            {
                for (int server = 1; server <= 3; ++server)
                {
                    assert(!rc && pcbs == 1 && !tx && peer == server);
                    tick += 1499;
                    assert(!eth_sntp_step(1) && peer == server);
                    ++tick;
                    rc = eth_sntp_step(1);
                }
                assert(rc == -1);
            }
            else assert(rc == -1);
            assert(!tx && !rx && !pcbs);
            tick += 59999;
            assert(!eth_sntp_step(1) && !pcbs);
            ++tick;
        }
    }
    eth_sntp_stats_t stats;
    eth_sntp_get_stats(&stats);
    assert(stats.pbuf_frees == stats.sent + stats.send_errors);
    assert(stats.replies == 1000 && stats.timeouts == 3000 && stats.send_errors == 3000);
    assert(stats.alloc_errors == 6000 && stats.requests == 13000 && rtc_sets == 1000);
    mode = RTC_ERR;
    assert(!eth_sntp_step(1));
    reply(peer + 1, 123, 48, 0x24, 1);
    reply(peer, 999, 48, 0x24, 1);
    reply(peer, 123, 47, 0x24, 1);
    reply(peer, 123, 48, 0x23, 1);
    reply(peer, 123, 48, 0xe4, 1);
    reply(peer, 123, 48, 0x24, 0);
    reply(peer, 123, 48, 0x24, 16);
    assert(!eth_sntp_step(1) && rtc_sets == 1000);
    reply(peer, 123, 48, 0x1c, 2);
    assert(eth_sntp_step(1) == -1 && rtc_sets == 1001);
    assert(!eth_sntp_step(0));
    tick = UINT32_MAX - 500;
    assert(!eth_sntp_step(1) && pcbs == 1);
    tick += 1500;
    assert(!eth_sntp_step(1) && peer == 2 && pcbs == 1);
    reply(peer, 123, 48, 0x24, 1);
    assert(!eth_sntp_step(0) && !pcbs && !tx && !rx);
    assert(!eth_sntp_step(1) && peer == 1 && rtc_sets == 1001);
    assert(!eth_sntp_step(0) && !pcbs);
    puts("PASS: nonblocking SNTP x5000, bad replies, link loss, wrap, PCB/pbuf cleanup");
    return 0;
}
