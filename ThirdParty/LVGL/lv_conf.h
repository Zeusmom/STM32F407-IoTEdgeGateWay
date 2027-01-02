/**
  ******************************************************************************
  * @file    lv_conf.h
  * @brief   网关使用的 LVGL 显示、内存、时基与字体配置
  *
  *  - 图形库使用内置分配器，64 KiB 内核堆通过链接段放入片内 CCM。
  *  - 外部静态内存起始处存放两块 320 × 40 像素的绘制缓冲区。
  *  - 未在此覆盖的选项使用图形库的默认值。
  ******************************************************************************
  */
#ifndef LV_CONF_H
#define LV_CONF_H

/* ------------------------------ 颜色 ------------------------------------- */
#define LV_COLOR_DEPTH          16      /* RGB565 */
#define LV_COLOR_16_SWAP        0       /* FSMC 16bit 并口整字传输，无需交换字节序 */

/* ------------------------------ 内存 ------------------------------------- */
/* 使用内置分配器，备用的外部静态内存分配器不参与当前的堆管理。 */
#define LV_MEM_CUSTOM           0
#define LV_MEM_SIZE             (64u * 1024u)   /* LVGL 内核堆：已挪 CCM RAM（下方宏） */

/* LVGL 内核堆（lv_mem.c 的 work_mem_int 64KB）挪入 CCM RAM：
 * 该数组只被 CPU 读写、零 DMA 参与，CCM 的"不可 DMA"限制不影响；
 * 释放主 SRAM 64KB（RAM 占用 94%→44%）。链接脚本已有 .ccmram 段。
 * 注意：LV_ATTRIBUTE_LARGE_RAM_ARRAY 仅修饰 work_mem_int（lv_mem.c:95）。 */
#define LV_ATTRIBUTE_LARGE_RAM_ARRAY  __attribute__((section(".ccmram")))

/* --------------------- Tick：手动模式（TIM7 1ms 中断） -------------------- */
#define LV_TICK_CUSTOM          0

/* ------------------------------ 显示 ------------------------------------- */
#define LV_DISP_DEF_REFR_PERIOD 30      /* 刷新周期 ms */
#define LV_DPI_DEF              130
#define LV_USE_PERF_MONITOR     0       /* 关闭角落 FPS/CPU 叠加显示（调试期曾为 1） */

/* ------------------------------ 输入 ------------------------------------- */
#define LV_INDEV_DEF_READ_PERIOD 30     /* 触摸读取周期 ms */

/* ------------------------------ 日志 ------------------------------------- */
#define LV_USE_LOG              0       /* 串口日志由板级日志模块统一处理，关闭 LVGL 内部日志 */

/* ------------------------------ 主题 ------------------------------------- */
#define LV_USE_THEME_DEFAULT    1
#define LV_USE_THEME_MONO       0
#define LV_USE_THEME_BASIC      0

/* ----------------- 字体（省 Flash：只开用到的两个） ----------------------- */
#define LV_FONT_MONTSERRAT_14   1
#define LV_FONT_MONTSERRAT_20   1
#define LV_FONT_DEFAULT         &lv_font_montserrat_14

/* --------------------------- 硬件加速：无 GPU ---------------------------- */
#define LV_USE_GPU_STM32_DMA2D  0

/* ----------------------------- 演示/示例 --------------------------------- */
#define LV_USE_DEMO_WIDGETS     0
#define LV_USE_DEMO_MUSIC       0
#define LV_USE_DEMO_BENCHMARK   0
#define LV_USE_DEMO_KEYPAD_AND_ENCODER 0
#define LV_USE_DEMO_SCROLL      0
#define LV_USE_DEMO_VECTOR_GRAPHIC 0
#define LV_USE_EXAMPLES         0

#endif /* LV_CONF_H */
