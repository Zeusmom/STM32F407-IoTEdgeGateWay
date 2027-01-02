/**
  ******************************************************************************
  * @file    gui_home.c
  * @brief   五页触摸界面的导航、公共控件和弹窗管理
  *
  *  - 一次创建概览、控制、报警、云端和系统页，翻页时切换已有屏幕。
  *  - 按键请求由界面循环处理，触摸校准确认框和升级进度浮层由此统一管理。
  ******************************************************************************
  */
#include "gui_home.h"
#include "gui_internal.h"

#include "app_offline.h"
#include "app_ota.h"
#include "bsp_touch.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>

static lv_obj_t *s_pages[PAGE_COUNT];
static lv_obj_t *s_top_cloud[PAGE_COUNT];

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

lv_obj_t *gui_label_new(lv_obj_t *parent, const char *text,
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

lv_obj_t *gui_card_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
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

lv_obj_t *gui_button_new(lv_obj_t *parent, lv_coord_t x, lv_coord_t y,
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
        lv_obj_t *l = gui_label_new(b, text, FONT_S, COL_TEXT, 0, 0);
        lv_obj_center(l);
    }
    return b;
}

lv_obj_t *gui_row_value(lv_obj_t *card, lv_coord_t y, const char *name)
{
    (void)gui_label_new(card, name, FONT_S, COL_MUTED, 10, y);
    lv_obj_t *v = gui_label_new(card, "--", FONT_S, COL_TEXT, 96, y);
    lv_obj_set_width(v, 194);
    lv_label_set_long_mode(v, LV_LABEL_LONG_CLIP);
    return v;
}

void gui_topbar(lv_obj_t *scr, const char *title, int idx)
{
    (void)gui_label_new(scr, title, FONT_S, COL_ACCENT, 12, 10);
    s_top_cloud[idx] = gui_label_new(scr, "启动", FONT_S,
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

void gui_nav_create(lv_obj_t *scr, int active)
{
    static const char *const names[PAGE_COUNT] = { "首页", "控制", "报警", "云端", "系统" };
    const lv_coord_t tab_w = (lv_coord_t)(320 / PAGE_COUNT);

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        lv_obj_t *b = gui_button_new(scr, (lv_coord_t)(i * tab_w), 204, tab_w, 36,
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
        lv_obj_t *l = gui_label_new(b, names[i], FONT_S,
                                i == active ? COL_ACCENT_ON : COL_MUTED, 0, 0);
        lv_obj_center(l);
    }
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

    lv_obj_t *dialog = gui_card_new(s_cal_overlay, 0, 0, 280, 132);
    lv_obj_center(dialog);
    (void)gui_label_new(dialog, "重新校准触摸？", FONT_S,
                    COL_TEXT, 16, 12);
    (void)gui_label_new(dialog, "需要依次点击四点", FONT_S,
                    COL_MUTED, 16, 40);

    (void)gui_button_new(dialog, 16, 76, 120, 44, "取消", cal_cancel_event, NULL);
    lv_obj_t *start = gui_button_new(dialog, 144, 76, 120, 44, NULL,
                                 cal_confirm_event, NULL);
    lv_obj_set_style_bg_color(start, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_bg_color(start, lv_color_hex(COL_ACCENT_DARK),
                              LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_t *sl = gui_label_new(start, "开始", FONT_S, COL_ACCENT_ON, 0, 0);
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

    (void)gui_label_new(s_ota_overlay, "升级中", FONT_S, COL_ACCENT, 12, 10);

    s_ota_bar = lv_bar_create(s_ota_overlay);
    lv_obj_set_pos(s_ota_bar, 12, 38);
    lv_obj_set_size(s_ota_bar, 236, 12);
    lv_bar_set_range(s_ota_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(COL_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);

    s_ota_pct = gui_label_new(s_ota_overlay, "0%", FONT_S, COL_MUTED, 12, 58);
    lv_obj_add_flag(s_ota_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* ------------------------------ 周期刷新 ---------------------------------- */
static void update_system(void)
{
    uint32_t pending = offline_cache_count();
    gui_page_control_update();
    gui_page_alarm_update();
    gui_page_home_clock();
    gui_page_cloud_pending(pending);
    gui_page_system_update(pending);

    char buf[8];
    app_ota_state_t st = app_ota_get_state();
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

    gui_page_home_create(s_pages[PAGE_HOME]);
    gui_page_control_create(s_pages[PAGE_CONTROL]);
    gui_page_alarm_create(s_pages[PAGE_ALARM]);
    gui_page_cloud_create(s_pages[PAGE_CLOUD]);
    gui_page_system_create(s_pages[PAGE_SYSTEM], cal_show_event);
    cal_overlay_create();
    ota_overlay_create();

    s_page_idx = PAGE_HOME;
    s_page_req = 0;
    s_page_goto = -1;
    s_cal_req = 0u;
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
    /* 触摸导航指定了目标页时优先处理，并丢弃同一轮尚未处理的相对翻页请求。 */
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

    /* 校准会直接在液晶屏上绘制十字，结束后让图形库重绘整页以清除残留图案。 */
    if (s_cal_req)
    {
        s_cal_req = 0u;
        (void)touch_calibrate();
        lv_obj_invalidate(s_pages[s_page_idx]);
        s_last_sys_ms = 0u;
    }

    uint32_t now = (uint32_t)xTaskGetTickCount();
    if ((now - s_last_sys_ms) >= pdMS_TO_TICKS(500))
    {
        s_last_sys_ms = now;
        update_system();
    }
}

void gui_home_update_cloud(app_cloud_state_t st, const char *host)
{
    const char *name = "启动";
    uint32_t color = COL_MUTED;

    switch (st)
    {
        case APP_CLOUD_ONLINE: name = "在线"; color = COL_ACCENT; break;
        case APP_CLOUD_OTA:    name = "升级中"; color = COL_WARN; break;
        case APP_CLOUD_MQTT:   name = "MQTT中"; color = COL_WARN; break;
        case APP_CLOUD_TCP:    name = "TCP中"; color = COL_WARN; break;
        case APP_CLOUD_RETRY:  name = "重试"; color = COL_ERROR; break;
        default:               name = "启动"; color = COL_MUTED; break;
    }

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        if (s_top_cloud[i] != NULL)
        {
            lv_label_set_text(s_top_cloud[i], name);
            lv_obj_set_style_text_color(s_top_cloud[i], lv_color_hex(color), 0);
        }
    }

    gui_page_cloud_status(name, color, host);
}
