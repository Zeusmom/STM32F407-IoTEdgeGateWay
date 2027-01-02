/**
  ******************************************************************************
  * @file    lv_mem_sram.h
  * @brief   备用图形堆的地址范围和内存分配接口
  *
  *  - 预留地址从 0x68010000 开始，容量为 64 KiB，避开前方的双绘制缓冲区。
  *  - 当前配置关闭了自定义分配器，这组接口仅保留供对照使用。
  ******************************************************************************
  */
#ifndef LV_MEM_SRAM_H
#define LV_MEM_SRAM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

#define LV_SRAM_HEAP_ADDR   0x68010000UL   /* SRAM_BASE_ADDR + 64KB（避开绘制缓冲） */
#define LV_SRAM_HEAP_SIZE   0x10000UL      /* 64KB */

void *lv_sram_malloc(size_t size);
void  lv_sram_free(void *p);
void *lv_sram_realloc(void *p, size_t new_size);

#ifdef __cplusplus
}
#endif

#endif /* LV_MEM_SRAM_H */
