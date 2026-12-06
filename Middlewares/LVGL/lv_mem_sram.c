/**
  ******************************************************************************
  * @file    lv_mem_sram.c
  * @brief   LVGL 内核堆实现：外部 SRAM 上的 first-fit 块分配器
  *
  *  块头 8 字节 {size, used}，所有分配 4 字节对齐；
  *  free 时与物理相邻的空闲块合并，防止碎片扩散。
  *  LVGL 单任务访问（vGuiTask 独占），不加锁。
  ******************************************************************************
  */
#include "lv_mem_sram.h"
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef struct
{
    uint32_t size;      /* 本块数据区大小（不含块头），字节 */
    uint32_t used;      /* 1=已分配 0=空闲 */
} blk_hdr_t;

#define BLK_HDR_SIZE    sizeof(blk_hdr_t)
#define ALIGN4(x)       (((x) + 3u) & ~3u)

static uint8_t s_init = 0;

static void heap_init(void)
{
    blk_hdr_t *first = (blk_hdr_t *)LV_SRAM_HEAP_ADDR;
    first->size = LV_SRAM_HEAP_SIZE - BLK_HDR_SIZE;
    first->used = 0;
    s_init = 1;
}

static blk_hdr_t *blk_next(blk_hdr_t *cur)
{
    uint8_t *next = (uint8_t *)cur + BLK_HDR_SIZE + cur->size;
    uint32_t end  = LV_SRAM_HEAP_ADDR + LV_SRAM_HEAP_SIZE;
    return ((uint32_t)(uintptr_t)next < end) ? (blk_hdr_t *)next : NULL;
}

/* 链表健全性检查：size 越界说明堆区被外部踩踏（如走马灯自检），拒绝继续遍历 */
static uint8_t blk_sane(const blk_hdr_t *cur)
{
    return (cur != NULL) &&
           ((uint32_t)(uintptr_t)cur >= LV_SRAM_HEAP_ADDR) &&
           ((uint32_t)(uintptr_t)cur < LV_SRAM_HEAP_ADDR + LV_SRAM_HEAP_SIZE) &&
           (cur->size < LV_SRAM_HEAP_SIZE);
}

void *lv_sram_malloc(size_t size)
{
    if (!s_init)
    {
        heap_init();
    }
    if (size == 0)
    {
        return NULL;
    }
    uint32_t need = ALIGN4((uint32_t)size);

    blk_hdr_t *cur = (blk_hdr_t *)LV_SRAM_HEAP_ADDR;
    while (blk_sane(cur))
    {
        if (!cur->used && cur->size >= need)
        {
            /* 剩余空间够放新块头+数据时分割 */
            if (cur->size >= need + BLK_HDR_SIZE + 16u)
            {
                blk_hdr_t *rest = (blk_hdr_t *)((uint8_t *)cur + BLK_HDR_SIZE + need);
                rest->size = cur->size - need - BLK_HDR_SIZE;
                rest->used = 0;
                cur->size  = need;
            }
            cur->used = 1;
            return (uint8_t *)cur + BLK_HDR_SIZE;
        }
        cur = blk_next(cur);
    }
    return NULL;    /* 64KB 池耗尽 */
}

void lv_sram_free(void *p)
{
    if (p == NULL || !s_init)
    {
        return;
    }
    blk_hdr_t *cur = (blk_hdr_t *)((uint8_t *)p - BLK_HDR_SIZE);
    cur->used = 0;

    /* 向后合并相邻空闲块 */
    blk_hdr_t *next = blk_next(cur);
    while (next != NULL && !next->used)
    {
        cur->size += BLK_HDR_SIZE + next->size;
        next = blk_next(cur);
    }

    /* 向前合并（从链头走到 cur 找其前驱；先判 NULL 再调用 blk_next） */
    blk_hdr_t *prev = (blk_hdr_t *)LV_SRAM_HEAP_ADDR;
    if (prev != cur)
    {
        while (prev != NULL && blk_next(prev) != cur)
        {
            prev = blk_next(prev);
        }
        if (prev != NULL && !prev->used)
        {
            prev->size += BLK_HDR_SIZE + cur->size;
        }
    }
}

void *lv_sram_realloc(void *p, size_t new_size)
{
    if (p == NULL)
    {
        return lv_sram_malloc(new_size);
    }
    if (new_size == 0)
    {
        lv_sram_free(p);
        return NULL;
    }

    blk_hdr_t *cur = (blk_hdr_t *)((uint8_t *)p - BLK_HDR_SIZE);
    uint32_t need = ALIGN4((uint32_t)new_size);
    if (cur->size >= need)
    {
        return p;   /* 原地满足（不做收缩，简单安全） */
    }

    /* 尝试就地扩展：下一块空闲且足够 */
    blk_hdr_t *next = blk_next(cur);
    while (next != NULL && !next->used && cur->size + BLK_HDR_SIZE + next->size < need)
    {
        cur->size += BLK_HDR_SIZE + next->size;   /* 吞并空闲块再继续看 */
        next = blk_next(cur);
    }
    if (next != NULL && !next->used && cur->size + BLK_HDR_SIZE + next->size >= need)
    {
        cur->size += BLK_HDR_SIZE + next->size;
        /* 扩展后若剩余很多则分割 */
        if (cur->size >= need + BLK_HDR_SIZE + 16u)
        {
            blk_hdr_t *rest = (blk_hdr_t *)((uint8_t *)cur + BLK_HDR_SIZE + need);
            rest->size = cur->size - need - BLK_HDR_SIZE;
            rest->used = 0;
            cur->size  = need;
        }
        return p;
    }

    /* 常规路径：新块 + 拷贝 + 释放 */
    void *np = lv_sram_malloc(new_size);
    if (np != NULL)
    {
        uint32_t copy = cur->size < need ? cur->size : need;
        memcpy(np, p, copy);
        lv_sram_free(p);
    }
    return np;
}
