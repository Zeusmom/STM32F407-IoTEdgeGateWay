/**
  ******************************************************************************
  * @file    test_boot.c
  * @brief   在主机内存中模拟引导程序安装和回滚
  *
  *  - 分别模拟片内应用区和外部闪存，用旧镜像比对恢复结果。
  *  - 覆盖正常确认、坏镜像、确认写入中断以及搬运或恢复时再次复位。
  ******************************************************************************
  */
/* 主机编译示例：gcc -O2 -Itests/ota -IBootloader -IApp/Ota tests/ota/test_boot.c App/Ota/ota_crc32.c -o test_boot */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include "boot_ota.c"

static uint8_t nor[OTA_BACKUP_ADDR + OTA_APP_MAX], flash[OTA_APP_MAX], old[OTA_APP_MAX];
static jmp_buf reset;
static int cut, erases, corrupt;
static const uint32_t size = 8201;
void boot_puts(const char *s) { (void)s; }
int boot_w25q_read(uint32_t a, uint8_t *p, uint32_t n)
{
    assert(a + n <= sizeof nor);
    memcpy(p, nor + a, n);
    return 0;
}
int boot_w25q_erase_sector(uint32_t a)
{
    assert(!(a % 4096) && a + 4096 <= sizeof nor);
    memset(nor + a, 255, 4096);
    return 0;
}
int boot_w25q_write(uint32_t a, const uint8_t *p, uint32_t n)
{
    assert(a + n <= sizeof nor);
    for (uint32_t i = 0; i < n; i++) nor[a+i] &= p[i];
    if (corrupt && a == OTA_BACKUP_ADDR) nor[a+30] ^= 1;
    return 0;
}
int boot_flash_read(uint32_t a, uint8_t *p, uint32_t n)
{
    memcpy(p, flash + (a - OTA_APP_ADDR), n);
    return 0;
}
int boot_flash_erase_app(void)
{
    erases++;
    memset(flash, 255, sizeof flash);
    return 0;
}
int boot_flash_write(uint32_t a, const uint8_t *p, uint32_t n)
{
    memcpy(flash + (a - OTA_APP_ADDR), p, n);
    if (cut && !--cut) longjmp(reset, 1);
    return 0;
}
static void setup(void)
{
    uint32_t vector[] = {0x20020000u, OTA_APP_ADDR + 101};
    memset(nor, 255, sizeof nor);
    memset(old, 42, sizeof old);
    memcpy(old, vector, sizeof vector);
    memcpy(flash, old, sizeof old);
    memcpy(nor + OTA_STAGE_ADDR, vector, sizeof vector);
    ota_journal_t j;
    assert(!ota_load(&j));
    j.current.fw_size = size;
    j.current.fw_crc = ota_crc32_calc(nor + OTA_STAGE_ADDR, size);
    assert(!ota_commit(&j, OTA_ST_READY));
    erases = cut = corrupt = 0;
}
static void expect(uint32_t state)
{
    ota_journal_t j;
    assert(!ota_load(&j) && j.current.state == state);
}
int main(void)
{
    ota_journal_t j;
    setup();
    assert(!boot_ota_try_update());
    expect(OTA_ST_TESTING);
    assert(!ota_load(&j) && !ota_commit(&j, OTA_ST_CONFIRMED));
    assert(!boot_ota_try_update() && erases == 1 && !memcmp(flash, nor + OTA_STAGE_ADDR, size));
    setup();
    nor[OTA_STAGE_ADDR+50] ^= 1;
    assert(!boot_ota_try_update() && !erases);
    setup();
    corrupt = 1;
    assert(!boot_ota_try_update() && !erases);
    setup();
    assert(!boot_ota_try_update());
    nor[OTA_BACKUP_ADDR+50] ^= 1;
    assert(boot_ota_try_update() && erases == 1);
    setup();
    assert(!boot_ota_try_update());
    assert(!ota_load(&j));
    memset(nor + j.next_addr, 255, 4096); /* 模拟确认记录写入中断 */
    assert(!boot_ota_try_update() && !memcmp(flash, old, sizeof old));
    expect(OTA_ST_ROLLED_BACK);
    setup();
    cut = 2;
    if (!setjmp(reset)) { boot_ota_try_update(); assert(0); }
    expect(OTA_ST_TESTING);
    cut = 120;
    if (!setjmp(reset)) { boot_ota_try_update(); assert(0); }
    expect(OTA_ST_TESTING);
    assert(!boot_ota_try_update() && !memcmp(flash, old, sizeof old));
    expect(OTA_ST_ROLLED_BACK);
    assert(!boot_ota_try_update() && erases == 3);
    puts("OTA boot simulation PASS");
}
