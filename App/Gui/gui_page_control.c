/**
  ******************************************************************************
  * @file    gui_page_control.c
  * @brief   控制页的指示灯、蜂鸣测试与上报周期编辑
  *
  *  - 开关状态从设备控制模块回读，确保按键和远程操作也能反映到界面。
  *  - 增减按钮只修改待确认值，当前生效周期单独显示，确认后才提交。
  ******************************************************************************
  */
#include "gui_internal.h"
#include "app_config.h"
#include "app_cloud.h"
#include "device_control.h"

/* 控制页 */
static lv_obj_t *s_led_state;
static lv_obj_t *s_beep_state;
static lv_obj_t *s_interval_val;    /* 待确认值（编辑中） */
static lv_obj_t *s_interval_now;    /* 当前生效值 */
static uint32_t  s_interval_edit;   /* 编辑缓冲，确认后才下发 */

/* ------------------------------ 控制事件 ---------------------------------- */
void gui_page_control_update(void)
{
    if (s_led_state != NULL)
    {
        uint8_t on = device_led_on();
        lv_label_set_text(s_led_state, on ? "开" : "关");
        lv_obj_set_style_text_color(s_led_state,
                                    lv_color_hex(on ? COL_ACCENT : COL_MUTED), 0);
    }
    if (s_beep_state != NULL)
    {
        uint8_t on = device_beep_on();
        lv_label_set_text(s_beep_state, on ? "开" : "关");
        lv_obj_set_style_text_color(s_beep_state,
                                    lv_color_hex(on ? COL_WARN : COL_MUTED), 0);
    }
    if (s_interval_val != NULL)
    {
        lv_label_set_text_fmt(s_interval_val, "%lu s", (unsigned long)s_interval_edit);
    }
    /* 远程命令可能在编辑期间改变上报周期，只更新生效值，保留用户尚未确认的输入。 */
    if (s_interval_now != NULL)
    {
        lv_label_set_text_fmt(s_interval_now, "生效 %lu s",
                              (unsigned long)app_cloud_get_pub_interval_s());
    }
}

static void led_event(lv_event_t *e)
{
    (void)e;
    device_led_toggle();
    gui_page_control_update();
}

static void beep_event(lv_event_t *e)
{
    (void)e;
    (void)device_beep_test(1u);
    gui_page_control_update();
}

/* ±步进只改编辑缓冲，不立即生效，避免误触把周期改乱 */
static void interval_edit_event(lv_event_t *e)
{
    int sec = (int)s_interval_edit + (int)(intptr_t)lv_event_get_user_data(e);
    if (sec < (int)CLOUD_PUB_MIN_S) { sec = (int)CLOUD_PUB_MIN_S; }
    if (sec > (int)CLOUD_PUB_MAX_S) { sec = (int)CLOUD_PUB_MAX_S; }
    s_interval_edit = (uint32_t)sec;
    gui_page_control_update();
}

/* 确认后立即更新内存中的周期，由网络任务异步保存到 EEPROM。 */
static void interval_confirm_event(lv_event_t *e)
{
    (void)e;
    app_cloud_set_pub_interval_s(s_interval_edit);
    gui_page_control_update();
}

/* ------------------------------ 控制页 ------------------------------------ */
void gui_page_control_create(lv_obj_t *scr)
{
    gui_topbar(scr, "控制", PAGE_CONTROL);

    lv_obj_t *led = gui_button_new(scr, 10, 42, 146, 60, NULL, led_event, NULL);
    (void)gui_label_new(led, "灯光", FONT_S, COL_MUTED, 12, 8);
    s_led_state = gui_label_new(led, "关", FONT_L, COL_MUTED, 12, 30);

    lv_obj_t *beep = gui_button_new(scr, 164, 42, 146, 60, NULL, beep_event, NULL);
    (void)gui_label_new(beep, "蜂鸣测试", FONT_S, COL_MUTED, 12, 8);
    s_beep_state = gui_label_new(beep, "关", FONT_L, COL_MUTED, 12, 30);

    lv_obj_t *ic = gui_card_new(scr, 10, 106, 300, 88);
    (void)gui_label_new(ic, "上报周期", FONT_S, COL_MUTED, 12, 6);
    s_interval_now = gui_label_new(ic, "生效 -- s", FONT_S, COL_MUTED, 110, 6);

    (void)gui_button_new(ic, 10, 30, 42, 44, "-1", interval_edit_event, (void *)(intptr_t)-1);
    (void)gui_button_new(ic, 56, 30, 42, 44, "+1", interval_edit_event, (void *)(intptr_t)1);
    (void)gui_button_new(ic, 102, 30, 50, 44, "+10", interval_edit_event, (void *)(intptr_t)10);

    s_interval_val = gui_label_new(ic, "-- s", FONT_L, COL_TEXT, 158, 40);

    lv_obj_t *ok = gui_button_new(ic, 216, 30, 72, 44, NULL, interval_confirm_event, NULL);
    lv_obj_set_style_bg_color(ok, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_bg_color(ok, lv_color_hex(COL_ACCENT_DARK),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_t *okl = gui_label_new(ok, "确认", FONT_S, COL_ACCENT_ON, 0, 0);
    lv_obj_center(okl);

    s_interval_edit = app_cloud_get_pub_interval_s();
    gui_page_control_update();

    gui_nav_create(scr, PAGE_CONTROL);
}
