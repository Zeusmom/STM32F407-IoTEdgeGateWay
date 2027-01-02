/**
  ******************************************************************************
  * @file    gui_internal.h
  * @brief   各界面页面共享的布局、样式和内部接口
  *
  *  - 页面编号同时用于屏幕数组、顶部状态栏和底部导航，顺序需保持一致。
  *  - 公共构造函数统一字体和配色，各页面自行保存需要刷新的控件。
  ******************************************************************************
  */
#ifndef GUI_INTERNAL_H
#define GUI_INTERNAL_H

#include "lvgl.h"

LV_FONT_DECLARE(lv_font_sc_14);
LV_FONT_DECLARE(lv_font_sc_20);
#define FONT_S   (&lv_font_sc_14)
#define FONT_L   (&lv_font_sc_20)

enum
{
    PAGE_HOME = 0,
    PAGE_CONTROL,
    PAGE_ALARM,
    PAGE_CLOUD,
    PAGE_SYSTEM,
    PAGE_COUNT
};

#define COL_BG           0xDCE2E9u
#define COL_CARD         0xEFF2F6u
#define COL_CARD_ACTIVE  0xCCD9ECu
#define COL_BORDER       0xC3CCD7u
#define COL_TEXT         0x141B24u
#define COL_MUTED        0x3F4B58u
#define COL_ACCENT       0x1B49C4u
#define COL_ACCENT_DARK  0x143796u
#define COL_ACCENT_ON    0xF7F9FCu
#define COL_WARN         0xA65F00u
#define COL_ERROR        0xB02318u

lv_obj_t *gui_label_new(lv_obj_t *parent, const char *text,
                           const lv_font_t *font, uint32_t color,
                           lv_coord_t x, lv_coord_t y);
lv_obj_t *gui_card_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                          lv_coord_t w, lv_coord_t h);
lv_obj_t *gui_button_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                            lv_coord_t w, lv_coord_t h, const char *text,
                            lv_event_cb_t event_cb, void *user_data);
lv_obj_t *gui_row_value(lv_obj_t *card, lv_coord_t y, const char *name);
void gui_topbar(lv_obj_t *scr, const char *title, int idx);
void gui_nav_create(lv_obj_t *scr, int active);

void gui_page_home_create(lv_obj_t *scr);
void gui_page_control_create(lv_obj_t *scr);
void gui_page_alarm_create(lv_obj_t *scr);
void gui_page_cloud_create(lv_obj_t *scr);
void gui_page_system_create(lv_obj_t *scr, lv_event_cb_t calibrate);

void gui_page_home_clock(void);
void gui_page_control_update(void);
void gui_page_alarm_update(void);
void gui_page_cloud_pending(uint32_t pending);
void gui_page_cloud_status(const char *name, uint32_t color, const char *host);
void gui_page_system_update(uint32_t pending);

#endif
