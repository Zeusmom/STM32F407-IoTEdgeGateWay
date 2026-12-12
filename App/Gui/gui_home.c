/**
  ******************************************************************************
  * @file    gui_home.c
  * @brief   5 页交互界面：概览 / 控制 / 报警 / 云端 / 系统（触摸导航 + KEY 翻页）
  ******************************************************************************
  */
#include "gui_home.h"
#include "app_offline.h"
#include "app_ota.h"
#include "bsp_gpio.h"
#include "bsp_touch.h"
#include "FreeRTOS.h"
#include "task.h"
#include "lvgl.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum
{
    PAGE_HOME = 0,
    PAGE_CONTROL,
    PAGE_ALARM,
    PAGE_CLOUD,
    PAGE_SYSTEM,
    PAGE_COUNT
};

/* 报警通道：温度 / 湿度 / 距离（本机无光照传感器） */
enum
{
    ALARM_CH_TEMP = 0,
    ALARM_CH_HUMI,
    ALARM_CH_DIST,
    ALARM_CH_COUNT
};

typedef struct
{
    int32_t lo;
    int32_t hi;
} alarm_limit_t;

/* 浅色简约风（低亮度版）：灰底 + 灰白卡片 + 深蓝强调 */
#define COL_BG           0xDCE2E9u
#define COL_CARD         0xEFF2F6u
#define COL_CARD_ACTIVE  0xCCD9ECu
#define COL_BORDER       0xC3CCD7u
#define COL_TEXT         0x1B2430u
#define COL_MUTED        0x5A6673u
#define COL_ACCENT       0x1B49C4u
#define COL_ACCENT_DARK  0x143796u
#define COL_ACCENT_ON    0xF7F9FCu
#define COL_WARN         0xA65F00u
#define COL_ERROR        0xB02318u

static lv_obj_t *s_pages[PAGE_COUNT];
static lv_obj_t *s_top_cloud[PAGE_COUNT];

/* 概览页 */
static lv_obj_t *s_temp_val;
static lv_obj_t *s_humi_val;
static lv_obj_t *s_sens_dist;
static lv_obj_t *s_dash_cache;

/* 控制页 */
static lv_obj_t *s_led_state;
static lv_obj_t *s_beep_state;
static lv_obj_t *s_interval_val;

/* 报警页 */
static lv_obj_t *s_ch_btn[ALARM_CH_COUNT];
static lv_obj_t *s_ch_lbl[ALARM_CH_COUNT];
static lv_obj_t *s_alarm_min_sl;
static lv_obj_t *s_alarm_max_sl;
static lv_obj_t *s_alarm_min_lbl;
static lv_obj_t *s_alarm_max_lbl;
static lv_obj_t *s_alarm_cur;
static lv_obj_t *s_alarm_state;

static const char *const k_ch_name[ALARM_CH_COUNT] = { "TEMP", "HUMI", "DIST" };
/* 阈值单位换算到读数值：温湿度按 0.1 单位比较，距离按 cm */
static const int32_t k_ch_scale[ALARM_CH_COUNT] = { 10, 10, 1 };
/* 滑块可设范围：DHT11 量程 0~50C / 0~100%RH，超声波 0~400cm */
static const int32_t k_ch_min[ALARM_CH_COUNT] = { 0, 0, 0 };
static const int32_t k_ch_max[ALARM_CH_COUNT] = { 60, 100, 400 };

/* 默认阈值放宽，避免常温常湿下误报；用户可在报警页收窄 */
static alarm_limit_t s_limits[ALARM_CH_COUNT] = {
    { 0, 50 },      /* 温度 0~50 C */
    { 0, 100 },     /* 湿度 0~100 %RH */
    { 0, 400 },     /* 距离 0~400 cm */
};
static int32_t s_cur_val[ALARM_CH_COUNT];      /* 当前读数（温湿度为 0.1 单位） */
static uint8_t s_cur_ok[ALARM_CH_COUNT];       /* 1=读数有效 */

static int s_ch_sel;
static uint8_t s_alarm_updating;               /* 程序化改滑块时抑制回调写入 */
static volatile uint8_t s_alarm_mute_req;
static volatile uint8_t s_alarm_active;
static uint8_t s_alarm_bad;                    /* 越限通道位掩码 */
static uint8_t s_alarm_muted;
static uint8_t s_alarm_sound;                  /* 1=当前蜂鸣由报警占用 */
static uint32_t s_alarm_timer_ms;

static void alarm_eval(void);
static void alarm_refresh_status(void);
static void alarm_slider_event(lv_event_t *e);

/* 云端页 */
static lv_obj_t *s_cloud_state;
static lv_obj_t *s_cloud_host;
static lv_obj_t *s_cloud_ip;
static lv_obj_t *s_cloud_topic;
static lv_obj_t *s_cloud_pending;

/* 系统页 */
static lv_obj_t *s_sys_fw;
static lv_obj_t *s_sys_up;
static lv_obj_t *s_sys_cache;
static lv_obj_t *s_sys_ota;

/* 校准确认框与 OTA 浮层 */
static lv_obj_t *s_cal_overlay;
static lv_obj_t *s_ota_overlay;
static lv_obj_t *s_ota_bar;
static lv_obj_t *s_ota_pct;

static int s_page_idx;
static volatile int s_page_req;
static volatile int s_page_goto = -1;
static uint32_t s_last_sys_ms;
static volatile uint8_t s_cal_req;
static uint8_t s_beep_pulse;
static uint32_t s_beep_off_ms;

/* ------------------------------ 小工具 ------------------------------------ */
static lv_obj_t *label_new(lv_obj_t *parent, const char *text,
                           const lv_font_t *font, uint32_t color,
                           lv_coord_t x, lv_coord_t y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_pos(l, x, y);
    return l;
}

static lv_obj_t *card_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                          lv_coord_t w, lv_coord_t h)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_pos(c, x, y);
    lv_obj_set_size(c, w, h);
    lv_obj_set_style_bg_color(c, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(c, 10, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
}

static lv_obj_t *button_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                            lv_coord_t w, lv_coord_t h, const char *text,
                            lv_event_cb_t event_cb, void *user_data)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(COL_CARD_ACTIVE),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    if (event_cb != NULL)
    {
        lv_obj_add_event_cb(b, event_cb, LV_EVENT_CLICKED, user_data);
    }
    if (text != NULL)
    {
        lv_obj_t *l = label_new(b, text, &lv_font_montserrat_14, COL_TEXT, 0, 0);
        lv_obj_center(l);
    }
    return b;
}

static lv_obj_t *row_value(lv_obj_t *card, lv_coord_t y, const char *name)
{
    (void)label_new(card, name, &lv_font_montserrat_14, COL_MUTED, 10, y);
    lv_obj_t *v = label_new(card, "--", &lv_font_montserrat_14, COL_TEXT, 96, y);
    lv_obj_set_width(v, 194);
    lv_label_set_long_mode(v, LV_LABEL_LONG_CLIP);
    return v;
}

static void topbar(lv_obj_t *scr, const char *title, int idx)
{
    (void)label_new(scr, title, &lv_font_montserrat_14, COL_ACCENT, 12, 10);
    s_top_cloud[idx] = label_new(scr, "BOOT", &lv_font_montserrat_14,
                                 COL_MUTED, 0, 0);
    lv_obj_align(s_top_cloud[idx], LV_ALIGN_TOP_RIGHT, -12, 10);
}

static void screen_new(int idx)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    s_pages[idx] = scr;
}

/* ------------------------------ 页面导航 ---------------------------------- */
static void nav_event(lv_event_t *e)
{
    s_page_goto = (int)(intptr_t)lv_event_get_user_data(e);
}

static void nav_create(lv_obj_t *scr, int active)
{
    static const char *const names[PAGE_COUNT] = { "HOME", "CTRL", "ALARM", "CLOUD", "SYS" };
    const lv_coord_t tab_w = (lv_coord_t)(320 / PAGE_COUNT);

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        lv_obj_t *b = button_new(scr, (lv_coord_t)(i * tab_w), 204, tab_w, 36,
                                 NULL, nav_event, (void *)(intptr_t)i);
        lv_obj_set_style_radius(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(i == active ? COL_ACCENT : COL_CARD), 0);
        if (i == active)
        {
            /* 选中页为蓝底白字，按下态保持深蓝以免白字短暂不可读 */
            lv_obj_set_style_bg_color(b, lv_color_hex(COL_ACCENT_DARK),
                                      LV_PART_MAIN | LV_STATE_PRESSED);
        }
        lv_obj_t *l = label_new(b, names[i], &lv_font_montserrat_14,
                                i == active ? COL_ACCENT_ON : COL_MUTED, 0, 0);
        lv_obj_center(l);
    }
}

/* ------------------------------ 控制事件 ---------------------------------- */
static void update_control(void)
{
    if (s_led_state != NULL)
    {
        uint8_t on = LED0_IS_ON() ? 1u : 0u;
        lv_label_set_text(s_led_state, on ? "ON" : "OFF");
        lv_obj_set_style_text_color(s_led_state,
                                    lv_color_hex(on ? COL_ACCENT : COL_MUTED), 0);
    }
    if (s_beep_state != NULL)
    {
        uint8_t on = BEEP_IS_ON() ? 1u : 0u;
        lv_label_set_text(s_beep_state, on ? "ON" : "OFF");
        lv_obj_set_style_text_color(s_beep_state,
                                    lv_color_hex(on ? COL_WARN : COL_MUTED), 0);
    }
    if (s_interval_val != NULL)
    {
        lv_label_set_text_fmt(s_interval_val, "%lu s",
                              (unsigned long)app_cloud_get_pub_interval_s());
    }
}

static void led_event(lv_event_t *e)
{
    (void)e;
    LED0_TOGGLE();
    update_control();
}

static void beep_event(lv_event_t *e)
{
    (void)e;
    /* GUI 只做非阻塞 200ms 请求；KEY3 已打开蜂鸣器时不打断其状态。 */
    if (!s_beep_pulse && !BEEP_IS_ON())
    {
        BEEP_ON();
        s_beep_pulse = 1u;
        s_beep_off_ms = (uint32_t)xTaskGetTickCount() + pdMS_TO_TICKS(200);
        update_control();
    }
}

static void interval_event(lv_event_t *e)
{
    int sec = (int)app_cloud_get_pub_interval_s();
    sec += (int)(intptr_t)lv_event_get_user_data(e);
    if (sec < 10) { sec = 10; }
    if (sec > 300) { sec = 300; }
    app_cloud_set_pub_interval_s((uint32_t)sec);
    update_control();
}

static void cal_show_event(lv_event_t *e)
{
    (void)e;
    lv_obj_clear_flag(s_cal_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void cal_cancel_event(lv_event_t *e)
{
    (void)e;
    lv_obj_add_flag(s_cal_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void cal_confirm_event(lv_event_t *e)
{
    (void)e;
    lv_obj_add_flag(s_cal_overlay, LV_OBJ_FLAG_HIDDEN);
    s_cal_req = 1u;
}

/* ------------------------------ 概览页 ------------------------------------ */
static void page_home_create(void)
{
    lv_obj_t *scr = s_pages[PAGE_HOME];
    topbar(scr, "EDGE GATEWAY", PAGE_HOME);

    lv_obj_t *tc = card_new(scr, 10, 42, 146, 70);
    (void)label_new(tc, "TEMPERATURE", &lv_font_montserrat_14, COL_MUTED, 10, 8);
    s_temp_val = label_new(tc, "--.-", &lv_font_montserrat_20, COL_TEXT, 10, 30);
    (void)label_new(tc, "C", &lv_font_montserrat_14, COL_MUTED, 118, 38);

    lv_obj_t *hc = card_new(scr, 164, 42, 146, 70);
    (void)label_new(hc, "HUMIDITY", &lv_font_montserrat_14, COL_MUTED, 10, 8);
    s_humi_val = label_new(hc, "--.-", &lv_font_montserrat_20, COL_TEXT, 10, 30);
    (void)label_new(hc, "%", &lv_font_montserrat_14, COL_MUTED, 118, 38);

    lv_obj_t *dc = card_new(scr, 10, 120, 300, 64);
    (void)label_new(dc, "DISTANCE", &lv_font_montserrat_14, COL_MUTED, 12, 8);
    s_sens_dist = label_new(dc, "---", &lv_font_montserrat_20, COL_TEXT, 12, 30);
    (void)label_new(dc, "cm", &lv_font_montserrat_14, COL_MUTED, 88, 38);
    s_dash_cache = label_new(dc, "cache: 0", &lv_font_montserrat_14,
                             COL_MUTED, 176, 34);

    nav_create(scr, PAGE_HOME);
}

/* ------------------------------ 控制页 ------------------------------------ */
static void page_control_create(void)
{
    lv_obj_t *scr = s_pages[PAGE_CONTROL];
    topbar(scr, "CONTROL", PAGE_CONTROL);

    lv_obj_t *led = button_new(scr, 10, 42, 146, 60, NULL, led_event, NULL);
    (void)label_new(led, "LED0", &lv_font_montserrat_14, COL_MUTED, 12, 8);
    s_led_state = label_new(led, "OFF", &lv_font_montserrat_20, COL_MUTED, 12, 30);

    lv_obj_t *beep = button_new(scr, 164, 42, 146, 60, NULL, beep_event, NULL);
    (void)label_new(beep, "BEEP TEST", &lv_font_montserrat_14, COL_MUTED, 12, 8);
    s_beep_state = label_new(beep, "OFF", &lv_font_montserrat_20, COL_MUTED, 12, 30);

    lv_obj_t *ic = card_new(scr, 10, 110, 300, 80);
    (void)label_new(ic, "UPLOAD INTERVAL", &lv_font_montserrat_14, COL_MUTED, 12, 8);
    (void)button_new(ic, 12, 30, 48, 44, "-", interval_event, (void *)(intptr_t)-10);
    (void)button_new(ic, 240, 30, 48, 44, "+", interval_event, (void *)(intptr_t)10);
    s_interval_val = label_new(ic, "10 s", &lv_font_montserrat_20, COL_TEXT, 0, 0);
    lv_obj_align(s_interval_val, LV_ALIGN_CENTER, 0, 12);

    nav_create(scr, PAGE_CONTROL);
}

/* ------------------------------ 报警页 ------------------------------------ */
static lv_obj_t *slider_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
                            lv_coord_t w, int is_max)
{
    lv_obj_t *sl = lv_slider_create(parent);
    lv_obj_set_pos(sl, x, y);
    lv_obj_set_size(sl, w, 18);
    lv_obj_set_style_bg_color(sl, lv_color_hex(COL_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(COL_CARD), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_border_width(sl, 2, LV_PART_KNOB);
    lv_obj_set_style_border_color(sl, lv_color_hex(COL_ACCENT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 4, LV_PART_KNOB);   /* 旋钮外扩，便于手指按住 */
    lv_obj_add_event_cb(sl, alarm_slider_event, LV_EVENT_VALUE_CHANGED,
                        (void *)(intptr_t)is_max);
    return sl;
}

/* 阈值文字：MIN/MAX + 所选通道当前阈值 */
static void alarm_refresh_limits(void)
{
    if (s_alarm_min_lbl == NULL)
    {
        return;
    }
    int ch = s_ch_sel;
    const char *unit = (ch == ALARM_CH_DIST) ? "cm" :
                       ((ch == ALARM_CH_TEMP) ? "C" : "%RH");

    lv_label_set_text_fmt(s_alarm_min_lbl, "MIN  %d %s",
                          (int)s_limits[ch].lo, unit);
    lv_label_set_text_fmt(s_alarm_max_lbl, "MAX  %d %s",
                          (int)s_limits[ch].hi, unit);
}

/* 状态行：当前读数 + NORMAL / ALARM / MUTED */
static void alarm_refresh_status(void)
{
    if (s_alarm_state == NULL)
    {
        return;
    }
    int ch = s_ch_sel;

    if (!s_cur_ok[ch])
    {
        lv_label_set_text(s_alarm_cur, "no data");
    }
    else if (ch == ALARM_CH_DIST)
    {
        lv_label_set_text_fmt(s_alarm_cur, "%d cm",
                              (int)(s_cur_val[ch] / k_ch_scale[ch]));
    }
    else
    {
        lv_label_set_text_fmt(s_alarm_cur, "%d.%d %s",
                              (int)(s_cur_val[ch] / 10),
                              (int)(s_cur_val[ch] % 10),
                              (ch == ALARM_CH_TEMP) ? "C" : "%RH");
    }

    if (!s_alarm_active)
    {
        lv_label_set_text(s_alarm_state, "NORMAL");
        lv_obj_set_style_text_color(s_alarm_state, lv_color_hex(COL_MUTED), 0);
    }
    else
    {
        /* 显示具体是哪个通道越限，避免在其它通道页误以为正常 */
        char txt[32] = "";
        const char *sep = "";
        for (int i = 0; i < ALARM_CH_COUNT; i++)
        {
            if (s_alarm_bad & (1u << i))
            {
                size_t n = strlen(txt);
                (void)snprintf(&txt[n], sizeof(txt) - n, "%s%s", sep, k_ch_name[i]);
                sep = ",";
            }
        }
        if (s_alarm_muted)
        {
            lv_label_set_text_fmt(s_alarm_state, "MUTED %s", txt);
            lv_obj_set_style_text_color(s_alarm_state, lv_color_hex(COL_WARN), 0);
        }
        else
        {
            lv_label_set_text_fmt(s_alarm_state, "ALARM %s", txt);
            lv_obj_set_style_text_color(s_alarm_state, lv_color_hex(COL_ERROR), 0);
        }
    }
}

static void alarm_ch_select(int ch)
{
    s_ch_sel = ch;

    for (int i = 0; i < ALARM_CH_COUNT; i++)
    {
        uint8_t on = (i == ch) ? 1u : 0u;
        lv_obj_set_style_bg_color(s_ch_btn[i],
                                  lv_color_hex(on ? COL_ACCENT : COL_CARD), 0);
        lv_obj_set_style_bg_color(s_ch_btn[i],
                                  lv_color_hex(on ? COL_ACCENT_DARK : COL_CARD_ACTIVE),
                                  LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_style_text_color(s_ch_lbl[i],
                                    lv_color_hex(on ? COL_ACCENT_ON : COL_MUTED), 0);
    }

    /* 程序化改滑块会触发 VALUE_CHANGED，用标志避免回调回写阈值 */
    s_alarm_updating = 1u;
    lv_slider_set_range(s_alarm_min_sl, k_ch_min[ch], k_ch_max[ch]);
    lv_slider_set_range(s_alarm_max_sl, k_ch_min[ch], k_ch_max[ch]);
    lv_slider_set_value(s_alarm_min_sl, s_limits[ch].lo, LV_ANIM_OFF);
    lv_slider_set_value(s_alarm_max_sl, s_limits[ch].hi, LV_ANIM_OFF);
    s_alarm_updating = 0u;

    alarm_refresh_limits();
    alarm_refresh_status();
}

static void alarm_ch_event(lv_event_t *e)
{
    alarm_ch_select((int)(intptr_t)lv_event_get_user_data(e));
}

static void alarm_slider_event(lv_event_t *e)
{
    if (s_alarm_updating)
    {
        return;
    }

    lv_obj_t *sl = (lv_obj_t *)lv_event_get_target(e);
    int is_max = (int)(intptr_t)lv_event_get_user_data(e);
    int ch = s_ch_sel;
    int32_t v = lv_slider_get_value(sl);

    /* 上下限互锁：拖 MIN 超过 MAX 时钳到 MAX，反之同理 */
    if (is_max)
    {
        if (v < s_limits[ch].lo)
        {
            v = s_limits[ch].lo;
            s_alarm_updating = 1u;
            lv_slider_set_value(sl, v, LV_ANIM_OFF);
            s_alarm_updating = 0u;
        }
        s_limits[ch].hi = v;
    }
    else
    {
        if (v > s_limits[ch].hi)
        {
            v = s_limits[ch].hi;
            s_alarm_updating = 1u;
            lv_slider_set_value(sl, v, LV_ANIM_OFF);
            s_alarm_updating = 0u;
        }
        s_limits[ch].lo = v;
    }

    alarm_refresh_limits();
    alarm_eval();          /* 调阈值后立即重算，不必等下一个周期 */
    alarm_refresh_status();
}

static void alarm_mute_event(lv_event_t *e)
{
    (void)e;
    s_alarm_mute_req = 1u;   /* 交给 GUI 主循环统一处理 */
}

static void page_alarm_create(void)
{
    lv_obj_t *scr = s_pages[PAGE_ALARM];
    topbar(scr, "ALARM LIMITS", PAGE_ALARM);

    for (int i = 0; i < ALARM_CH_COUNT; i++)
    {
        lv_coord_t x = (lv_coord_t)(8 + i * 103);
        s_ch_btn[i] = button_new(scr, x, 40, 98, 28, NULL, alarm_ch_event,
                                 (void *)(intptr_t)i);
        s_ch_lbl[i] = label_new(s_ch_btn[i], k_ch_name[i],
                                &lv_font_montserrat_14, COL_MUTED, 0, 0);
        lv_obj_center(s_ch_lbl[i]);
    }

    s_alarm_min_lbl = label_new(scr, "MIN", &lv_font_montserrat_14, COL_MUTED, 10, 72);
    s_alarm_min_sl = slider_new(scr, 10, 90, 300, 0);
    s_alarm_max_lbl = label_new(scr, "MAX", &lv_font_montserrat_14, COL_MUTED, 10, 112);
    s_alarm_max_sl = slider_new(scr, 10, 130, 300, 1);

    lv_obj_t *sc = card_new(scr, 10, 152, 300, 46);
    s_alarm_cur = label_new(sc, "--", &lv_font_montserrat_14, COL_TEXT, 10, 4);
    s_alarm_state = label_new(sc, "NORMAL", &lv_font_montserrat_14, COL_MUTED, 10, 24);
    (void)button_new(sc, 196, 7, 92, 32, "MUTE", alarm_mute_event, NULL);

    nav_create(scr, PAGE_ALARM);
    alarm_ch_select(ALARM_CH_TEMP);
}

/* ------------------------------ 云端页 ------------------------------------ */
static void page_cloud_create(void)
{
    lv_obj_t *scr = s_pages[PAGE_CLOUD];
    topbar(scr, "CLOUD LINK", PAGE_CLOUD);

    lv_obj_t *c = card_new(scr, 10, 42, 300, 150);
    s_cloud_state   = row_value(c, 8,   "STATE");
    s_cloud_host    = row_value(c, 36,  "BROKER");
    s_cloud_ip      = row_value(c, 64,  "LOCAL IP");
    s_cloud_topic   = row_value(c, 92,  "TOPIC");
    s_cloud_pending = row_value(c, 120, "CACHE");

    lv_label_set_text(s_cloud_state, "BOOT");
    lv_label_set_text(s_cloud_host, app_cloud_host());
    lv_label_set_text(s_cloud_ip, app_cloud_ip());
    lv_label_set_text(s_cloud_topic, app_cloud_topic());

    nav_create(scr, PAGE_CLOUD);
}

/* ------------------------------ 系统页 ------------------------------------ */
static void page_system_create(void)
{
    lv_obj_t *scr = s_pages[PAGE_SYSTEM];
    topbar(scr, "SYSTEM", PAGE_SYSTEM);

    lv_obj_t *c = card_new(scr, 10, 42, 300, 100);
    s_sys_fw    = row_value(c, 2,  "FIRMWARE");
    s_sys_up    = row_value(c, 26, "UPTIME");
    s_sys_cache = row_value(c, 50, "CACHE");
    s_sys_ota   = row_value(c, 74, "OTA");

    lv_label_set_text(s_sys_fw, "v0.7-Step26");
    lv_label_set_text(s_sys_up, "00:00:00");
    lv_label_set_text(s_sys_cache, "0 / 0");
    lv_label_set_text(s_sys_ota, "IDLE");

    (void)button_new(scr, 10, 150, 300, 44, "TOUCH CALIBRATION",
                     cal_show_event, NULL);
    nav_create(scr, PAGE_SYSTEM);
}

/* ------------------------------ 校准确认框 -------------------------------- */
static void cal_overlay_create(void)
{
    s_cal_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_pos(s_cal_overlay, 0, 0);
    lv_obj_set_size(s_cal_overlay, 320, 240);
    lv_obj_set_style_bg_color(s_cal_overlay, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_cal_overlay, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_cal_overlay, 0, 0);
    lv_obj_set_style_radius(s_cal_overlay, 0, 0);
    lv_obj_set_style_pad_all(s_cal_overlay, 0, 0);
    lv_obj_clear_flag(s_cal_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_cal_overlay, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *dialog = card_new(s_cal_overlay, 0, 0, 280, 132);
    lv_obj_center(dialog);
    (void)label_new(dialog, "Recalibrate touch?", &lv_font_montserrat_14,
                    COL_TEXT, 16, 12);
    (void)label_new(dialog, "Four points required", &lv_font_montserrat_14,
                    COL_MUTED, 16, 40);

    (void)button_new(dialog, 16, 76, 120, 44, "CANCEL", cal_cancel_event, NULL);
    lv_obj_t *start = button_new(dialog, 144, 76, 120, 44, NULL,
                                 cal_confirm_event, NULL);
    lv_obj_set_style_bg_color(start, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_bg_color(start, lv_color_hex(COL_ACCENT_DARK),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_t *sl = label_new(start, "START", &lv_font_montserrat_14, COL_ACCENT_ON, 0, 0);
    lv_obj_center(sl);

    lv_obj_add_flag(s_cal_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* ------------------------------ OTA 浮层 ---------------------------------- */
static void ota_overlay_create(void)
{
    s_ota_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_ota_overlay, 260, 92);
    lv_obj_center(s_ota_overlay);
    lv_obj_set_style_bg_color(s_ota_overlay, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(s_ota_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ota_overlay, 1, 0);
    lv_obj_set_style_border_color(s_ota_overlay, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_radius(s_ota_overlay, 10, 0);
    lv_obj_set_style_pad_all(s_ota_overlay, 0, 0);
    lv_obj_clear_flag(s_ota_overlay, LV_OBJ_FLAG_SCROLLABLE);

    (void)label_new(s_ota_overlay, "OTA UPDATE", &lv_font_montserrat_14, COL_ACCENT, 12, 10);

    s_ota_bar = lv_bar_create(s_ota_overlay);
    lv_obj_set_pos(s_ota_bar, 12, 38);
    lv_obj_set_size(s_ota_bar, 236, 12);
    lv_bar_set_range(s_ota_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);

    s_ota_pct = label_new(s_ota_overlay, "0%", &lv_font_montserrat_14, COL_MUTED, 12, 58);
    lv_obj_add_flag(s_ota_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* ------------------------------ 周期刷新 ---------------------------------- */
/* 越限判定：任一有效通道超出上下限即报警；全部回到范围内自动解除并保留静音复位 */
static void alarm_eval(void)
{
    uint8_t bad = 0;

    for (int i = 0; i < ALARM_CH_COUNT; i++)
    {
        if (!s_cur_ok[i])
        {
            continue;   /* 无有效读数（如超声波未回波）不参与判定 */
        }
        if (s_cur_val[i] < (s_limits[i].lo * k_ch_scale[i]) ||
            s_cur_val[i] > (s_limits[i].hi * k_ch_scale[i]))
        {
            bad |= (uint8_t)(1u << i);
        }
    }
    s_alarm_bad = bad;

    if (bad == 0u)
    {
        s_alarm_active = 0u;
        s_alarm_muted = 0u;
        return;
    }

    if (!s_alarm_active)
    {
        /* 新报警：解除静音并立即响一拍 */
        s_alarm_active = 1u;
        s_alarm_muted = 0u;
        s_alarm_timer_ms = (uint32_t)xTaskGetTickCount();
    }
}

static void update_system(void)
{
    uint32_t sec = (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
    char buf[32];

    update_control();
    alarm_eval();
    alarm_refresh_status();

    (void)snprintf(buf, sizeof(buf), "%02lu:%02lu:%02lu",
                   (unsigned long)(sec / 3600u),
                   (unsigned long)((sec / 60u) % 60u),
                   (unsigned long)(sec % 60u));
    lv_label_set_text(s_sys_up, buf);

    uint32_t pending = offline_cache_count();
    uint32_t dropped = offline_cache_dropped();
    (void)snprintf(buf, sizeof(buf), "%lu / %lu",
                   (unsigned long)pending, (unsigned long)dropped);
    lv_label_set_text(s_sys_cache, buf);

    (void)snprintf(buf, sizeof(buf), "cache: %lu", (unsigned long)pending);
    lv_label_set_text(s_dash_cache, buf);

    (void)snprintf(buf, sizeof(buf), "%lu pending", (unsigned long)pending);
    lv_label_set_text(s_cloud_pending, buf);

    const char *ip = app_cloud_ip();
    lv_label_set_text(s_cloud_ip, (ip[0] != '\0') ? ip : "--");

    app_ota_state_t st = app_ota_get_state();
    if (st == APP_OTA_DOWNLOAD)
    {
        (void)snprintf(buf, sizeof(buf), "DOWNLOAD %lu%%",
                       (unsigned long)app_ota_get_progress());
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_ACCENT), 0);
    }
    else if (st == APP_OTA_READY)
    {
        (void)snprintf(buf, sizeof(buf), "READY");
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_ACCENT), 0);
    }
    else if (st == APP_OTA_ERROR)
    {
        (void)snprintf(buf, sizeof(buf), "ERROR");
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_ERROR), 0);
    }
    else
    {
        (void)snprintf(buf, sizeof(buf), "IDLE");
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_MUTED), 0);
    }
    lv_label_set_text(s_sys_ota, buf);

    if (st == APP_OTA_DOWNLOAD)
    {
        uint32_t p = app_ota_get_progress();
        if (p > 100u) { p = 100u; }
        lv_obj_clear_flag(s_ota_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(s_ota_bar, (int32_t)p, LV_ANIM_OFF);
        (void)snprintf(buf, sizeof(buf), "%lu%%", (unsigned long)p);
        lv_label_set_text(s_ota_pct, buf);
    }
    else
    {
        lv_obj_add_flag(s_ota_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ------------------------------ 对外接口 ---------------------------------- */
void gui_home_show(void)
{
    for (int i = 0; i < PAGE_COUNT; i++)
    {
        screen_new(i);
    }

    page_home_create();
    page_control_create();
    page_alarm_create();
    page_cloud_create();
    page_system_create();
    cal_overlay_create();
    ota_overlay_create();

    s_page_idx = PAGE_HOME;
    s_page_req = 0;
    s_page_goto = -1;
    s_cal_req = 0u;
    s_beep_pulse = 0u;
    s_last_sys_ms = (uint32_t)xTaskGetTickCount();
    lv_scr_load(s_pages[PAGE_HOME]);
    update_system();
}

void gui_home_page_request(int delta)
{
    s_page_req = delta;
}

void gui_home_process(void)
{
    int target = s_page_goto;
    if (target >= 0 && target < PAGE_COUNT)
    {
        s_page_goto = -1;
        s_page_req = 0;
        if (target != s_page_idx)
        {
            s_page_idx = target;
            lv_scr_load(s_pages[target]);
            s_last_sys_ms = 0u;
        }
    }
    else
    {
        int req = s_page_req;
        if (req != 0)
        {
            s_page_req = 0;
            s_page_idx = (s_page_idx + req + PAGE_COUNT) % PAGE_COUNT;
            lv_scr_load(s_pages[s_page_idx]);
            s_last_sys_ms = 0u;
        }
    }

    if (s_cal_req)
    {
        s_cal_req = 0u;
        (void)touch_calibrate();
        lv_obj_invalidate(s_pages[s_page_idx]);
        s_last_sys_ms = 0u;
    }

    uint32_t now = (uint32_t)xTaskGetTickCount();
    if (s_beep_pulse && ((int32_t)(now - s_beep_off_ms) >= 0))
    {
        s_beep_pulse = 0u;
        BEEP_OFF();
        update_control();
    }

    /* 手动静音请求（触摸 MUTE 或 KEY3），统一在主循环改状态 */
    if (s_alarm_mute_req)
    {
        s_alarm_mute_req = 0u;
        if (s_alarm_active)
        {
            s_alarm_muted = 1u;
            alarm_refresh_status();
        }
    }

    /* 报警间歇鸣叫：响 200ms / 停 800ms，静音或回到正常即停 */
    if (s_alarm_active && !s_alarm_muted)
    {
        if ((int32_t)(now - s_alarm_timer_ms) >= 0)
        {
            if (s_alarm_sound)
            {
                BEEP_OFF();
                s_alarm_sound = 0u;
                s_alarm_timer_ms = now + pdMS_TO_TICKS(800);
            }
            else if (!s_beep_pulse)   /* BEEP TEST 进行中不抢占 */
            {
                BEEP_ON();
                s_alarm_sound = 1u;
                s_alarm_timer_ms = now + pdMS_TO_TICKS(200);
            }
        }
    }
    else if (s_alarm_sound)
    {
        BEEP_OFF();
        s_alarm_sound = 0u;
    }

    if ((now - s_last_sys_ms) >= pdMS_TO_TICKS(500))
    {
        s_last_sys_ms = now;
        update_system();
    }
}

void gui_home_update_sensor(int t_int, int t_dec, int h_int, int h_dec)
{
    if (s_temp_val != NULL)
    {
        lv_label_set_text_fmt(s_temp_val, "%d.%d", t_int, t_dec);
    }
    if (s_humi_val != NULL)
    {
        lv_label_set_text_fmt(s_humi_val, "%d.%d", h_int, h_dec);
    }

    s_cur_val[ALARM_CH_TEMP] = (int32_t)t_int * 10 + t_dec;
    s_cur_val[ALARM_CH_HUMI] = (int32_t)h_int * 10 + h_dec;
    s_cur_ok[ALARM_CH_TEMP] = 1u;
    s_cur_ok[ALARM_CH_HUMI] = 1u;
}

void gui_home_update_distance(uint16_t dist_cm, uint8_t valid)
{
    if (s_sens_dist != NULL)
    {
        if (valid)
        {
            lv_label_set_text_fmt(s_sens_dist, "%u", (unsigned)dist_cm);
        }
        else
        {
            lv_label_set_text(s_sens_dist, "---");
        }
    }

    s_cur_ok[ALARM_CH_DIST] = valid ? 1u : 0u;
    if (valid)
    {
        s_cur_val[ALARM_CH_DIST] = (int32_t)dist_cm;
    }
}

int gui_home_alarm_active(void)
{
    return (s_alarm_active != 0u) ? 1 : 0;
}

void gui_home_alarm_mute(void)
{
    s_alarm_mute_req = 1u;
}

void gui_home_update_cloud(app_cloud_state_t st, const char *host)
{
    const char *name = "boot";
    uint32_t color = COL_MUTED;

    switch (st)
    {
        case APP_CLOUD_ONLINE: name = "online"; color = COL_ACCENT; break;
        case APP_CLOUD_MQTT:   name = "MQTT..."; color = COL_WARN; break;
        case APP_CLOUD_TCP:    name = "TCP..."; color = COL_WARN; break;
        case APP_CLOUD_WIFI:   name = "WiFi..."; color = COL_WARN; break;
        case APP_CLOUD_RETRY:  name = "retry..."; color = COL_ERROR; break;
        default:               name = "boot"; color = COL_MUTED; break;
    }

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        if (s_top_cloud[i] != NULL)
        {
            lv_label_set_text(s_top_cloud[i], name);
            lv_obj_set_style_text_color(s_top_cloud[i], lv_color_hex(color), 0);
        }
    }

    if (s_cloud_state != NULL)
    {
        lv_label_set_text(s_cloud_state, name);
        lv_obj_set_style_text_color(s_cloud_state, lv_color_hex(color), 0);
    }
    if (s_cloud_host != NULL && host != NULL)
    {
        lv_label_set_text(s_cloud_host, host);
    }
}
