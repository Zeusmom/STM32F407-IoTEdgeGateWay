/**
  ******************************************************************************
  * @file    bsp_sram.h
  * @brief   外部 SRAM（IS62WV51216，512K x 16bit = 1MB）驱动
  *
  *  - FSMC Bank1/NE3，基地址 0x68000000，16bit 数据线，A0~A18 地址线
  *  - 用途：Step11 LVGL 内存池/帧缓冲、大缓冲区
  *  - 访问方式：直接指针读写（volatile），无需驱动函数；
  *    本模块提供上电可靠性自检（走马灯测试）
  ******************************************************************************
  */
#ifndef BSP_SRAM_H
#define BSP_SRAM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define SRAM_BASE_ADDR   0x68000000UL          /* FSMC NE3 */
#define SRAM_SIZE        (512u * 1024u * 2u)   /* 1 MB（512K x 16bit） */
#define SRAM_HALFWORDS   (SRAM_SIZE / 2u)      /* 512K 个 16bit 单元 */

/* 上电自检：棋盘 + 地址敏感 3 轮全 1MB 写读比对。
 * 返回 0=PASS；1=FAIL，*fail_addr 为首个失配单元地址。 */
uint8_t sram_selftest(uint32_t *fail_addr);

#ifdef __cplusplus
}
#endif

#endif /* BSP_SRAM_H */
