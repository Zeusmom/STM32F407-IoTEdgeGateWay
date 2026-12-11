/**
  ******************************************************************************
  * @file    lv_port_indev.c
  * @brief   LVGL 输入端口实现：触摸读取走 touch_read（8 次滤波 + 校准映射，
  *          输出屏幕像素坐标）；校准参数由 touch_init 从 EEPROM 加载。
  *          touch_read_fast（ADC 原始值）仅作诊断保留，不可用于 LVGL 坐标。
  ******************************************************************************
  */
#include "lv_port_indev.h"
#include "bsp_touch.h"
#include "bsp_uart.h"

static lv_indev_drv_t s_indev_drv;
static uint8_t        s_pressed;
static uint8_t        s_release_cnt;

static void indev_read(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    int16_t x, y;
    (void)drv;

    /* 必须用 touch_read（含校准映射，输出屏幕像素坐标）；
     * touch_read_fast 是 ADC 原始值（700~3000），直接喂给 LVGL 会永远
     * 超出屏幕范围导致点击不命中——本 bug 曾致 PING 按钮完全无反应 */
    if (touch_read(&x, &y) == 0)
    {
        data->point.x = x;
        data->point.y = y;
        data->state   = LV_INDEV_STATE_PRESSED;
        s_release_cnt = 0;
        s_pressed = 1;
    }
    else
    {
        /* 释放去抖：连续 3 次采样失败才算松开，按压中的瞬时采样失败
         * 不再打断 press 状态（LVGL clicked 需要完整 press→release） */
        if (s_release_cnt < 3u)
        {
            s_release_cnt++;
            data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        }
        else
        {
            data->state = LV_INDEV_STATE_RELEASED;
            s_pressed = 0;
        }
    }
    data->continue_reading = false;   /* 无缓冲队列 */
}

void lv_port_indev_init(void)
{
    /* 参数无效/首次使用会在此自动进五点校准（开机按住 KEY0 强制重校准） */
    if (touch_init() != 0)
    {
        log_printf("[GUI] touch calib failed, raw mode\r\n");
    }

    lv_indev_drv_init(&s_indev_drv);
    s_indev_drv.type    = LV_INDEV_TYPE_POINTER;
    s_indev_drv.read_cb = indev_read;
    lv_indev_drv_register(&s_indev_drv);
}
