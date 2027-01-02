/**
  ******************************************************************************
  * @file    app_offline.c
  * @brief   W25Q128 断网续传缓存实现
  *
  *  布局：Flash 尾部 4MB，256B 定长槽位，共 16384 条。
  *    0..15   记录头：magic/state/seq/len/payload_crc/header_crc
  *    16..255 JSON 载荷（最多 240 字节，不含结尾空字符）
  *
  *  掉电安全：
  *    1) 先写整条记录，state=WRITING；
  *    2) 再二次编程记录头，state=COMMITTED；
  *    中途掉电的记录在扫描时因状态/CRC 不符被忽略。
  *    补传成功后只把 state 改成 SENT（1->0，无需擦除），若此时掉电，
  *    该条可能在重启后再次发送，接收端需允许重复记录。
  *
  *  指针不单独落盘：上电只扫 16B 头即可重建，避免每写一条就擦头扇区。
  *  重建写指针时对齐到下一扇区再启用，防止擦除时误伤未补传记录。
  *  缓存满时丢弃新数据（保住最老未发送数据），由 dropped 计数诊断。
  ******************************************************************************
  */
#include "app_offline.h"
#include "bsp_spi1_w25q.h"
#include <string.h>

#define OC_REGION_SIZE   (4u * 1024u * 1024u)
#define OC_BASE          (W25_TOTAL_SIZE - OC_REGION_SIZE)   /* 0x00C00000 */
#define OC_SLOT_SIZE     256u
#define OC_SLOTS         (OC_REGION_SIZE / OC_SLOT_SIZE)      /* 16384 */
#define OC_SECT_SLOTS    (W25_SECTOR_SIZE / OC_SLOT_SIZE)     /* 16 */
#define OC_HDR_SIZE      16u
#define OC_PAYLOAD_MAX   (OC_SLOT_SIZE - OC_HDR_SIZE)         /* 240 */

#define OC_MAGIC         0xA55Au
#define OC_ST_WRITING    0xFEu
#define OC_ST_COMMITTED  0xFCu
#define OC_ST_SENT       0xF0u

static uint32_t s_write_idx;
static uint32_t s_read_idx;
static uint32_t s_count;
static uint32_t s_next_seq;
static uint32_t s_dropped;
static uint8_t  s_slot[OC_SLOT_SIZE];
static uint8_t  s_hdr[OC_HDR_SIZE];

/* ------------------------------ 小工具 ------------------------------------ */
static uint16_t oc_crc16(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0xFFFFu;
    while (len-- > 0u)
    {
        uint8_t i;
        crc ^= (uint16_t)((uint16_t)(*data++) << 8);
        for (i = 0; i < 8u; i++)
        {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void oc_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void oc_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint16_t oc_get16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t oc_get32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint32_t oc_addr(uint32_t idx)
{
    return OC_BASE + idx * OC_SLOT_SIZE;
}

static int oc_all_ff(const uint8_t *p, uint32_t len)
{
    while (len-- > 0u)
    {
        if (*p++ != 0xFFu) return 0;
    }
    return 1;
}

static void oc_build_hdr(uint8_t *h, uint8_t state, uint32_t seq,
                         uint16_t len, uint16_t payload_crc)
{
    memset(h, 0xFF, OC_HDR_SIZE);
    oc_put16(&h[0], OC_MAGIC);
    h[2] = state;
    oc_put32(&h[4], seq);
    oc_put16(&h[8], len);
    oc_put16(&h[10], payload_crc);
    /* 头 CRC 只覆盖 seq/len/payload_crc，不包含 state。
     * 这样 WRITING -> COMMITTED 二次编程时只有 state 字节变化，
     * 满足 NOR Flash 只能 1->0 的约束。 */
    oc_put16(&h[12], oc_crc16(&h[4], 8u));
}

/* 返回 1=头合法；state/seq/len/crc 可空 */
static int oc_parse_hdr(const uint8_t *h, uint8_t *state, uint32_t *seq,
                        uint16_t *len, uint16_t *payload_crc)
{
    uint16_t l;
    if (oc_get16(&h[0]) != OC_MAGIC) return 0;
    if (oc_crc16(&h[4], 8u) != oc_get16(&h[12])) return 0;
    l = oc_get16(&h[8]);
    if (l == 0u || l > OC_PAYLOAD_MAX) return 0;
    if (state != NULL) *state = h[2];
    if (seq != NULL) *seq = oc_get32(&h[4]);
    if (len != NULL) *len = l;
    if (payload_crc != NULL) *payload_crc = oc_get16(&h[10]);
    return 1;
}

/* 将当前读槽标记为已发送，写入成功后才推进到下一槽。 */
static int oc_invalidate_read(void)
{
    uint8_t st = OC_ST_SENT;
    if (w25_write(oc_addr(s_read_idx) + 2u, &st, 1u) != W25_OK) return -1;
    s_read_idx = (s_read_idx + 1u) % OC_SLOTS;
    if (s_count > 0u) s_count--;
    return 0;
}

/* ------------------------------ 对外接口 ---------------------------------- */
void offline_cache_init(void)
{
    uint32_t i;
    uint32_t max_seq = 0, max_slot = 0;
    uint32_t min_seq = 0xFFFFFFFFu, min_slot = 0;
    int have_any = 0;

    s_write_idx = 0;
    s_read_idx = 0;
    s_count = 0;
    s_next_seq = 1;
    s_dropped = 0;

    for (i = 0; i < OC_SLOTS; i++)
    {
        uint8_t state;
        uint32_t seq;
        if (w25_read(oc_addr(i), s_hdr, OC_HDR_SIZE) != W25_OK) continue;
        if (oc_all_ff(s_hdr, OC_HDR_SIZE)) continue;
        if (!oc_parse_hdr(s_hdr, &state, &seq, NULL, NULL)) continue;
        if (state != OC_ST_COMMITTED && state != OC_ST_SENT) continue;

        /* 已发送记录也参与确定最新写入位置，只有待补传记录才参与确定队首。 */
        if (!have_any || seq > max_seq)
        {
            max_seq = seq;
            max_slot = i;
        }
        have_any = 1;

        if (state == OC_ST_COMMITTED)
        {
            if (seq < min_seq)
            {
                min_seq = seq;
                min_slot = i;
            }
            s_count++;
        }
    }

    if (have_any)
    {
        uint32_t next = (max_slot + 1u) % OC_SLOTS;
        /* 对齐到下一扇区，避免首次擦除误伤同扇区的未发送记录 */
        s_write_idx = (next + OC_SECT_SLOTS - 1u) & ~(OC_SECT_SLOTS - 1u);
        if (s_write_idx >= OC_SLOTS) s_write_idx = 0;
        s_next_seq = max_seq + 1u;
        s_read_idx = (s_count > 0u) ? min_slot : s_write_idx;
    }
}

int offline_cache_push(const char *json, int len)
{
    uint32_t addr;
    uint16_t payload_crc;

    if (json == NULL || len <= 0 || len > (int)OC_PAYLOAD_MAX) return -1;
    /* 重启会留下空槽，且擦除以扇区为单位，不能仅靠记录总数判断空间。 */
    if (s_count >= OC_SLOTS || (s_count && s_write_idx % OC_SECT_SLOTS == 0u &&
        s_write_idx / OC_SECT_SLOTS == s_read_idx / OC_SECT_SLOTS))
    {
        s_dropped++;
        return -2;
    }

    addr = oc_addr(s_write_idx);
    if ((s_write_idx % OC_SECT_SLOTS) == 0u)
    {
        if (w25_erase_sector(addr) != W25_OK) return -1;
    }

    payload_crc = oc_crc16((const uint8_t *)json, (uint32_t)len);

    /* 第一步：整条写入，状态 WRITING */
    memset(s_slot, 0xFF, OC_SLOT_SIZE);
    oc_build_hdr(s_slot, OC_ST_WRITING, s_next_seq, (uint16_t)len, payload_crc);
    memcpy(&s_slot[OC_HDR_SIZE], json, (size_t)len);
    if (w25_write(addr, s_slot, OC_SLOT_SIZE) != W25_OK) return -1;

    /* 第二步：只重写 16B 头，提交为 COMMITTED（NOR 仅 1->0） */
    oc_build_hdr(s_hdr, OC_ST_COMMITTED, s_next_seq, (uint16_t)len, payload_crc);
    if (w25_write(addr, s_hdr, OC_HDR_SIZE) != W25_OK) return -1;

    if (!s_count) s_read_idx = s_write_idx;
    s_write_idx = (s_write_idx + 1u) % OC_SLOTS;
    s_count++;
    s_next_seq++;
    return 0;
}

int offline_cache_peek(char *out, int cap, int *out_len, uint32_t *seq)
{
    uint32_t guard = 0;

    if (out == NULL || cap < 2) return -1;

    while (s_count > 0u && guard++ < OC_SLOTS)
    {
        uint32_t addr = oc_addr(s_read_idx);
        uint8_t state;
        uint32_t rseq;
        uint16_t len, pcrc;

        if (w25_read(addr, s_hdr, OC_HDR_SIZE) != W25_OK) return -1;
        if (!oc_parse_hdr(s_hdr, &state, &rseq, &len, &pcrc) ||
            state != OC_ST_COMMITTED)
        {
            /* 上电扫描只统计已提交记录，跨过扇区空洞时不能减 pending。 */
            s_read_idx = (s_read_idx + 1u) % OC_SLOTS;
            continue;
        }
        if ((int)len >= cap) return -1;

        if (w25_read(addr + OC_HDR_SIZE, s_slot, len) != W25_OK) return -1;
        /* 记录头通过检查仍可能遇到载荷损坏，跳过坏记录以免后续正常数据一直无法补传。 */
        if (oc_crc16(s_slot, len) != pcrc)
        {
            if (oc_invalidate_read() != 0) return -1;
            continue;
        }

        memcpy(out, s_slot, len);
        out[len] = '\0';
        if (out_len != NULL) *out_len = (int)len;
        if (seq != NULL) *seq = rseq;
        return 1;
    }

    return 0;
}

int offline_cache_pop(void)
{
    if (s_count == 0u) return 0;
    return oc_invalidate_read();
}

uint32_t offline_cache_capacity(void) { return OC_SLOTS; }

uint32_t offline_cache_count(void)
{
    return s_count;
}

uint32_t offline_cache_dropped(void)
{
    return s_dropped;
}
