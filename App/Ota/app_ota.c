/**
  ******************************************************************************
  * @file    app_ota.c
  * @brief   固件暂存、整包校验与首次启动确认
  *
  *  流程：
  *    1. 网络任务独占 lwIP；OTA 下载期间继续轮询 MQTT
  *    2. 按固件大小预擦除 W25Q 暂存区（4KB 扇区）
  *    3. 通过 lwIP 原始接口接收分块协议帧
  *    4. 边收边写 W25Q、累计 CRC32
  *    5. CRC 通过后写元数据 READY，复位后由引导程序搬运
  ******************************************************************************
  */
#include "app_ota.h"
#include "app_health.h"
#include "app_ota_transport.h"
#include "ota_meta.h"
#include "ota_crc32.h"
#include "bsp_spi1_w25q.h"
#include "bsp_log.h"
#include "network_task.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx.h"
#include <stddef.h>
#include <string.h>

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

#define meta_read w25_read
#define meta_program w25_write
#define meta_erase w25_erase_sector
#include "ota_journal.h"

static volatile uint8_t trial;
static ota_meta_t boot_meta;
uint32_t app_ota_boot_state(void) { return boot_meta.state; }
uint32_t app_ota_boot_crc(void) { return boot_meta.fw_crc; }
uint32_t app_ota_boot_seq(void) { return boot_meta.seq; }

void app_ota_boot_init(void)
{
    ota_journal_t j;
    int rc = ota_load(&j);
    if (!rc) boot_meta = j.current;
    /* 读取元数据失败时也按试运行处理，防止尚未确认状态就接受下一次升级。 */
    trial = rc || boot_meta.state == OTA_ST_TESTING;
    LOG_INFO("[OTA] boot state=%lu crc=%08lX seq=%lu\r\n", (unsigned long)boot_meta.state,
               (unsigned long)boot_meta.fw_crc, (unsigned long)boot_meta.seq);
    if (trial) LOG_INFO("[OTA] waiting for boot confirmation\r\n");
}

int app_ota_trial_active(void)
{
    return trial;
}

int app_ota_trial_expired(void)
{
    return trial && xTaskGetTickCount() >= pdMS_TO_TICKS(90000u);
}

/* 试运行记录是引导程序的回滚依据，普通下载流程不能覆盖它。 */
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
    /* 最早在启动二十秒后确认；达到九十秒、任务停滞或无法读取元数据时均不提交。 */
    if (!trial || xTaskGetTickCount() < pdMS_TO_TICKS(20000u) ||
        app_ota_trial_expired() || app_health_stalled() || ota_load(&j)) return;
    if (j.current.state == OTA_ST_TESTING && ota_commit(&j, OTA_ST_CONFIRMED)) return;
    boot_meta = j.current;
    trial = 0;
    if (j.current.state == OTA_ST_CONFIRMED) LOG_INFO("[OTA] boot confirmed\r\n");
}

void app_ota_request(const char *host, uint16_t port, uint32_t size, uint32_t crc)
{
    if (trial || s_req.pending || s_ota_state == APP_OTA_DOWNLOAD || s_ota_state == APP_OTA_READY) return;
    if ((host == NULL) || (strlen(host) == 0u) || (strlen(host) >= sizeof(s_req.host)))
    {
        LOG_WARN("[OTA] bad host\r\n");
        return;
    }
    if ((size == 0u) || (size > OTA_APP_MAX) || (port == 0u))
    {
        LOG_WARN("[OTA] bad size/port\r\n");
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

    LOG_INFO("[OTA] request %s:%u size=%lu crc=%08lX\r\n",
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

static void ota_progress_update(uint32_t received, uint32_t total)
{
    s_ota_progress = total != 0u ? (received * 100u) / total : 0u;
}

static int ota_fail(void)
{
    ota_transport_reset();
    s_ota_state = APP_OTA_ERROR;
    LOG_ERROR("[OTA] failed\r\n");
    return -1;
}

int app_ota_run(void)
{
    /* 先减一再整除，镜像恰好占满整数个块时仍得到从零开始的最后一块编号。 */
    uint32_t final_seq = (s_req.size - 1u) / OTA_CHUNK_SIZE;
    uint32_t sectors;
    uint32_t i;
    uint32_t crc = 0xFFFFFFFFu;

    s_req.pending = 0u;
    s_ota_state = APP_OTA_DOWNLOAD;
    s_ota_progress = 0u;

    LOG_INFO("[OTA] start %s:%u size=%lu\r\n",
               s_req.host, (unsigned)s_req.port, (unsigned long)s_req.size);

    /* 先把元数据置 EMPTY：下载/擦除中途掉电时引导程序不会误用旧的就绪记录 */
    if (meta_write(OTA_ST_EMPTY, 0u, 0u) != 0)
    {
        LOG_ERROR("[OTA] meta invalidate failed\r\n");
        return ota_fail();
    }

    /* 建立 TCP 连接前预擦除暂存区，每擦完一个扇区轮询一次网络。 */
    sectors = (s_req.size + W25_SECTOR_SIZE - 1u) / W25_SECTOR_SIZE;
    LOG_INFO("[OTA] erase %lu sectors\r\n", (unsigned long)sectors);
    for (i = 0u; i < sectors; i++)
    {
        if (w25_erase_sector(OTA_STAGE_ADDR + i * W25_SECTOR_SIZE) != W25_OK)
        {
            LOG_ERROR("[OTA] erase failed @%lu\r\n", (unsigned long)i);
            return ota_fail();
        }
        if ((i % 16u) == 0u)
        {
            LOG_DEBUG("[OTA] erase %lu/%lu\r\n", (unsigned long)i, (unsigned long)sectors);
        }
        network_poll();
    }

    if (ota_transport_download(s_req.host, s_req.port, s_req.size, ota_progress_update, &crc) != 0) return ota_fail();

    /* 传输层累计的是固件数据本身，最终取反后再与命令中的整包校验值比较。 */
    crc ^= 0xFFFFFFFFu;
    if (crc != s_req.crc)
    {
        LOG_ERROR("[OTA] crc mismatch got=%08lX want=%08lX\r\n",
                   (unsigned long)crc, (unsigned long)s_req.crc);
        (void)ota_transport_send_ack(final_seq, final_seq * OTA_CHUNK_SIZE, 6u);
        return ota_fail();
    }

    if (meta_write(OTA_ST_READY, s_req.size, crc) != 0)
    {
        LOG_ERROR("[OTA] meta write failed\r\n");
        (void)ota_transport_send_ack(final_seq, final_seq * OTA_CHUNK_SIZE, 7u);
        return ota_fail();
    }

    s_ota_progress = 100u;
    s_ota_state = APP_OTA_READY;
    /* READY 已落盘，即使最终 ACK 丢失也必须继续复位。 */
    if (ota_transport_send_ack(final_seq, s_req.size, 0u))
        LOG_ERROR("[OTA] final ACK failed\r\n");
    uint32_t t = xTaskGetTickCount();
    while (!ota_transport_closed_or_error() && xTaskGetTickCount() - t < pdMS_TO_TICKS(500))
    {
        network_poll();
        vTaskDelay(1);
    }
    ota_transport_reset();
    LOG_INFO("[OTA] ready, reboot to apply\r\n");
    vTaskDelay(pdMS_TO_TICKS(200));
    NVIC_SystemReset();

    return -1;
}
