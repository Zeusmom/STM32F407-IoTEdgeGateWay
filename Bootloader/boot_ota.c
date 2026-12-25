#include "boot_ota.h"
#include "boot_flash.h"
#include "boot_w25q.h"
#include "stm32f4xx.h"

#define meta_read boot_w25q_read
#define meta_program boot_w25q_write
#define meta_erase boot_w25q_erase_sector
#include "ota_journal.h"

extern void boot_puts(const char *s);
static uint8_t chunk[4096];

static int verify(uint32_t base, uint32_t size, uint32_t expected)
{
    uint32_t vector[2], crc = 0xFFFFFFFFu;
    if (size < sizeof vector || size > OTA_APP_MAX) return -1;
    for (uint32_t off = 0; off < size; )
    {
        uint32_t n = size - off;
        if (n > sizeof chunk) n = sizeof chunk;
        if (base == OTA_APP_ADDR)
        {
            if (boot_flash_read(base + off, chunk, n)) return -1;
        }
        else if (boot_w25q_read(base + off, chunk, n)) return -1;
        if (!off)
        {
            memcpy(vector, chunk, sizeof vector);
            if (vector[0] <= 0x20000000u || vector[0] > 0x20020000u ||
                (vector[0] & 3u) || !(vector[1] & 1u) ||
                (vector[1] & ~1u) - OTA_APP_ADDR >= size) return -1;
        }
        crc = ota_crc32_update(crc, chunk, n);
        off += n;
        IWDG->KR = 0xAAAAu;
    }
    return (crc ^ 0xFFFFFFFFu) == expected ? 0 : -1;
}

static int backup(ota_meta_t *m)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t off = 0; off < OTA_APP_MAX; off += sizeof chunk)
    {
        if (boot_flash_read(OTA_APP_ADDR + off, chunk, sizeof chunk) ||
            boot_w25q_erase_sector(OTA_BACKUP_ADDR + off) ||
            boot_w25q_write(OTA_BACKUP_ADDR + off, chunk, sizeof chunk)) return -1;
        crc = ota_crc32_update(crc, chunk, sizeof chunk);
        IWDG->KR = 0xAAAAu;
    }
    m->backup_size = OTA_APP_MAX;
    m->backup_crc = crc ^ 0xFFFFFFFFu;
    return verify(OTA_BACKUP_ADDR, m->backup_size, m->backup_crc);
}

static int install(uint32_t src, uint32_t size, uint32_t crc)
{
    if (boot_flash_erase_app()) return -1;
    for (uint32_t off = 0; off < size; )
    {
        uint32_t n = size - off;
        if (n > sizeof chunk) n = sizeof chunk;
        if (boot_w25q_read(src + off, chunk, n) ||
            boot_flash_write(OTA_APP_ADDR + off, chunk, n)) return -1;
        off += n;
        IWDG->KR = 0xAAAAu;
    }
    return verify(OTA_APP_ADDR, size, crc);
}

static int rollback(ota_journal_t *j)
{
    ota_meta_t *m = &j->current;
    boot_puts("[BOOT] rollback\r\n");
    if (m->backup_size != OTA_APP_MAX ||
        verify(OTA_BACKUP_ADDR, m->backup_size, m->backup_crc) ||
        install(OTA_BACKUP_ADDR, m->backup_size, m->backup_crc) ||
        ota_commit(j, OTA_ST_ROLLED_BACK)) return 1;
    boot_puts("[BOOT] rollback done\r\n");
    return 0;
}

int boot_ota_try_update(void)
{
    ota_journal_t j;
    ota_meta_t *m = &j.current;
    if (ota_load(&j)) return 1;
    if (m->state == OTA_ST_TESTING) return rollback(&j);
    if (m->state != OTA_ST_READY) return 0;

    boot_puts("[BOOT] verify stage and backup\r\n");
    if (verify(OTA_STAGE_ADDR, m->fw_size, m->fw_crc) || backup(m))
    {
        boot_puts("[BOOT] update rejected, keeping app\r\n");
        (void)ota_commit(&j, OTA_ST_ERROR);
        return 0;
    }
    /* Replace both READY copies before erase. Any reset now restores the
     * verified backup, even in the middle of programming or restoring. */
    if (ota_commit(&j, OTA_ST_TESTING) || ota_commit(&j, OTA_ST_TESTING)) return 1;
    if (install(OTA_STAGE_ADDR, m->fw_size, m->fw_crc)) return rollback(&j);
    /* Cover hangs before the new app can initialize its own watchdog. */
    IWDG->KR = 0xCCCCu;
    IWDG->KR = 0x5555u;
    IWDG->PR = 4u;
    IWDG->RLR = 4000u;
    for (uint32_t guard = 1000000u; IWDG->SR; --guard)
        if (!guard) return 1;
    IWDG->KR = 0xAAAAu;
    boot_puts("[BOOT] trial boot\r\n");
    return 0;
}
