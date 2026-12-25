/**
  ******************************************************************************
  * @file    app_ota.c
  * @brief   OTA 下载实现
  *
  *  流程：
  *    1. 关闭当前 MQTT TCP 连接（AT+CIPCLOSE）
  *    2. 按固件大小预擦除 W25Q 暂存区（4KB 扇区）
  *    3. AT+CIPSTART 连接电脑固件服务器，普通模式 +IPD 接收
  *    4. 边收边写 W25Q、累计 CRC32
  *    5. CRC 通过后写元数据 READY，复位；Bootloader 负责搬运
  ******************************************************************************
  */
#include "app_ota.h"
#include "app_config.h"      /* APP_NET_ETH：决定走 AT 通道还是 lwIP 传输 */
#include "ota_meta.h"
#include "ota_crc32.h"
#include "bsp_esp8266.h"
#include "bsp_spi1_w25q.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define OTA_RX_TIMEOUT_MS   180000u
#define OTA_CHUNK_SIZE      4096u
#define OTA_PROGRESS_STEP   (16u * 1024u)
#define OTA_FRAME_MAGIC     0x4F544133u /* 'OTA3' */
#define OTA_ACK_MAGIC       0x4F544134u /* 'OTA4' */
#define OTA_FRAME_HEADER    16u
#define OTA_ACK_SIZE        16u

typedef struct
{
    char     host[64];
    uint16_t port;
    uint32_t size;
    uint32_t crc;
    uint8_t  pending;
} ota_request_t;

static ota_request_t s_req;
static volatile app_ota_state_t s_ota_state = APP_OTA_IDLE;
static volatile uint32_t s_ota_progress = 0u;
/* 1KB 接收缓冲放静态区，避免撑爆 cloud 任务 4KB 栈 */
static uint8_t s_rx_buf[OTA_CHUNK_SIZE];

#if APP_NET_ETH
/* ===================== 网口版传输层（lwIP raw TCP） =====================
 * tools/ota_server.py 是裸 TCP 流服务器：连上后对端持续推送固件字节，
 * 所以这里不需要 HTTP 报文，只把收到的数据塞进环形缓冲供主循环取用。 */
#include "lwip.h"
#include "lwip/tcp.h"
#include "lwip/ip4_addr.h"

#define OTA_ETH_RING_SIZE   16384u /* 与 TCP_WND 对齐，承接 Flash 写入期间的突发数据 */

static struct tcp_pcb  *s_pcb;
static uint8_t          s_ring[OTA_ETH_RING_SIZE];
static volatile uint32_t s_ring_head;
static volatile uint32_t s_ring_tail;
static volatile uint8_t  s_connected;
static volatile uint8_t  s_closed;
static volatile uint8_t  s_err;
static volatile uint8_t  s_err_code; /* 1=ring overflow, 2=TCP callback error */
static volatile uint32_t s_rx_callback_bytes;

static void ota_eth_close_pcb(void)
{
    if (s_pcb != NULL)
    {
        tcp_arg(s_pcb, NULL);
        tcp_recv(s_pcb, NULL);
        tcp_err(s_pcb, NULL);
        (void)tcp_close(s_pcb);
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
        ota_eth_close_pcb();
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
    /* 这里不调 tcp_recved：等主循环把数据取走后再确认，靠接收窗口反压发送端 */
    return ERR_OK;
}

static err_t ota_eth_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    (void)pcb;
    if (err == ERR_OK)
    {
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
    (void)err;
    s_pcb = NULL;
    s_err = 1u;
}

static int ota_eth_open(void)
{
    ip4_addr_t ip;
    uint32_t   t0;

    ota_eth_reset();

    if (ip4addr_aton(s_req.host, &ip) == 0)
    {
        log_printf("[OTA] eth bad ip\r\n");
        return -1;
    }

    s_pcb = tcp_new();
    if (s_pcb == NULL)
    {
        log_printf("[OTA] eth no pcb\r\n");
        return -1;
    }

    tcp_arg(s_pcb, NULL);
    tcp_recv(s_pcb, ota_eth_recv);
    tcp_err(s_pcb, ota_eth_err_cb);

    if (tcp_connect(s_pcb, &ip, s_req.port, ota_eth_connected) != ERR_OK)
    {
        log_printf("[OTA] eth connect call failed\r\n");
        ota_eth_reset();
        return -1;
    }

    t0 = (uint32_t)xTaskGetTickCount();
    while ((s_connected == 0u) && (s_err == 0u))
    {
        MX_LWIP_Process();
        if (((uint32_t)xTaskGetTickCount() - t0) > pdMS_TO_TICKS(8000u))
        {
            log_printf("[OTA] eth connect timeout\r\n");
            ota_eth_reset();
            return -1;
        }
        IWDG->KR = 0xAAAAu;
        vTaskDelay(1);
    }

    if (s_err != 0u)
    {
        log_printf("[OTA] eth connect err\r\n");
        ota_eth_reset();
        return -1;
    }

    log_printf("[OTA] eth connected\r\n");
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

    if ((n > 0) && (s_pcb != NULL))     /* 取走多少就确认多少，窗口随之恢复 */
    {
        /* ACK 已在 ota_eth_recv() 中按环形缓冲复制量发出。 */
    }
    return n;
}

static int ota_eth_read_exact(uint8_t *buf, uint32_t len)
{
    uint32_t done = 0u;
    uint32_t start = (uint32_t)xTaskGetTickCount();

    while (done < len)
    {
        int n;
        MX_LWIP_Process();
        if (s_err != 0u) return -2;
        n = ota_eth_read(buf + done, (int)(len - done));
        if (n > 0)
        {
            done += (uint32_t)n;
            start = (uint32_t)xTaskGetTickCount();
            continue;
        }
        if ((uint32_t)xTaskGetTickCount() - start > pdMS_TO_TICKS(OTA_RX_TIMEOUT_MS))
            return -1;
        if (s_closed != 0u && s_ring_head == s_ring_tail) return -3;
        IWDG->KR = 0xAAAAu;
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

static int ota_eth_download_chunked(uint32_t *out_crc)
{
    uint8_t header[OTA_FRAME_HEADER];
    uint8_t trailer[4];
    uint32_t got = 0u;
    uint32_t seq = 0u;
    uint32_t crc = 0xFFFFFFFFu;

    while (got < s_req.size)
    {
        uint32_t magic, frame_seq, offset, expected_crc;
        uint16_t len;
        int rc = ota_eth_read_exact(header, sizeof header);
        if (rc != 0)
        {
            log_printf("[OTA] chunk header failed rc=%d got=%lu\r\n",
                       rc, (unsigned long)got);
            return -1;
        }
        memcpy(&magic, header + 0u, 4u);
        memcpy(&frame_seq, header + 4u, 4u);
        memcpy(&offset, header + 8u, 4u);
        memcpy(&len, header + 12u, 2u);
        if (magic != OTA_FRAME_MAGIC || len == 0u || len > OTA_CHUNK_SIZE ||
            offset > s_req.size || len > s_req.size - offset)
        {
            (void)ota_eth_send_ack(frame_seq, got, 2u);
            log_printf("[OTA] chunk header invalid seq=%lu off=%lu len=%u\r\n",
                       (unsigned long)frame_seq, (unsigned long)offset, (unsigned)len);
            return -1;
        }
        if (ota_eth_read_exact(s_rx_buf, len) != 0 ||
            ota_eth_read_exact(trailer, sizeof trailer) != 0)
            return -1;

        uint32_t running = ota_crc32_update(0xFFFFFFFFu, header, sizeof header);
        running = ota_crc32_update(running, s_rx_buf, len) ^ 0xFFFFFFFFu;
        memcpy(&expected_crc, trailer, 4u);
        if (running != expected_crc)
        {
            (void)ota_eth_send_ack(frame_seq, got, 3u);
            log_printf("[OTA] chunk crc failed seq=%lu\r\n", (unsigned long)frame_seq);
            return -1;
        }
        if (frame_seq < seq && offset < got)
        {
            if (ota_eth_send_ack(frame_seq, got, 0u) != 0) return -1;
            continue; /* ACK lost: sender retransmitted the last block. */
        }
        if (frame_seq != seq || offset != got)
        {
            (void)ota_eth_send_ack(frame_seq, got, 4u);
            log_printf("[OTA] chunk order failed seq=%lu/%lu off=%lu/%lu\r\n",
                       (unsigned long)frame_seq, (unsigned long)seq,
                       (unsigned long)offset, (unsigned long)got);
            return -1;
        }
        if (w25_write(OTA_STAGE_ADDR + got, s_rx_buf, len) != W25_OK)
            return -1;
        crc = ota_crc32_update(crc, s_rx_buf, len);
        got += len;
        seq++;
        if (ota_eth_send_ack(frame_seq, got, 0u) != 0) return -1;
        s_ota_progress = (got * 100u) / s_req.size;
        if ((got % OTA_PROGRESS_STEP) < len || got == s_req.size)
            log_printf("[OTA] chunk rx %lu/%lu\r\n",
                       (unsigned long)got, (unsigned long)s_req.size);
        IWDG->KR = 0xAAAAu;
    }
    *out_crc = crc;
    return 0;
}
#endif /* APP_NET_ETH */

/* GUI 轮询用，只在本任务写、GUI 任务读 */

#define meta_read w25_read
#define meta_program w25_write
#define meta_erase w25_erase_sector
#include "ota_journal.h"

static volatile uint8_t trial;

void app_ota_boot_init(void)
{
    ota_journal_t j;
    trial = ota_load(&j) || j.current.state == OTA_ST_TESTING;
    if (trial) log_printf("[OTA] waiting for boot confirmation\r\n");
}

int app_ota_trial_expired(void)
{
    return trial && xTaskGetTickCount() >= pdMS_TO_TICKS(90000u);
}

static int meta_write(uint32_t state, uint32_t size, uint32_t crc)
{
    ota_journal_t j;
    if (ota_load(&j) || j.current.state == OTA_ST_TESTING) return -1;
    j.current.fw_size = size;
    j.current.fw_crc = crc;
    j.current.backup_size = j.current.backup_crc = 0;
    return ota_commit(&j, state);
}

void app_ota_confirm_boot(void)
{
    ota_journal_t j;
    if (!trial || xTaskGetTickCount() < pdMS_TO_TICKS(20000u) ||
        app_ota_trial_expired() || ota_load(&j)) return;
    if (j.current.state == OTA_ST_TESTING && ota_commit(&j, OTA_ST_CONFIRMED)) return;
    trial = 0;
    if (j.current.state == OTA_ST_CONFIRMED) log_printf("[OTA] boot confirmed\r\n");
}

void app_ota_request(const char *host, uint16_t port, uint32_t size, uint32_t crc)
{
    if (trial || s_req.pending || s_ota_state == APP_OTA_DOWNLOAD) return;
    if ((host == NULL) || (strlen(host) == 0u) || (strlen(host) >= sizeof(s_req.host)))
    {
        log_printf("[OTA] bad host\r\n");
        return;
    }
    if ((size == 0u) || (size > OTA_APP_MAX) || (port == 0u))
    {
        log_printf("[OTA] bad size/port\r\n");
        return;
    }

    memset(&s_req, 0, sizeof(s_req));
    strncpy(s_req.host, host, sizeof(s_req.host) - 1u);
    s_req.port = port;
    s_req.size = size;
    s_req.crc = crc;
    s_req.pending = 1u;
    s_ota_state = APP_OTA_IDLE;
    s_ota_progress = 0u;

    log_printf("[OTA] request %s:%u size=%lu crc=%08lX\r\n",
               s_req.host, (unsigned)s_req.port,
               (unsigned long)s_req.size, (unsigned long)s_req.crc);
}

int app_ota_pending(void)
{
    return (s_req.pending != 0u) ? 1 : 0;
}

app_ota_state_t app_ota_get_state(void)
{
    return s_ota_state;
}

uint32_t app_ota_get_progress(void)
{
    return s_ota_progress;
}

static int ota_fail(void)
{
#if APP_NET_ETH
    ota_eth_reset();
#else
    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 2000u);
    esp_flush();
    esp_clear_link_lost();
#endif
    s_ota_state = APP_OTA_ERROR;
    log_printf("[OTA] failed\r\n");
    return -1;
}

int app_ota_run(void)
{
#if !APP_NET_ETH
    char cmd[96];
#endif
    uint32_t sectors;
    uint32_t i;
    uint32_t got = 0u;
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t last_tick;
    uint32_t yield_cnt = 0u;

    s_req.pending = 0u;
    s_ota_state = APP_OTA_DOWNLOAD;
    s_ota_progress = 0u;

    log_printf("[OTA] start %s:%u size=%lu\r\n",
               s_req.host, (unsigned)s_req.port, (unsigned long)s_req.size);

#if !APP_NET_ETH
    /* 关闭 MQTT 连接，清掉旧数据 */
    esp_escape();
    esp_flush();
    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 2000u);
    esp_clear_link_lost();
    esp_flush();
#endif

    /* 先把元数据置 EMPTY：下载/擦除中途掉电时 Bootloader 不会误用旧 READY */
    if (meta_write(OTA_ST_EMPTY, 0u, 0u) != 0)
    {
        log_printf("[OTA] meta invalidate failed\r\n");
        return ota_fail();
    }

    /* 预擦除暂存区，避免下载过程中因擦除停顿导致串口缓冲溢出 */
    sectors = (s_req.size + W25_SECTOR_SIZE - 1u) / W25_SECTOR_SIZE;
    log_printf("[OTA] erase %lu sectors\r\n", (unsigned long)sectors);
    for (i = 0u; i < sectors; i++)
    {
        if (w25_erase_sector(OTA_STAGE_ADDR + i * W25_SECTOR_SIZE) != W25_OK)
        {
            log_printf("[OTA] erase failed @%lu\r\n", (unsigned long)i);
            return ota_fail();
        }
        if ((i % 16u) == 0u)
        {
            log_printf("[OTA] erase %lu/%lu\r\n", (unsigned long)i, (unsigned long)sectors);
        }
        IWDG->KR = 0xAAAAu;
    }

#if APP_NET_ETH
    if (ota_eth_open() != 0)
    {
        return ota_fail();
    }
#else
    (void)snprintf(cmd, sizeof(cmd), "AT+CIPSTART=\"TCP\",\"%s\",%u\r\n",
                   s_req.host, (unsigned)s_req.port);
    if (esp_cmd(cmd, "OK", 10000u) != 0)
    {
        log_printf("[OTA] tcp connect failed\r\n");
        return ota_fail();
    }
    esp_clear_link_lost();
#endif

    last_tick = (uint32_t)xTaskGetTickCount();
    while (got < s_req.size)
    {
        int n;

#if APP_NET_ETH
        /*
         * 网口版使用 OTA3 分块协议：每个 4KB 块必须收到设备 ACK
         * 后服务器才发送下一块。旧的 raw stream 路径不再使用。
         */
        if (ota_eth_download_chunked(&crc) != 0)
            return ota_fail();
        got = s_req.size;
        break;
#else
        esp_process();
        if (esp_mqtt_take_overflow())
        {
            log_printf("[OTA] rx overflow\r\n");
            return ota_fail();
        }

        n = esp_mqtt_read_buf(s_rx_buf, (int)sizeof(s_rx_buf));
#endif
        if (n > 0)
        {
            if (w25_write(OTA_STAGE_ADDR + got, s_rx_buf, (uint32_t)n) != W25_OK)
            {
                log_printf("[OTA] w25 write failed @%lu\r\n", (unsigned long)got);
                return ota_fail();
            }
            crc = ota_crc32_update(crc, s_rx_buf, (uint32_t)n);
            got += (uint32_t)n;
            s_ota_progress = (s_req.size != 0u) ? (got * 100u) / s_req.size : 100u;
            last_tick = (uint32_t)xTaskGetTickCount();

            if ((got == s_req.size) || ((got / OTA_PROGRESS_STEP) != ((got - (uint32_t)n) / OTA_PROGRESS_STEP)))
            {
                log_printf("[OTA] rx %lu/%lu\r\n", (unsigned long)got, (unsigned long)s_req.size);
            }

            /* 连续接收时也要让出 CPU，保证 wdg 任务能喂狗、GUI 能刷新 */
            if (++yield_cnt >= 8u)
            {
                yield_cnt = 0u;
                vTaskDelay(1);
            }
        }
        else
        {
            if ((uint32_t)xTaskGetTickCount() - last_tick > pdMS_TO_TICKS(OTA_RX_TIMEOUT_MS))
            {
                log_printf("[OTA] rx timeout at %lu cb=%lu ring=%lu/%lu\r\n",
                           (unsigned long)got,
                           (unsigned long)s_rx_callback_bytes,
                           (unsigned long)s_ring_head,
                           (unsigned long)s_ring_tail);
                return ota_fail();
            }
            vTaskDelay(1);
        }

#if APP_NET_ETH
        /* 对端 FIN 只代表发完了，环里可能还有没取走的尾巴：排空后再判失败 */
        if ((got < s_req.size) && (s_closed != 0u) && (s_ring_head == s_ring_tail))
        {
            log_printf("[OTA] eth closed at %lu\r\n", (unsigned long)got);
            return ota_fail();
        }
#else
        if ((got < s_req.size) && esp_take_link_lost())
        {
            log_printf("[OTA] link closed at %lu\r\n", (unsigned long)got);
            return ota_fail();
        }
#endif
        IWDG->KR = 0xAAAAu;
    }

    crc ^= 0xFFFFFFFFu;
#if APP_NET_ETH
    ota_eth_reset();
#else
    (void)esp_cmd("AT+CIPCLOSE\r\n", "OK", 2000u);
    esp_clear_link_lost();
    esp_flush();
#endif

    if (crc != s_req.crc)
    {
        log_printf("[OTA] crc mismatch got=%08lX want=%08lX\r\n",
                   (unsigned long)crc, (unsigned long)s_req.crc);
        s_ota_state = APP_OTA_ERROR;
        return -1;
    }

    if (meta_write(OTA_ST_READY, s_req.size, crc) != 0)
    {
        log_printf("[OTA] meta write failed\r\n");
        s_ota_state = APP_OTA_ERROR;
        return -1;
    }

    s_ota_progress = 100u;
    s_ota_state = APP_OTA_READY;
    log_printf("[OTA] ready, reboot to apply\r\n");
    vTaskDelay(pdMS_TO_TICKS(200));
    NVIC_SystemReset();

    return -1;
}
