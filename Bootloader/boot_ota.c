/**
  ******************************************************************************
  * @file    boot_ota.c
  * @brief   Bootloader OTA 搬运实现
  *
  *  安全策略：
  *    - 先校验 W25Q 暂存固件 CRC，通过后才擦除应用区
  *    - 搬运后回读应用区再算 CRC，失败则保留 READY，下次启动重试
  *    - 擦除/编程循环持续喂 IWDG（应用可能已经开启看门狗）
  ******************************************************************************
  */
#include "boot_ota.h"
#include "boot_w25q.h"
#include "boot_flash.h"
#include "ota_meta.h"
#include "ota_crc32.h"
#include "stm32f4xx.h"
#include <stddef.h>
#include <string.h>

#define OTA_COPY_CHUNK     4096u
#define OTA_LOG_STEP       (32u * 1024u)

extern void boot_puts(const char *s);
extern void boot_puthex(uint32_t v);

/* Bootloader 栈只有 1KB，4KB 搬运缓冲必须放静态区 */
static uint8_t s_chunk[OTA_COPY_CHUNK];

static int meta_read(uint32_t addr, ota_meta_t *m)
{
    if (boot_w25q_read(addr, (uint8_t *)m, sizeof(*m)) != 0)
    {
        return 0;
    }
    if (m->magic != OTA_META_MAGIC)
    {
        return 0;
    }
    return (m->hdr_crc == ota_crc32_calc((const uint8_t *)m, offsetof(ota_meta_t, hdr_crc))) ? 1 : 0;
}

static int meta_pick(ota_meta_t *out)
{
    ota_meta_t a;
    ota_meta_t b;
    int va = meta_read(OTA_META_A_ADDR, &a);
    int vb = meta_read(OTA_META_B_ADDR, &b);

    if (va && vb)
    {
        *out = (a.seq >= b.seq) ? a : b;
        return 1;
    }
    if (va)
    {
        *out = a;
        return 1;
    }
    if (vb)
    {
        *out = b;
        return 1;
    }
    return 0;
}

static int meta_write_state(const ota_meta_t *cur, uint32_t state)
{
    ota_meta_t m = *cur;

    m.seq = cur->seq + 1u;
    m.state = state;
    m.hdr_crc = ota_crc32_calc((const uint8_t *)&m, offsetof(ota_meta_t, hdr_crc));

    if (boot_w25q_erase_sector(OTA_META_A_ADDR) != 0) return -1;
    if (boot_w25q_erase_sector(OTA_META_B_ADDR) != 0) return -1;
    if (boot_w25q_write(OTA_META_A_ADDR, (const uint8_t *)&m, sizeof(m)) != 0) return -1;
    if (boot_w25q_write(OTA_META_B_ADDR, (const uint8_t *)&m, sizeof(m)) != 0) return -1;
    return 0;
}

static int stage_crc(uint32_t size, uint32_t *out)
{
    uint32_t off = 0u;
    uint32_t crc = 0xFFFFFFFFu;

    while (off < size)
    {
        uint32_t n = size - off;
        if (n > sizeof(s_chunk))
        {
            n = sizeof(s_chunk);
        }
        if (boot_w25q_read(OTA_STAGE_ADDR + off, s_chunk, n) != 0)
        {
            return -1;
        }
        crc = ota_crc32_update(crc, s_chunk, n);
        off += n;
        IWDG->KR = 0xAAAAu;
    }

    *out = crc ^ 0xFFFFFFFFu;
    return 0;
}

static int app_crc(uint32_t size, uint32_t *out)
{
    uint32_t off = 0u;
    uint32_t crc = 0xFFFFFFFFu;

    while (off < size)
    {
        uint32_t n = size - off;
        if (n > sizeof(s_chunk))
        {
            n = sizeof(s_chunk);
        }
        memcpy(s_chunk, (const void *)(OTA_APP_ADDR + off), n);
        crc = ota_crc32_update(crc, s_chunk, n);
        off += n;
        IWDG->KR = 0xAAAAu;
    }

    *out = crc ^ 0xFFFFFFFFu;
    return 0;
}

static int vector_valid(void)
{
    uint32_t sp = *(volatile uint32_t *)OTA_APP_ADDR;
    uint32_t pc = *(volatile uint32_t *)(OTA_APP_ADDR + 4u);

    if ((sp < 0x20000000u) || (sp > 0x20020000u))
    {
        return 0;
    }
    if ((pc & 1u) == 0u)
    {
        return 0;
    }
    pc &= ~1u;
    if ((pc < OTA_APP_ADDR) || (pc >= (OTA_APP_ADDR + OTA_APP_MAX)))
    {
        return 0;
    }
    return 1;
}

int boot_ota_try_update(void)
{
    ota_meta_t m;
    uint32_t crc;
    uint32_t off;

    IWDG->KR = 0xAAAAu;
    boot_puts("[BOOT] ota check\r\n");

    if (!meta_pick(&m) || (m.state != OTA_ST_READY))
    {
        boot_puts("[BOOT] no ota\r\n");
        return 0;
    }

    boot_puts("[BOOT] ota READY size=0x");
    boot_puthex(m.fw_size);
    boot_puts(" crc=0x");
    boot_puthex(m.fw_crc);
    boot_puts("\r\n");

    if ((m.fw_size == 0u) || (m.fw_size > OTA_APP_MAX))
    {
        boot_puts("[BOOT] ota bad size\r\n");
        (void)meta_write_state(&m, OTA_ST_ERROR);
        return 0;
    }

    if (stage_crc(m.fw_size, &crc) != 0)
    {
        boot_puts("[BOOT] ota stage read fail\r\n");
        return 1;
    }
    if (crc != m.fw_crc)
    {
        boot_puts("[BOOT] ota crc mismatch\r\n");
        (void)meta_write_state(&m, OTA_ST_ERROR);
        return 0;
    }

    boot_puts("[BOOT] ota crc ok, erase app\r\n");
    if (boot_flash_erase_app() != 0)
    {
        boot_puts("[BOOT] ota erase fail\r\n");
        return 1;
    }

    for (off = 0u; off < m.fw_size; )
    {
        uint32_t n = m.fw_size - off;

        if (n > sizeof(s_chunk))
        {
            n = sizeof(s_chunk);
        }
        if (boot_w25q_read(OTA_STAGE_ADDR + off, s_chunk, n) != 0)
        {
            boot_puts("[BOOT] ota read fail\r\n");
            return 1;
        }
        if (boot_flash_write(OTA_APP_ADDR + off, s_chunk, n) != 0)
        {
            boot_puts("[BOOT] ota write fail\r\n");
            return 1;
        }
        off += n;

        if ((off == m.fw_size) || ((off / OTA_LOG_STEP) != ((off - n) / OTA_LOG_STEP)))
        {
            boot_puts("[BOOT] ota write 0x");
            boot_puthex(off);
            boot_puts("\r\n");
        }
        IWDG->KR = 0xAAAAu;
    }

    if (app_crc(m.fw_size, &crc) != 0 || crc != m.fw_crc)
    {
        boot_puts("[BOOT] ota verify fail\r\n");
        return 1;
    }
    if (!vector_valid())
    {
        boot_puts("[BOOT] ota vector invalid\r\n");
        return 1;
    }

    if (meta_write_state(&m, OTA_ST_DONE) != 0)
    {
        boot_puts("[BOOT] ota meta DONE fail\r\n");
    }
    boot_puts("[BOOT] ota done\r\n");
    return 0;
}
