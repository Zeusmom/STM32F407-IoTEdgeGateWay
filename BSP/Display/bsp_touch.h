/**
  ******************************************************************************
  * @file    bsp_touch.h
  * @brief   XPT2046 电阻触摸驱动（软件 SPI，PB0/PA5/PB1/PB2/PF11）
  *
  *  - T_CS=PB0、T_CLK=PA5、T_MOSI=PB1、T_MISO=PB2(输入)、T_PEN=PF11(输入,低有效)
  *  - 四点校准（最小二乘 6 参数），参数存 AT24C02 @0x20（30B）
  *  - 不使用 T_PEN 判定接触，只依据 X/Y ADC 有效范围
  *  - 上电开机时按住 KEY0 可强制重新校准
  ******************************************************************************
  */
#ifndef BSP_TOUCH_H
#define BSP_TOUCH_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define TOUCH_PRESSED   1
#define TOUCH_RELEASED  0

/* 校准期间定期通知调用方，回调在触摸任务上下文执行。 */
void touch_set_progress_callback(void (*callback)(void));
uint8_t touch_init(void);                              /* 读校准参数，无效自动校准；返回 0=OK 1=校准失败(未完成) */
uint8_t touch_is_pressed(void);                        /* 1=XY ADC 均在有效接触范围 */
uint8_t touch_read_raw(int16_t *adx, int16_t *ady);    /* 8 次采样滤波后的 ADC 值；0=有效 */
uint8_t touch_read_fast(int16_t *adx, int16_t *ady);   /* 单对 ADC 采样（诊断/释放检测用） */
uint8_t touch_read(int16_t *x, int16_t *y);            /* 校准后屏幕坐标（越界返回 1，坐标仍有效可裁剪） */
uint8_t touch_calibrate(void);                         /* 主动重新校准（LVGL 设置页/串口命令可调） */

#ifdef __cplusplus
}
#endif

#endif /* BSP_TOUCH_H */
