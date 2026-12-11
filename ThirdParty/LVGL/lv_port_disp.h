/**
  ******************************************************************************
  * @file    lv_port_disp.h
  * @brief   LVGL 显示驱动端口：FSMC 直写 ILI9341，双缓冲在外部 SRAM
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
