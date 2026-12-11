/**
  ******************************************************************************
  * @file    lv_conf.h
  * @brief   LVGL 8.3.11 适配配置（覆盖式写法：只列与官方模板默认值不同的项，
  *          未列出的项由 src/misc/lv_conf_internal.h 的默认值兜底）
  *
  *  内存策略（依规划文档步骤 10/11）：
  *    - LVGL 内核堆：外部 SRAM 0x68010000 起 64KB（first-fit 分配器 lv_mem_sram.c）
  *    - 绘制缓冲：外部 SRAM 0x68000000 起 2 x 320x40 x 2B ≈ 51KB（lv_port_disp.c）
  *    - 内部 192KB RAM 留给任务栈/队列/协议栈
  ******************************************************************************
  */
#ifndef LV_CONF_H
#define LV_CONF_H

/* ------------------------------ 颜色 ------------------------------------- */
#define LV_COLOR_DEPTH          16      /* RGB565 */
#define LV_COLOR_16_SWAP        0       /* FSMC 16bit 并口整字传输，无需交换字节序 */

/* ------------------------------ 内存 ------------------------------------- */
/* A/B 对照：先换回 LVGL 内置分配器（静态 64KB 数组放内部 RAM）验证分配器是否为
 * HardFault 元凶；若通过则长期保留此方案（内核堆 64KB 在内部 RAM 完全放得下，
 * 外部 SRAM 只放 LVGL 绘制缓冲 + 后续大报文池）。 */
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
#define LV_USE_PERF_MONITOR     1       /* 验证期：屏幕角落显示 FPS/CPU 占用，稳定后改 0 */

/* ------------------------------ 输入 ------------------------------------- */
#define LV_INDEV_DEF_READ_PERIOD 30     /* 触摸读取周期 ms */

/* ------------------------------ 日志 ------------------------------------- */
#define LV_USE_LOG              0       /* 串口日志已由 log_printf 承担，关闭 LVGL 内部日志 */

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
