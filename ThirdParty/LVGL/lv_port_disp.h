/**
  ******************************************************************************
  * @file    lv_port_disp.h
  * @brief   将 LVGL 绘制区域输出到 ILI9341 屏幕的初始化接口
  *
  *  - 外部内存自检完成且液晶屏初始化后，由界面任务调用一次。
  *  - 两块绘制缓冲区位于外部静态内存，每块可容纳四十行像素。
  ******************************************************************************
  */
#ifndef LV_PORT_DISP_H
#define LV_PORT_DISP_H

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

void lv_port_disp_init(void);

#ifdef __cplusplus
}
#endif

#endif /* LV_PORT_DISP_H */
