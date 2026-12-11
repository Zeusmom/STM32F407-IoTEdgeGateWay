/**
  ******************************************************************************
  * @file    lv_port_indev.h
  * @brief   LVGL 输入设备端口：XPT2046 触摸 → POINTER
  ******************************************************************************
  */
#ifndef LV_PORT_INDEV_H
#define LV_PORT_INDEV_H

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

void lv_port_indev_init(void);

#ifdef __cplusplus
}
#endif

#endif /* LV_PORT_INDEV_H */
