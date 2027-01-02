/**
  ******************************************************************************
  * @file    ota_journal.h
  * @brief   升级元数据的双扇区读取与交替提交
  *
  *  - 按标识、头部校验和序号选出最新有效副本，下一次写入使用另一扇区。
  *  - 擦除、写入和回读检查全部成功后才切换当前记录，保留上一份可用状态。
  ******************************************************************************
  */
#ifndef OTA_JOURNAL_H
#define OTA_JOURNAL_H

#include "ota_meta.h"
#include "ota_crc32.h"
#include <stddef.h>
#include <string.h>

/* 应用和引导程序分别提供读写擦除接口，成功时返回零。 */
typedef struct {
    ota_meta_t current;
    uint32_t next_addr;
} ota_journal_t;

static int ota_valid(const ota_meta_t *m)
{
    return m->magic == OTA_META_MAGIC &&
           m->hdr_crc == ota_crc32_calc((const uint8_t *)m, offsetof(ota_meta_t, hdr_crc));
}

static int ota_load(ota_journal_t *j)
{
    ota_meta_t a, b;
    if (meta_read(OTA_META_A_ADDR, (uint8_t *)&a, sizeof a) ||
        meta_read(OTA_META_B_ADDR, (uint8_t *)&b, sizeof b)) return -1;
    memset(j, 0, sizeof *j);
    j->next_addr = OTA_META_A_ADDR;
    /* 两份记录都有效时按序号差的符号判断先后，相邻序号跨过零仍可选出新副本。 */
    if (ota_valid(&a) && (!ota_valid(&b) || (int32_t)(a.seq - b.seq) >= 0))
    {
        j->current = a;
        j->next_addr = OTA_META_B_ADDR;
    }
    else if (ota_valid(&b)) j->current = b;
    return 0;
}

/* 另一扇区通过回读校验前，保留最新有效记录所在的扇区。 */
static int ota_commit(ota_journal_t *j, uint32_t state)
{
    ota_meta_t m = j->current, check;
    uint32_t addr = j->next_addr;
    m.magic = OTA_META_MAGIC;
    m.seq++;
    m.state = state;
    m.hdr_crc = ota_crc32_calc((const uint8_t *)&m, offsetof(ota_meta_t, hdr_crc));
    if (meta_erase(addr) || meta_program(addr, (const uint8_t *)&m, sizeof m) ||
        meta_read(addr, (uint8_t *)&check, sizeof check) ||
        memcmp(&check, &m, sizeof m)) return -1;
    j->current = m;
    j->next_addr = addr == OTA_META_A_ADDR ? OTA_META_B_ADDR : OTA_META_A_ADDR;
    return 0;
}
#endif
