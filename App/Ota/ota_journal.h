#ifndef OTA_JOURNAL_H
#define OTA_JOURNAL_H

#include "ota_meta.h"
#include "ota_crc32.h"
#include <stddef.h>
#include <string.h>

/* Both targets provide read/write/erase adapters returning zero on success. */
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
    if (ota_valid(&a) && (!ota_valid(&b) || (int32_t)(a.seq - b.seq) >= 0))
    {
        j->current = a;
        j->next_addr = OTA_META_B_ADDR;
    }
    else if (ota_valid(&b)) j->current = b;
    return 0;
}

/* Preserve the newest sector until the other one has been verified. */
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
