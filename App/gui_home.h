/**
  ******************************************************************************
  * @file    gui_home.h
  * @brief   LVGL 首个验证界面：标题 + 占位数据 + PING 按钮（触摸点击反馈）
  ******************************************************************************
  */
#ifndef GUI_HOME_H
#define GUI_HOME_H

#ifdef __cplusplus
extern "C" {
#endif

#include "app_cloud.h"

void gui_home_show(void);          /* 创建主界面（在 lv_port 初始化后调用一次） */
void gui_home_update_sensor(int t_int, int t_dec, int h_int, int h_dec);  /* 后续采集数据接入 */
void gui_home_update_cloud(app_cloud_state_t st, const char *host);       /* 上云状态刷新 */

#ifdef __cplusplus
}
#endif

#endif /* GUI_HOME_H */
