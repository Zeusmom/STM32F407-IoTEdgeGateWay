/**
  ******************************************************************************
  * @file    gui_home.c
  * @brief   LVGL 主界面实现（Step11 验证：标签 + 按钮触摸反馈）
  ******************************************************************************
  */
#include "gui_home.h"
#include "lvgl.h"

static lv_obj_t *s_sensor_label;
static lv_obj_t *s_ping_label;
static int32_t   s_ping_cnt;

static void ping_event_cb(lv_event_t *e)
{
    (void)e;
    s_ping_cnt++;
    lv_label_set_text_fmt(s_ping_label, "ping: %" LV_PRId32, s_ping_cnt);
}

void gui_home_show(void)
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101820), 0);

    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "IoTEdgeGateway v0.3-Step11");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x00C896), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    s_sensor_label = lv_label_create(scr);
    lv_label_set_text(s_sensor_label, "temp: --.- C   humi: --.- %");
    lv_obj_set_style_text_color(s_sensor_label, lv_color_hex(0xC0C8D0), 0);
    lv_obj_align(s_sensor_label, LV_ALIGN_TOP_MID, 0, 56);

    s_ping_label = lv_label_create(scr);
    lv_label_set_text(s_ping_label, "ping: 0");
    lv_obj_set_style_text_color(s_ping_label, lv_color_hex(0xE0E0E0), 0);
    lv_obj_align(s_ping_label, LV_ALIGN_TOP_MID, 0, 92);

    lv_obj_t *btn = lv_btn_create(scr);
    lv_obj_set_size(btn, 120, 48);
    /* 验证用：放左下角（本板触摸屏 X 电阻层中央区域故障，中央按压 adc_x 异常） */
    lv_obj_align(btn, LV_ALIGN_BOTTOM_LEFT, 16, -16);
    lv_obj_add_event_cb(btn, ping_event_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_lbl = lv_label_create(btn);
    lv_label_set_text(btn_lbl, "PING");
    lv_obj_center(btn_lbl);
}

void gui_home_update_sensor(int t_int, int t_dec, int h_int, int h_dec)
{
    if (s_sensor_label != NULL)
    {
        lv_label_set_text_fmt(s_sensor_label, "temp: %d.%d C   humi: %d.%d %%",
                              t_int, t_dec, h_int, h_dec);
    }
}
