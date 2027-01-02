/**
  ******************************************************************************
  * @file    gui_page_alarm.c
  * @brief   报警页面的通道切换、双滑块调节和静音操作
  *
  *  - 切换通道时同步量程及上下限，程序回填滑块期间暂时忽略数值变化事件。
  *  - 越限与静音状态来自报警服务，界面只回显实际生效的阈值。
  ******************************************************************************
  */
#include "gui_internal.h"
#include "app_fixed.h"
#include "alarm_service.h"

#include <stdio.h>
#include <string.h>

/* 报警页 */
static lv_obj_t *s_ch_btn[ALARM_CH_COUNT];
static lv_obj_t *s_ch_lbl[ALARM_CH_COUNT];
static lv_obj_t *s_alarm_min_sl;
static lv_obj_t *s_alarm_max_sl;
static lv_obj_t *s_alarm_min_lbl;
static lv_obj_t *s_alarm_max_lbl;
static lv_obj_t *s_alarm_cur;
static lv_obj_t *s_alarm_state;

static const char *const k_ch_name[ALARM_CH_COUNT] = { "温度", "湿度", "光照" };
static const int32_t k_ch_min[ALARM_CH_COUNT] = { 0, 0, 0 };
static const int32_t k_ch_max[ALARM_CH_COUNT] = { 60, 100, 2000 };

static int s_ch_sel;
static uint8_t s_alarm_updating;               /* 程序化改滑块时抑制回调写入 */
static void alarm_slider_event(lv_event_t *e);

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

/* 显示所选通道当前的下限与上限 */
static void alarm_refresh_limits(void)
{
    if (s_alarm_min_lbl == NULL)
    {
        return;
    }
    int ch = s_ch_sel;
    alarm_status_t status = alarm_status(ch);
    const char *unit = (ch == ALARM_CH_LUX) ? "lx" :
                       ((ch == ALARM_CH_TEMP) ? "C" : "%RH");

    lv_label_set_text_fmt(s_alarm_min_lbl, "下限  %d %s",
                          (int)status.lo, unit);
    lv_label_set_text_fmt(s_alarm_max_lbl, "上限  %d %s",
                          (int)status.hi, unit);
}

void gui_page_alarm_update(void)
{
    if (s_alarm_state == NULL)
    {
        return;
    }
    int ch = s_ch_sel;

    alarm_status_t status = alarm_status(ch);
    if (!status.valid)
    {
        lv_label_set_text(s_alarm_cur, "无数据");
    }
    else if (ch == ALARM_CH_LUX)
    {
        lv_label_set_text_fmt(s_alarm_cur, "%d lx", (int)status.value);
    }
    else
    {
        char text[16];
        app_format_x10(text, sizeof(text), status.value);
        lv_label_set_text_fmt(s_alarm_cur, "%s %s", text, ch == ALARM_CH_TEMP ? "C" : "%RH");
    }

    if (!status.bad_mask)
    {
        lv_label_set_text(s_alarm_state, "正常");
        lv_obj_set_style_text_color(s_alarm_state, lv_color_hex(COL_MUTED), 0);
    }
    else
    {
        /* 显示具体是哪个通道越限，避免在其它通道页误以为正常 */
        char txt[32] = "";
        const char *sep = "";
        for (int i = 0; i < ALARM_CH_COUNT; i++)
        {
            if (status.bad_mask & (1u << i))
            {
                size_t n = strlen(txt);
                (void)snprintf(&txt[n], sizeof(txt) - n, "%s%s", sep, k_ch_name[i]);
                sep = ",";
            }
        }
        if (status.muted)
        {
            lv_label_set_text_fmt(s_alarm_state, "已静音 %s", txt);
            lv_obj_set_style_text_color(s_alarm_state, lv_color_hex(COL_WARN), 0);
        }
        else
        {
            lv_label_set_text_fmt(s_alarm_state, "报警 %s", txt);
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
    alarm_status_t status = alarm_status(ch);
    s_alarm_updating = 1u;
    lv_slider_set_range(s_alarm_min_sl, k_ch_min[ch], k_ch_max[ch]);
    lv_slider_set_range(s_alarm_max_sl, k_ch_min[ch], k_ch_max[ch]);
    lv_slider_set_value(s_alarm_min_sl, status.lo, LV_ANIM_OFF);
    lv_slider_set_value(s_alarm_max_sl, status.hi, LV_ANIM_OFF);
    s_alarm_updating = 0u;

    alarm_refresh_limits();
    gui_page_alarm_update();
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

    /* 滑块越过另一端时服务会限制新值，用实际生效值把滑块移回允许的位置。 */
    int32_t applied = alarm_set_limit(ch, is_max, v);
    if (applied != v)
    {
        s_alarm_updating = 1u;
        lv_slider_set_value(sl, applied, LV_ANIM_OFF);
        s_alarm_updating = 0u;
    }
    alarm_refresh_limits();
    gui_page_alarm_update();
}

static void alarm_mute_event(lv_event_t *e)
{
    (void)e;
    (void)alarm_mute();
    gui_page_alarm_update();
}

void gui_page_alarm_create(lv_obj_t *scr)
{
    gui_topbar(scr, "报警限值", PAGE_ALARM);

    for (int i = 0; i < ALARM_CH_COUNT; i++)
    {
        lv_coord_t x = (lv_coord_t)(8 + i * 103);
        s_ch_btn[i] = gui_button_new(scr, x, 40, 98, 28, NULL, alarm_ch_event,
                                 (void *)(intptr_t)i);
        s_ch_lbl[i] = gui_label_new(s_ch_btn[i], k_ch_name[i],
                                FONT_S, COL_MUTED, 0, 0);
        lv_obj_center(s_ch_lbl[i]);
    }

    s_alarm_min_lbl = gui_label_new(scr, "下限", FONT_S, COL_MUTED, 10, 72);
    s_alarm_min_sl = slider_new(scr, 10, 90, 300, 0);
    s_alarm_max_lbl = gui_label_new(scr, "上限", FONT_S, COL_MUTED, 10, 112);
    s_alarm_max_sl = slider_new(scr, 10, 130, 300, 1);

    lv_obj_t *sc = gui_card_new(scr, 10, 152, 300, 46);
    s_alarm_cur = gui_label_new(sc, "--", FONT_S, COL_TEXT, 10, 4);
    s_alarm_state = gui_label_new(sc, "正常", FONT_S, COL_MUTED, 10, 24);
    (void)gui_button_new(sc, 196, 7, 92, 32, "静音", alarm_mute_event, NULL);

    gui_nav_create(scr, PAGE_ALARM);
    alarm_ch_select(ALARM_CH_TEMP);
}
