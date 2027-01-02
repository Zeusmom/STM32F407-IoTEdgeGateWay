/**
  ******************************************************************************
  * @file    test_ota_transport.c
  * @brief   应用端分块下载和启动确认的主机模拟
  *
  *  - 分段投递固件并截获应答，验证校验失败重传和重复块不会造成重复写入。
  *  - 模拟暂存区与元数据写入，检查最终回执、复位条件和试运行时间限制。
  ******************************************************************************
  */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_ota_transport.h"
#include "app_ota.h"
#include "bsp_log.h"
#include "ota_crc32.h"
#include "ota_meta.h"
#include "bsp_spi1_w25q.h"
#include "task.h"
#include "lwip/tcp.h"

#define TEST_IMAGE_SIZE (2u * OTA_CHUNK_SIZE + 37u)
#define TEST_STAGE_SIZE (OTA_STAGE_ADDR + 3u * W25_SECTOR_SIZE)

struct tcp_pcb {
    void *arg;
    tcp_recv_fn recv;
    tcp_err_fn error;
};

static struct tcp_pcb pcb;
static uint8_t image[TEST_IMAGE_SIZE];
static uint8_t stage[TEST_STAGE_SIZE];
static uint8_t frame[OTA_CHUNK_SIZE + 20u];
static uint32_t image_offset;
static uint32_t frame_offset;
static uint32_t frame_length;
static uint32_t ack_count;
static uint32_t ack_next;
static uint32_t tick;
static uint32_t progress_received;
static uint32_t progress_total;
static uint32_t stalled, resets, ack_status, stage_writes;
static int corrupt_first, duplicate_first, ready_failed;

void log_write(log_level_t level, const char *fmt, ...) { (void)level; (void)fmt; }
uint32_t app_health_stalled(void) { return stalled; }
void NVIC_SystemReset(void) { ++resets; }

uint8_t w25_erase_sector(uint32_t addr)
{
    assert(addr % W25_SECTOR_SIZE == 0 && addr + W25_SECTOR_SIZE <= sizeof stage);
    memset(stage + addr, 0xff, W25_SECTOR_SIZE);
    return W25_OK;
}

uint8_t w25_write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    assert((uint64_t)addr + len <= sizeof stage);
    if (addr >= OTA_STAGE_ADDR) ++stage_writes;
    else if (ready_failed && addr == OTA_META_B_ADDR) return 1u;
    for (uint32_t i = 0; i < len; ++i) stage[addr + i] &= buf[i];
    return W25_OK;
}

uint8_t w25_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    assert((uint64_t)addr + len <= sizeof stage);
    memcpy(buf, stage + addr, len);
    return W25_OK;
}

TickType_t xTaskGetTickCount(void)
{
    return tick;
}

void vTaskDelay(TickType_t ticks)
{
    tick += ticks;
}

int ip4addr_aton(const char *text, ip4_addr_t *addr)
{
    if (text == NULL || strcmp(text, "127.0.0.1") != 0) return 0;
    addr->addr = 1u;
    return 1;
}

struct tcp_pcb *tcp_new(void)
{
    memset(&pcb, 0, sizeof pcb);
    return &pcb;
}

void tcp_arg(struct tcp_pcb *p, void *arg) { p->arg = arg; }
void tcp_recv(struct tcp_pcb *p, tcp_recv_fn recv) { p->recv = recv; }
void tcp_err(struct tcp_pcb *p, tcp_err_fn error) { p->error = error; }
err_t tcp_close(struct tcp_pcb *p) { (void)p; return ERR_OK; }
void tcp_abort(struct tcp_pcb *p) { (void)p; }
void tcp_nagle_disable(struct tcp_pcb *p) { (void)p; }
void tcp_recved(struct tcp_pcb *p, u16_t len) { (void)p; (void)len; }
err_t tcp_output(struct tcp_pcb *p) { (void)p; return ERR_OK; }
uint8_t pbuf_free(struct pbuf *p) { (void)p; return 1u; }

err_t tcp_connect(struct tcp_pcb *p, const ip4_addr_t *addr, uint16_t port,
                  tcp_connected_fn connected)
{
    assert(addr->addr == 1u && port == 9000u);
    return connected(p->arg, p, ERR_OK);
}

err_t tcp_write(struct tcp_pcb *p, const void *data, uint16_t len, uint8_t flags)
{
    (void)p;
    (void)flags;
    assert(len == 16u);
    uint32_t ack[4];
    memcpy(ack, data, sizeof ack);
    assert(ack[0] == 0x4F544134u);
    ack_count++;
    ack_next = ack[2];
    ack_status = ack[3];
    if (ack_status == 3u)
    {
        assert(!ack[1] && !ack_next && !stage_writes);
        image_offset = 0;
    }
    else if (!ack[1] && duplicate_first)
    {
        assert(!ack_status && ack_next == OTA_CHUNK_SIZE);
        duplicate_first = 0;
        image_offset = 0;
    }
    if (ack_next == TEST_IMAGE_SIZE)
    {
        assert(ack[1] == 2u && !ack_status);
        if (app_ota_get_state() == APP_OTA_READY)
        {
            ota_meta_t ready;
            memcpy(&ready, stage + OTA_META_B_ADDR, sizeof ready);
            assert(ready.state == OTA_ST_READY && ready.fw_size == TEST_IMAGE_SIZE);
        }
    }
    return ERR_OK;
}

static void make_frame(void)
{
    uint32_t seq = image_offset / OTA_CHUNK_SIZE;
    uint16_t len = (uint16_t)(TEST_IMAGE_SIZE - image_offset);
    if (len > OTA_CHUNK_SIZE) len = OTA_CHUNK_SIZE;
    uint32_t magic = 0x4F544133u;
    uint16_t reserved = 0u;
    memcpy(frame, &magic, 4u);
    memcpy(frame + 4u, &seq, 4u);
    memcpy(frame + 8u, &image_offset, 4u);
    memcpy(frame + 12u, &len, 2u);
    memcpy(frame + 14u, &reserved, 2u);
    memcpy(frame + 16u, image + image_offset, len);
    uint32_t crc = ota_crc32_calc(frame, 16u + len);
    if (corrupt_first) { crc ^= 1u; corrupt_first = 0; }
    memcpy(frame + 16u + len, &crc, 4u);
    frame_offset = 0u;
    frame_length = 20u + len;
}

/* 逐段向注册的接收回调递送数据，模拟一次网络收包只带来部分帧内容的情形。 */
void network_poll(void)
{
    if (!pcb.recv || image_offset >= TEST_IMAGE_SIZE) return;
    if (frame_offset == frame_length) make_frame();
    uint32_t len = frame_length - frame_offset;
    if (len > 257u) len = 257u;
    struct pbuf p = { NULL, frame + frame_offset, (uint16_t)len };
    assert(pcb.recv != NULL);
    assert(pcb.recv(pcb.arg, &pcb, &p, ERR_OK) == ERR_OK);
    frame_offset += len;
    if (frame_offset == frame_length)
    {
        image_offset += frame_length - 20u;
    }
}

static void progress(uint32_t received, uint32_t total)
{
    progress_received = received;
    progress_total = total;
}

static void run_image(uint32_t crc, int fail_ready, uint32_t status)
{
    memset(stage, 0xff, sizeof stage);
    image_offset = frame_offset = frame_length = ack_count = stage_writes = resets = 0;
    ready_failed = fail_ready;
    app_ota_request("127.0.0.1", 9000u, TEST_IMAGE_SIZE, crc);
    assert(app_ota_pending());
    (void)app_ota_run();
    assert(ack_count == 3 && ack_status == status);
    assert(resets == (status == 0));
    assert(ack_next == (status ? 2u * OTA_CHUNK_SIZE : TEST_IMAGE_SIZE));
    assert(app_ota_get_state() == (status ? APP_OTA_ERROR : APP_OTA_READY));
}

static void test_trial(void)
{
    ota_meta_t m = { .magic = OTA_META_MAGIC, .seq = 15, .state = OTA_ST_TESTING };
    m.hdr_crc = ota_crc32_calc((const uint8_t *)&m, offsetof(ota_meta_t, hdr_crc));
    memset(stage, 0xff, sizeof stage);
    memcpy(stage + OTA_META_A_ADDR, &m, sizeof m);
    tick = 0;
    app_ota_boot_init();
    assert(app_ota_trial_active());
    tick = 19999;
    app_ota_confirm_boot();
    assert(app_ota_trial_active());
    tick = 20000;
    stalled = 1;
    app_ota_confirm_boot();
    assert(app_ota_trial_active());
    stalled = 0;
    tick = 90000;
    app_ota_confirm_boot();
    assert(app_ota_trial_expired() && app_ota_boot_state() == OTA_ST_TESTING);
    tick = 0;
    app_ota_boot_init();
    tick = 20000;
    app_ota_confirm_boot();
    assert(!app_ota_trial_active() && app_ota_boot_state() == OTA_ST_CONFIRMED);
    assert(app_ota_boot_seq() == 16);
}

int main(void)
{
    uint32_t crc;
    for (uint32_t i = 0u; i < TEST_IMAGE_SIZE; i++)
        image[i] = (uint8_t)(i * 17u);

    assert(ota_transport_download("127.0.0.1", 9000u, OTA_APP_MAX + 1u, progress, &crc) < 0);
    memset(stage, 0xff, sizeof stage);
    corrupt_first = duplicate_first = 1;
    assert(ota_transport_download("127.0.0.1", 9000u, TEST_IMAGE_SIZE,
                                  progress, &crc) == 0);
    assert((crc ^ 0xFFFFFFFFu) == ota_crc32_calc(image, TEST_IMAGE_SIZE));
    assert(memcmp(stage + OTA_STAGE_ADDR, image, TEST_IMAGE_SIZE) == 0);
    assert(progress_received == 2u * OTA_CHUNK_SIZE);
    assert(progress_total == TEST_IMAGE_SIZE);
    assert(ack_count == 4u && ack_next == 2u * OTA_CHUNK_SIZE && stage_writes == 3u);

    assert(ota_transport_send_ack(2u, TEST_IMAGE_SIZE, 0u) == 0);
    assert(ack_count == 5u && ack_next == TEST_IMAGE_SIZE);
    assert(ota_transport_closed_or_error() == 0);
    ota_transport_reset();
    crc ^= 0xFFFFFFFFu;
    run_image(crc ^ 1u, 0, 6u);
    run_image(crc, 1, 7u);
    run_image(crc, 0, 0u);
    test_trial();
    puts("PASS: OTA fragmented RX, retry, duplicate, CRC, READY, reset and trial gates");
    return 0;
}
