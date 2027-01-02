/**
  ******************************************************************************
  * @file    app_ota_transport.c
  * @brief   通过 TCP 接收分块固件并写入外部闪存暂存区
  *
  *  - 接收回调将字节放入环形缓冲区，读取端按帧头、数据和校验值重新组帧。
  *  - 按序校验、写入并回读，每块最多 4096 字节；重复块只补发回执。
  *  - 最后一块由升级模块在整包校验和元数据提交成功后确认。
  ******************************************************************************
  */
#include "app_ota_transport.h"
#include "ota_meta.h"
#include "ota_crc32.h"
#include "bsp_spi1_w25q.h"
#include "bsp_log.h"
#include "network_task.h"
#include "lwip/tcp.h"
#include "lwip/ip4_addr.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define OTA_RX_TIMEOUT_MS   5000u
#define OTA_PROGRESS_STEP   (16u * 1024u)
#define OTA_FRAME_MAGIC     0x4F544133u
#define OTA_ACK_MAGIC       0x4F544134u
#define OTA_FRAME_HEADER    16u
#define OTA_ACK_SIZE        16u

typedef struct { char host[64]; uint16_t port; uint32_t size; } ota_transport_request_t;
static ota_transport_request_t t_req;

#define OTA_ETH_RING_SIZE   8192u /* chunk1 同时只在途一个 4116 B 帧 */
static uint8_t s_rx_buf[OTA_CHUNK_SIZE];
static uint8_t s_verify[OTA_CHUNK_SIZE];
static struct tcp_pcb  *s_pcb;
static uint8_t          s_ring[OTA_ETH_RING_SIZE];
static volatile uint32_t s_ring_head;
static volatile uint32_t s_ring_tail;
static volatile uint8_t  s_connected;
static volatile uint8_t  s_closed;
static volatile uint8_t  s_err;
static volatile uint8_t  s_err_code; /* 1 为环形缓冲溢出，2 为 TCP 回调错误 */
static volatile uint32_t s_rx_callback_bytes;

static void ota_eth_close_pcb(void)
{
    if (s_pcb != NULL)
    {
        tcp_arg(s_pcb, NULL);
        tcp_recv(s_pcb, NULL);
        tcp_err(s_pcb, NULL);
        if (tcp_close(s_pcb) != ERR_OK) tcp_abort(s_pcb);
        s_pcb = NULL;
    }
}

static void ota_eth_reset(void)
{
    ota_eth_close_pcb();
    s_ring_head = 0u;
    s_ring_tail = 0u;
    s_connected = 0u;
    s_closed    = 0u;
    s_err       = 0u;
    s_err_code  = 0u;
    s_rx_callback_bytes = 0u;
}

static err_t ota_eth_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg;

    if (p == NULL)                       /* 对端关闭 */
    {
        s_closed = 1u;
        return ERR_OK;
    }
    if (err != ERR_OK)
    {
        s_err = 1u;
        s_err_code = 2u;
        pbuf_free(p);
        return ERR_OK;
    }

    uint16_t copied = 0u;
    for (struct pbuf *q = p; q != NULL; q = q->next)
    {
        const uint8_t *d = (const uint8_t *)q->payload;
        for (u16_t i = 0u; i < q->len; i++)
        {
            uint32_t next = (s_ring_head + 1u) % OTA_ETH_RING_SIZE;
            if (next == s_ring_tail)      /* 主循环没跟上：丢弃并报错，宁可重试也不写脏数据 */
            {
                s_err = 1u;
                s_err_code = 1u;
                break;
            }
            s_ring[s_ring_head] = d[i];
            s_ring_head = next;
            copied++;
            s_rx_callback_bytes++;
        }
    }
    /*
     * 环形缓冲就是应用层已接收的存储。此处立即确认已复制的字节，
     * 不要等 W25Q 同步写入结束，否则发送端会长时间等待 TCP ACK。
     */
    if (copied != 0u)
    {
        tcp_recved(pcb, copied);
    }
    pbuf_free(p);
    return ERR_OK;
}

static err_t ota_eth_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err == ERR_OK)
    {
        tcp_nagle_disable(pcb);
        s_connected = 1u;
    }
    else
    {
        s_err = 1u;
    }
    return ERR_OK;
}

static void ota_eth_err_cb(void *arg, err_t err)
{
    (void)arg;
    s_err_code = (uint8_t)(-err);
    s_pcb = NULL;
    s_err = 1u;
}

static int ota_eth_open(void)
{
    ip4_addr_t ip;
    uint32_t   t0;

    ota_eth_reset();

    if (ip4addr_aton(t_req.host, &ip) == 0)
    {
        LOG_WARN("[OTA] eth bad ip\r\n");
        return -1;
    }

    s_pcb = tcp_new();
    if (s_pcb == NULL)
    {
        LOG_ERROR("[OTA] eth no pcb\r\n");
        return -1;
    }

    tcp_arg(s_pcb, NULL);
    tcp_recv(s_pcb, ota_eth_recv);
    tcp_err(s_pcb, ota_eth_err_cb);

    if (tcp_connect(s_pcb, &ip, t_req.port, ota_eth_connected) != ERR_OK)
    {
        LOG_ERROR("[OTA] eth connect call failed\r\n");
        ota_eth_reset();
        return -1;
    }

    t0 = (uint32_t)xTaskGetTickCount();
    while ((s_connected == 0u) && (s_err == 0u))
    {
        network_poll();
        if (((uint32_t)xTaskGetTickCount() - t0) > pdMS_TO_TICKS(3000u))
        {
            LOG_ERROR("[OTA] eth connect timeout\r\n");
            ota_eth_reset();
            return -1;
        }
        vTaskDelay(1);
    }

    if (s_err != 0u)
    {
        LOG_ERROR("[OTA] eth connect err\r\n");
        ota_eth_reset();
        return -1;
    }

    LOG_INFO("[OTA] eth connected\r\n");
    return 0;
}

static int ota_eth_read(uint8_t *buf, int cap)
{
    int n = 0;

    while ((n < cap) && (s_ring_tail != s_ring_head))
    {
        buf[n++] = s_ring[s_ring_tail];
        s_ring_tail = (s_ring_tail + 1u) % OTA_ETH_RING_SIZE;
    }

    return n;
}

/* 同一帧的帧头、数据和校验尾部共用起始时刻，避免每收到一小段就重新计时。 */
static int ota_eth_read_exact(uint8_t *buf, uint32_t len, uint32_t start)
{
    uint32_t done = 0u;

    while (done < len)
    {
        int n;
        network_poll();
        if ((uint32_t)xTaskGetTickCount() - start > pdMS_TO_TICKS(OTA_RX_TIMEOUT_MS))
            return -1;
        if (s_err != 0u) return -2;
        n = ota_eth_read(buf + done, (int)(len - done));
        if (n > 0)
        {
            done += (uint32_t)n;
            continue;
        }
        if (s_closed != 0u && s_ring_head == s_ring_tail) return -3;
        vTaskDelay(1);
    }
    return 0;
}

static int ota_eth_send_ack(uint32_t seq, uint32_t next, uint32_t status)
{
    uint8_t ack[OTA_ACK_SIZE];
    memcpy(ack + 0u, &((uint32_t){OTA_ACK_MAGIC}), 4u);
    memcpy(ack + 4u, &seq, 4u);
    memcpy(ack + 8u, &next, 4u);
    memcpy(ack + 12u, &status, 4u);
    if (s_pcb == NULL ||
        tcp_write(s_pcb, ack, sizeof ack, TCP_WRITE_FLAG_COPY) != ERR_OK ||
        tcp_output(s_pcb) != ERR_OK)
        return -1;
    return 0;
}

static int ota_eth_download_chunked(uint32_t *out_crc, ota_transport_progress_fn progress)
{
    uint8_t header[OTA_FRAME_HEADER];
    uint8_t trailer[4];
    uint32_t got = 0u;
    uint32_t seq = 0u;
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t last_crc = 0, retries = 0, bad_frames = 0;
    uint32_t begin = xTaskGetTickCount(), flash_ticks = 0;

    if (ota_eth_open()) return -1;
    while (got < t_req.size)
    {
        uint32_t start = xTaskGetTickCount();
        uint32_t magic, frame_seq, offset, expected_crc;
        uint16_t len;
        if (start - begin > pdMS_TO_TICKS(90000u)) return -1;
        int rc = ota_eth_read_exact(header, sizeof header, start);
        if (rc) goto reconnect;
        memcpy(&magic, header + 0u, 4u);
        memcpy(&frame_seq, header + 4u, 4u);
        memcpy(&offset, header + 8u, 4u);
        memcpy(&len, header + 12u, 2u);
        /* 序号、偏移和实际剩余长度必须相互吻合，只有最后一块允许短于固定块长。 */
        if (magic != OTA_FRAME_MAGIC || header[14] || header[15] ||
            offset >= t_req.size || offset % OTA_CHUNK_SIZE ||
            frame_seq != offset / OTA_CHUNK_SIZE ||
            len != (t_req.size - offset < OTA_CHUNK_SIZE ? t_req.size - offset : OTA_CHUNK_SIZE))
        {
            (void)ota_eth_send_ack(frame_seq, got, 2u);
            LOG_WARN("[OTA] chunk header invalid seq=%lu off=%lu len=%u\r\n",
                       (unsigned long)frame_seq, (unsigned long)offset, (unsigned)len);
            return -1;
        }
        rc = ota_eth_read_exact(s_rx_buf, len, start);
        if (!rc) rc = ota_eth_read_exact(trailer, sizeof trailer, start);
        if (rc) goto reconnect;

        /* 分块校验覆盖帧头和数据；整包校验只累计已写入且回读一致的固件数据。 */
        uint32_t running = ota_crc32_update(0xFFFFFFFFu, header, sizeof header);
        running = ota_crc32_update(running, s_rx_buf, len) ^ 0xFFFFFFFFu;
        memcpy(&expected_crc, trailer, 4u);
        if (running != expected_crc)
        {
            LOG_ERROR("[OTA] chunk crc failed seq=%lu\r\n", (unsigned long)frame_seq);
            if (ota_eth_send_ack(frame_seq, got, 3u) || ++bad_frames > 2u) return -1;
            continue;
        }
        /* 只接受紧邻的上一块且偏移终点和校验值相同，补发确认时不重复写入或推进进度。 */
        if (seq && frame_seq == seq - 1u && offset + len == got && expected_crc == last_crc)
        {
            rc = ota_eth_send_ack(frame_seq, got, 0u);
            if (rc) goto reconnect;
            continue; /* 回执丢失时发送端会重传上一块。 */
        }
        if (frame_seq != seq || offset != got)
        {
            (void)ota_eth_send_ack(frame_seq, got, 4u);
            LOG_ERROR("[OTA] chunk order failed seq=%lu/%lu off=%lu/%lu\r\n",
                       (unsigned long)frame_seq, (unsigned long)seq,
                       (unsigned long)offset, (unsigned long)got);
            return -1;
        }
        uint32_t writing = xTaskGetTickCount();
        if (w25_write(OTA_STAGE_ADDR + got, s_rx_buf, len) != W25_OK ||
            w25_read(OTA_STAGE_ADDR + got, s_verify, len) != W25_OK ||
            memcmp(s_rx_buf, s_verify, len))
        {
            (void)ota_eth_send_ack(frame_seq, got, 5u);
            LOG_ERROR("[OTA] W25 verify fail @%lu\r\n", (unsigned long)got);
            return -1;
        }
        flash_ticks += xTaskGetTickCount() - writing;
        crc = ota_crc32_update(crc, s_rx_buf, len);
        last_crc = expected_crc;
        bad_frames = 0;
        got += len;
        seq++;
        /* 最后一块的 ACK 必须等整包 CRC 与 READY 回读成功。 */
        if (got < t_req.size)
        {
            rc = ota_eth_send_ack(frame_seq, got, 0u);
            if (rc) goto reconnect;
            if (progress != NULL) progress(got, t_req.size);
        }
        if ((got % OTA_PROGRESS_STEP) < len || got == t_req.size)
            LOG_INFO("[OTA] rx %lu/%lu total=%lu ms flash=%lu ms\r\n",
                       (unsigned long)got, (unsigned long)t_req.size,
                       (unsigned long)(xTaskGetTickCount() - begin) * portTICK_PERIOD_MS,
                       (unsigned long)flash_ticks * portTICK_PERIOD_MS);
        continue;

reconnect:
        LOG_WARN("[OTA] retry seq=%lu rc=%d err=%u rx=%lu\r\n",
                   (unsigned long)seq, rc, (unsigned)s_err_code, (unsigned long)s_rx_callback_bytes);
        /* 保留已校验的偏移和累计 CRC；丢弃断线时的半帧。 */
        do {
            if (++retries > 2u) return -1;
            vTaskDelay(pdMS_TO_TICKS(100));
        } while (ota_eth_open() != 0);
    }
    *out_crc = crc;
    return 0;
}


int ota_transport_download(const char *host, uint16_t port, uint32_t size,
                           ota_transport_progress_fn progress, uint32_t *out_crc)
{
    if (host == NULL || out_crc == NULL || strlen(host) == 0u || strlen(host) >= sizeof t_req.host ||
        port == 0u || size == 0u || size > OTA_APP_MAX) return -1;
    memset(&t_req, 0, sizeof t_req);
    memcpy(t_req.host, host, strlen(host));
    t_req.port = port;
    t_req.size = size;
    return ota_eth_download_chunked(out_crc, progress);
}

void ota_transport_reset(void)
{
    ota_eth_reset();
    memset(&t_req, 0, sizeof t_req);
}

int ota_transport_send_ack(uint32_t seq, uint32_t next, uint32_t status)
{
    return ota_eth_send_ack(seq, next, status);
}

int ota_transport_closed_or_error(void)
{
    return s_closed != 0u || s_err != 0u;
}
