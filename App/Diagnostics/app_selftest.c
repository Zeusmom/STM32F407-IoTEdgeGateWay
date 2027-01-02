/**
  ******************************************************************************
  * @file    app_selftest.c
  * @brief   启动时验证外部闪存、串行存储器和静态内存
  *
  *  - 闪存仅在器件标识匹配后测试第零扇区，串行存储器只测试前八字节。
  *  - 外部静态内存测试会覆盖显示缓冲区，界面任务必须等整轮测试结束。
  ******************************************************************************
  */
#include "app_selftest.h"
#include "app_probe.h"
#include "FreeRTOS.h"
#include "task.h"
#include "bsp_log.h"

#include "bsp_spi1_w25q.h"
#include "bsp_i2c_at24c02.h"
#include "bsp_sram.h"
#include <string.h>

static volatile uint8_t s_selftest_done;

static void storage_selftest(void)
{
    /* 测试只使用预留的第零扇区和 EEPROM 前 8 字节。 */
    uint8_t id[3] = {0};
    probe_set(PROBE_STAGE, 10u);
    uint8_t ret = w25_read_jedec_id(id);
    probe_set(PROBE_STAGE, 11u);
    uint8_t id_ok = (ret == W25_OK && id[0] == 0xEF && id[1] == 0x40 && id[2] == 0x18);

    if (ret != W25_OK)
    {
        LOG_ERROR("[W25] SPI error, check wiring (PB3/4/5, PG8=CS)\r\n");
    }
    else
    {
        LOG_INFO("[W25] JEDEC ID: %02X %02X %02X %s\r\n", id[0], id[1], id[2],
                   id_ok ? "(W25Q128 OK)" : "(unexpected, check chip)");
    }

    if (id_ok)
    {
        static uint8_t wbuf[64], rbuf[64];
        for (uint32_t i = 0; i < sizeof(wbuf); i++)
        {
            wbuf[i] = (uint8_t)(i + 1);
        }

        probe_set(PROBE_STAGE, 12u);
        uint8_t err = w25_erase_sector(0);
        probe_set(PROBE_STAGE, 13u);
        if (err == W25_OK) { err = w25_write(0, wbuf, sizeof(wbuf)); }
        probe_set(PROBE_STAGE, 14u);
        if (err == W25_OK) { err = w25_read(0, rbuf, sizeof(rbuf)); }
        probe_set(PROBE_STAGE, 15u);

        if (err == W25_OK && memcmp(wbuf, rbuf, sizeof(wbuf)) == 0)
        {
            LOG_INFO("[W25] erase/write/read test PASS (64B @ sector 0)\r\n");
        }
        else
        {
            LOG_ERROR("[W25] erase/write/read test FAIL (err=%u)\r\n", err);
        }
    }

    static uint8_t aw[8] = {0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE};
    uint8_t ar[8] = {0};
    probe_set(PROBE_STAGE, 16u);
    uint8_t ret2 = at24c02_write(0x00, aw, sizeof(aw));
    probe_set(PROBE_STAGE, 17u);

    if (ret2 == AT24C02_OK)
    {
        ret2 = at24c02_read(0x00, ar, sizeof(ar));
        probe_set(PROBE_STAGE, 18u);
    }

    if (ret2 == AT24C02_OK && memcmp(aw, ar, sizeof(aw)) == 0)
    {
        LOG_INFO("[AT24C02] write/read test PASS (8B @ 0x00)\r\n");
    }
    else
    {
        LOG_ERROR("[AT24C02] test FAIL (err=%u, check PB8/PB9 pull-up)\r\n", ret2);
    }
}

void app_selftest_run(void)
{
    uint32_t fail_address = 0u;
    storage_selftest();
    /* 全区写入会覆盖显示缓冲，必须在界面初始化之前结束。 */
    probe_set(PROBE_STAGE, 5u);
    if (sram_selftest(&fail_address) == 0)
        LOG_INFO("[SRAM] 1MB walk test PASS\r\n");
    else
        LOG_ERROR("[SRAM] walk test FAIL @0x%08lX\r\n", (unsigned long)fail_address);
    /* 即使发现失配也要结束等待；测试结果通过日志报告，标志只用于同步访问顺序。 */
    s_selftest_done = 1u;
}

void app_selftest_wait(void)
{
    while (!s_selftest_done) vTaskDelay(pdMS_TO_TICKS(20u));
}
