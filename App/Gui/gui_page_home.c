/**
  ******************************************************************************
  * @file    gui_page_home.c
  * @brief   概览页的时钟、板载传感器和外接从站读数
  *
  *  - 板载与外接温湿度共用格式化函数，任一通道失效只清除自己的读数。
  *  - 外接光照从毫勒克斯换算为两位小数，气压从帕换算为一位小数的百帕。
  ******************************************************************************
  */
#include "gui_internal.h"
#include "gui_home.h"
#include "app_fixed.h"
#include "app_time.h"

#include <stdio.h>

/* 概览页 */
static lv_obj_t *s_temp_val;
static lv_obj_t *s_humi_val;
static lv_obj_t *s_sens_lux;
static lv_obj_t *s_press_val;
static lv_obj_t *s_rs485_t;
static lv_obj_t *s_rs485_h;
static lv_obj_t *s_rs485_light;
static lv_obj_t *s_clock;

/* ------------------------------ 概览页 ------------------------------------ */
void gui_page_home_create(lv_obj_t *scr)
{
    gui_topbar(scr, "概览", PAGE_HOME);

    /* 内容区（y=42~204）纵向可滚动：第 1 行温湿度、第 2 行光照、第 3 行气压、
     * 第 4、5 行 RS485 外部温湿度和光照，向上拖动查看下方卡片。
     * 导航栏固定在 y=204 不动。 */
    lv_obj_t *con = lv_obj_create(scr);
    lv_obj_set_pos(con, 0, 42);
    lv_obj_set_size(con, 320, 162);
    lv_obj_set_style_bg_opa(con, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(con, 0, 0);
    lv_obj_set_style_pad_all(con, 0, 0);
    lv_obj_set_scroll_dir(con, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(con, LV_SCROLLBAR_MODE_ACTIVE);

    lv_obj_t *tc = gui_card_new(con, 10, 0, 146, 70);
    (void)gui_label_new(tc, "温度", FONT_S, COL_MUTED, 10, 8);
    s_temp_val = gui_label_new(tc, "--.-", FONT_L, COL_TEXT, 10, 30);
    (void)gui_label_new(tc, "C", FONT_S, COL_MUTED, 118, 38);

    lv_obj_t *hc = gui_card_new(con, 164, 0, 146, 70);
    (void)gui_label_new(hc, "湿度", FONT_S, COL_MUTED, 10, 8);
    s_humi_val = gui_label_new(hc, "--.-", FONT_L, COL_TEXT, 10, 30);
    (void)gui_label_new(hc, "%", FONT_S, COL_MUTED, 118, 38);

    lv_obj_t *lc = gui_card_new(con, 10, 78, 300, 64);
    (void)gui_label_new(lc, "光照", FONT_S, COL_MUTED, 10, 8);
    s_sens_lux = gui_label_new(lc, "---", FONT_L, COL_TEXT, 10, 30);
    (void)gui_label_new(lc, "lx", FONT_S, COL_MUTED, 250, 38);

    /* 第 3 行：气压（BMP280） */
    lv_obj_t *pc = gui_card_new(con, 10, 150, 300, 64);
    (void)gui_label_new(pc, "PRESS", FONT_S, COL_MUTED, 10, 6);
    s_press_val = gui_label_new(pc, "----.-", FONT_L, COL_TEXT, 10, 26);
    (void)gui_label_new(pc, "hPa", FONT_S, COL_MUTED, 130, 34);

    /* 第 4 行：RS485 外部温湿度（KTH2-R，Modbus RTU） */
    lv_obj_t *rc = gui_card_new(con, 10, 222, 300, 64);
    (void)gui_label_new(rc, "RS485 T/H", FONT_S, COL_MUTED, 10, 6);
    s_rs485_t = gui_label_new(rc, "--.-", FONT_L, COL_TEXT, 10, 26);
    (void)gui_label_new(rc, "C", FONT_S, COL_MUTED, 118, 34);
    s_rs485_h = gui_label_new(rc, "--.-", FONT_L, COL_TEXT, 164, 26);
    (void)gui_label_new(rc, "%", FONT_S, COL_MUTED, 272, 34);

    lv_obj_t *light = gui_card_new(con, 10, 294, 300, 64);
    (void)gui_label_new(light, "RS485 光照", FONT_S, COL_MUTED, 10, 6);
    s_rs485_light = gui_label_new(light, "---", FONT_L, COL_TEXT, 10, 26);
    (void)gui_label_new(light, "lx", FONT_S, COL_MUTED, 250, 34);

    /* 顶栏正中时钟：NTP 授时后走字，未授时显示占位 */
    s_clock = gui_label_new(scr, "-- --:--:--", FONT_S, COL_TEXT, 0, 0);
    lv_obj_align(s_clock, LV_ALIGN_TOP_MID, 0, 10);

    gui_nav_create(scr, PAGE_HOME);
}

void gui_home_update_rs_light(uint32_t mlux, uint8_t valid)
{
    char value[16] = "---";
    if (valid) {
        /* 先加半个显示单位再做整数除法，屏幕保留两位小数，网络上报仍保留三位。 */
        uint32_t hundredths = (mlux + 5u) / 10u;
        snprintf(value, sizeof value, "%lu.%02lu", (unsigned long)(hundredths / 100u),
                 (unsigned long)(hundredths % 100u));
    }
    lv_label_set_text(s_rs485_light, value);
}

void gui_page_home_clock(void)
{
    char buf[32];
    /* 主页时钟：RTC 已授时走字，未授时显示占位 */
    {
        app_time_t at;
        if (app_time_get(&at))
        {
            (void)snprintf(buf, sizeof(buf), "%02u-%02u %02u:%02u:%02u",
                           (unsigned)at.month, (unsigned)at.day,
                           (unsigned)at.hour, (unsigned)at.min, (unsigned)at.sec);
            lv_label_set_text(s_clock, buf);
        }
        else
        {
            lv_label_set_text(s_clock, "-- --:--:--");
        }
    }
}

/* 板载和外部温湿度共用格式化规则，失效时同步清空两项读数。 */
static void show_th(lv_obj_t *temp, lv_obj_t *humi, int32_t t, int32_t h, uint8_t valid)
{
    char text[16];
    if (valid) app_format_x10(text, sizeof(text), t);
    lv_label_set_text(temp, valid ? text : "--.-");
    if (valid) app_format_x10(text, sizeof(text), h);
    lv_label_set_text(humi, valid ? text : "--.-");
}

void gui_home_update_sensor(int16_t temp_x10, uint16_t humi_x10, uint8_t valid)
{
    show_th(s_temp_val, s_humi_val, temp_x10, humi_x10, valid);
}

void gui_home_update_lux(uint16_t lux, uint8_t valid)
{
    if (s_sens_lux != NULL)
    {
        if (valid)
        {
            lv_label_set_text_fmt(s_sens_lux, "%u", (unsigned)lux);
        }
        else
        {
            lv_label_set_text(s_sens_lux, "---");
        }
    }

}

void gui_home_update_press(uint32_t press_pa, uint8_t valid)
{
    if (s_press_val != NULL)
    {
        if (valid)
        {
            uint32_t hpa_x10 = press_pa / 10u;      /* 例如 101320 帕显示为 1013.2 百帕 */
            lv_label_set_text_fmt(s_press_val, "%lu.%lu",
                                  (unsigned long)(hpa_x10 / 10u),
                                  (unsigned long)(hpa_x10 % 10u));
        }
        else
        {
            lv_label_set_text(s_press_val, "----.-");
        }
    }
}

void gui_home_update_rs485(int temp_x10, int humi_x10, uint8_t valid)
{
    show_th(s_rs485_t, s_rs485_h, temp_x10, humi_x10, valid);
}
