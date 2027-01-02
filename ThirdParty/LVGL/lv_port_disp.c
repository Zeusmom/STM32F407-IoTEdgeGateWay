/**
  ******************************************************************************
  * @file    lv_port_disp.c
  * @brief   LVGL 显示端口实现
  *
  *  布局（外部 SRAM 1MB 头部，双缓冲共 51,200B）：
  *    0x68000000 ~ 0x680063FF  第一块绘制缓冲区（320 x 40 x 2B = 25600B）
  *    0x68006400 ~ 0x6800C7FF  第二块绘制缓冲区（双缓冲）
  *
  *  LVGL 内核堆在 CCM（lv_conf.h 的 LV_ATTRIBUTE_LARGE_RAM_ARRAY）。
  *  刷新流程：lcd_blit() 设置 ILI9341 地址窗口后整块写入，CPU 直写 FSMC。
  ******************************************************************************
  */
#include "lv_port_disp.h"
#include "bsp_lcd.h"
#include "bsp_sram.h"

#define DISP_BUF_LINES      40
#define BUF1_OFF            0x00000000u
#define BUF2_OFF            (LCD_WIDTH * DISP_BUF_LINES * 2u)   /* 25600B 偏移 */

static lv_disp_draw_buf_t s_draw_buf;
static lv_disp_drv_t      s_disp_drv;

static void disp_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    lcd_blit((uint16_t)area->x1, (uint16_t)area->y1,
             (uint16_t)area->x2, (uint16_t)area->y2, (const uint16_t *)color_p);
    /* 这里使用同步写屏，函数返回时像素已搬完，可通知图形库复用这块绘制缓冲区。 */
    lv_disp_flush_ready(drv);
}

void lv_port_disp_init(void)
{
    lv_init();

    lv_color_t *buf1 = (lv_color_t *)(SRAM_BASE_ADDR + BUF1_OFF);
    lv_color_t *buf2 = (lv_color_t *)(SRAM_BASE_ADDR + BUF2_OFF);
    lv_disp_draw_buf_init(&s_draw_buf, buf1, buf2, LCD_WIDTH * DISP_BUF_LINES);

    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.hor_res  = LCD_WIDTH;
    s_disp_drv.ver_res  = LCD_HEIGHT;
    s_disp_drv.flush_cb = disp_flush;
    s_disp_drv.draw_buf = &s_draw_buf;
    lv_disp_drv_register(&s_disp_drv);
}
