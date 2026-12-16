/**
  ******************************************************************************
  * @file    gui_home.h
  * @brief   五页交互界面：概览 / 控制 / 报警 / 云端 / 系统
  ******************************************************************************
  */
#ifndef GUI_HOME_H
#define GUI_HOME_H

#ifdef __cplusplus
extern "C" {
#endif

#include "app_cloud.h"

void gui_home_show(void);          /* 创建五页界面（在 lv_port 初始化后调用一次） */
void gui_home_page_request(int delta);  /* 任一任务调用：-1 上一页 / +1 下一页（只写请求，不碰 LVGL） */
void gui_home_process(void);       /* GUI 任务循环调用：处理翻页与周期状态刷新 */
void gui_home_update_sensor(int t_int, int t_dec, int h_int, int h_dec);  /* 温湿度 */
void gui_home_update_lux(unsigned short lux, unsigned char valid);   /* 光照强度 lx */
void gui_home_update_uv(unsigned short uv_x10, unsigned char valid); /* UV 指数 ×10 */
void gui_home_update_gas(unsigned short tvoc, unsigned short hcho,
                         unsigned short eco2, unsigned char valid);  /* 气体三合一 */
void gui_home_update_press(uint32_t press_pa, unsigned char valid); /* 气压 Pa */
void gui_home_update_cloud(app_cloud_state_t st, const char *host);       /* 上云状态刷新 */

/* 报警：任意任务可查询当前是否报警；静音只置请求标志，由 GUI 任务生效 */
int  gui_home_alarm_active(void);
void gui_home_alarm_mute(void);

#ifdef __cplusplus
}
#endif

#endif /* GUI_HOME_H */
