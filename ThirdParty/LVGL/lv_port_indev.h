/**
  ******************************************************************************
  * @file    lv_port_indev.h
  * @brief   将电阻触摸屏注册为 LVGL 指针输入设备
  *
  *  - 界面任务在显示端口就绪后调用，首次启动或校准参数无效时可能等待用户操作。
  *  - 读取回调使用校准坐标，并对连续采样失败进行松手消抖。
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
