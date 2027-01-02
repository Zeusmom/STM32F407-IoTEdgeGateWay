/**
  ******************************************************************************
  * @file    gui_home.h
  * @brief   五页界面的创建、翻页和数据刷新接口
  *
  *  - 按键任务可提交相对翻页请求，实际切屏和控件更新由界面任务执行。
  *  - 板载与外接通道分别传入读数和有效位，断线时可单独清除对应显示。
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
void gui_home_update_sensor(int16_t temp_x10, uint16_t humi_x10, uint8_t valid);
void gui_home_update_lux(unsigned short lux, unsigned char valid);   /* 光照强度 lx */
void gui_home_update_press(uint32_t press_pa, unsigned char valid); /* 气压 Pa */
void gui_home_update_rs485(int temp_x10, int humi_x10, unsigned char valid); /* RS485 外部温湿度 ×10 */
void gui_home_update_rs_light(uint32_t mlux, uint8_t valid);
void gui_home_update_cloud(app_cloud_state_t st, const char *host);       /* 上云状态刷新 */

#ifdef __cplusplus
}
#endif

#endif /* GUI_HOME_H */
