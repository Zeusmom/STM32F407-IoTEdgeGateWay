/**
  ******************************************************************************
  * @file    bsp_lcd.h
  * @brief   2.8" TFTLCD（ILI9341，FSMC Bank1 NE4 16bit 8080 并口）
  *
  *  地址（照开发板手册第 5 章，RS 接 FSMC_A12 / PG2）：
  *    命令 = 0x6C001FFE (A12=0)，数据 = 0x6C002000 (A12=1)
  *  背光 LCD_BL = PF10，高电平点亮。
  ******************************************************************************
  */
#ifndef BSP_LCD_H
#define BSP_LCD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define LCD_WIDTH       320u
#define LCD_HEIGHT      240u

/* MADCTL(0x36) 横屏方向：面板原生 240x320 竖屏，必须 MV=1 交换成 320x240。
 * BGR=1（若实测 RED/BLUE 互换，把 bit3 清 0 改为 0x20）。
 * 实测（Step11 LVGL 界面）存在左右镜像：最终取 MX=1。
 * 若画面上下/左右仍不对，按 FPC 朝向换以下候选（均为 MV=1, BGR=1）：
 *   0x68 = 左右镜像修正(MX=1, 当前值)
 *   0x28 = 无镜像      0x88 = 上下翻转(MY=1)   0xE8 = 旋转180度(MY=1,MX=1)
 */
#define LCD_MADCTL_LANDSCAPE  0x68u

/* RGB565 常用颜色 */
#define LCD_BLACK       0x0000u
#define LCD_WHITE       0xFFFFu
#define LCD_RED         0xF800u
#define LCD_GREEN       0x07E0u
#define LCD_BLUE        0x001Fu
#define LCD_YELLOW      0xFFE0u
#define LCD_CYAN        0x07FFu
#define LCD_MAGENTA     0xF81Fu

/* 驱动与基础绘图 */
void     lcd_init(void);                                  /* 初始化（含上电时序），背光在此点亮 */
void     lcd_backlight(uint8_t on);                       /* 1=亮 0=灭 */
uint32_t lcd_read_id(uint8_t raw[5]);                     /* 读 0xD3，raw 返回 5 字节原始值 */
void     lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
void     lcd_draw_point(uint16_t x, uint16_t y, uint16_t color);
void     lcd_fill(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color);
void     lcd_clear(uint16_t color);
void     lcd_blit(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, const uint16_t *pixels);

#ifdef __cplusplus
}
#endif

#endif /* BSP_LCD_H */
