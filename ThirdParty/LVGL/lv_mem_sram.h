/**
  ******************************************************************************
  * @file    lv_mem_sram.h
  * @brief   LVGL 内核堆：外部 SRAM first-fit 分配器（供 lv_conf.h 的
  *          LV_MEM_CUSTOM_* 宏引用）
  *
  *  布局：0x68010000 起 64KB 专用于 LVGL 内核堆（绘制缓冲在其前的 0x68000000）。
  *  线程模型：LVGL 单任务访问（vGuiTask 独占），无需加锁。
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
