/**
  ******************************************************************************
  * @file    gui_home.c
  * @brief   4 页仪表盘：主页 / 云端 / 系统 / 超声波（KEY1/KEY2 翻页）
  ******************************************************************************
  */
#include "gui_home.h"
#include "app_offline.h"
#include "app_ota.h"
#include "FreeRTOS.h"
#include "task.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define PAGE_COUNT       4
#define COL_BG           0x0B0F14u
#define COL_CARD         0x151C24u
#define COL_TEXT         0xE6EDF3u
#define COL_MUTED        0x8B98A5u
#define COL_ACCENT       0x00E0A4u
#define COL_WARN         0xF5A524u
#define COL_ERROR        0xFF5C5Cu

static lv_obj_t *s_pages[PAGE_COUNT];
static lv_obj_t *s_page_no[PAGE_COUNT];

/* 主页 */
static lv_obj_t *s_temp_val;
static lv_obj_t *s_humi_val;
static lv_obj_t *s_dash_cloud;
static lv_obj_t *s_dash_ip;
static lv_obj_t *s_dash_cache;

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

/* 传感器页 */
static lv_obj_t *s_sens_dist;

/* OTA 浮层 */
static lv_obj_t *s_ota_overlay;
static lv_obj_t *s_ota_bar;
static lv_obj_t *s_ota_pct;

static int s_page_idx;
static volatile int s_page_req;
static uint32_t s_last_sys_ms;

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
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_radius(c, 10, 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
}

static lv_obj_t *row_value(lv_obj_t *card, lv_coord_t y, const char *name)
{
    (void)label_new(card, name, &lv_font_montserrat_14, COL_MUTED, 10, y);
    return label_new(card, "--", &lv_font_montserrat_14, COL_TEXT, 96, y);
}

static void topbar(lv_obj_t *scr, const char *title, int idx)
{
    (void)label_new(scr, title, &lv_font_montserrat_14, COL_ACCENT, 12, 10);

    s_page_no[idx] = label_new(scr, "", &lv_font_montserrat_14, COL_MUTED, 276, 10);
    char buf[16];
    (void)snprintf(buf, sizeof(buf), "%d/%d", idx + 1, PAGE_COUNT);
    lv_label_set_text(s_page_no[idx], buf);
}

static void screen_new(int idx)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    s_pages[idx] = scr;
}

/* ------------------------------ 主页 -------------------------------------- */
static void page_home_create(void)
{
    lv_obj_t *scr = s_pages[0];
    topbar(scr, "EDGE GATEWAY", 0);

    lv_obj_t *tc = card_new(scr, 10, 42, 146, 86);
    (void)label_new(tc, "TEMPERATURE", &lv_font_montserrat_14, COL_MUTED, 10, 8);
    s_temp_val = label_new(tc, "--.-", &lv_font_montserrat_20, COL_TEXT, 10, 30);
    (void)label_new(tc, "C", &lv_font_montserrat_14, COL_MUTED, 118, 38);

    lv_obj_t *hc = card_new(scr, 164, 42, 146, 86);
    (void)label_new(hc, "HUMIDITY", &lv_font_montserrat_14, COL_MUTED, 10, 8);
    s_humi_val = label_new(hc, "--.-", &lv_font_montserrat_20, COL_TEXT, 10, 30);
    (void)label_new(hc, "%", &lv_font_montserrat_14, COL_MUTED, 118, 38);

    lv_obj_t *cc = card_new(scr, 10, 136, 300, 36);
    s_dash_cloud = label_new(cc, "cloud: boot", &lv_font_montserrat_14, COL_MUTED, 10, 10);

    s_dash_ip = label_new(scr, "ip: --", &lv_font_montserrat_14, COL_MUTED, 12, 180);
    s_dash_cache = label_new(scr, "cache: 0", &lv_font_montserrat_14, COL_MUTED, 12, 200);
    (void)label_new(scr, "KEY1 <   KEY2 >", &lv_font_montserrat_14, COL_MUTED, 178, 218);
}

/* ------------------------------ 云端页 ------------------------------------ */
static void page_cloud_create(void)
{
    lv_obj_t *scr = s_pages[1];
    topbar(scr, "CLOUD LINK", 1);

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

    (void)label_new(scr, "KEY1 <   KEY2 >", &lv_font_montserrat_14, COL_MUTED, 178, 218);
}

/* ------------------------------ 系统页 ------------------------------------ */
static void page_system_create(void)
{
    lv_obj_t *scr = s_pages[2];
    topbar(scr, "SYSTEM", 2);

    lv_obj_t *c = card_new(scr, 10, 42, 300, 128);
    s_sys_fw   = row_value(c, 8,  "FIRMWARE");
    s_sys_up   = row_value(c, 36, "UPTIME");
    s_sys_cache = row_value(c, 64, "CACHE");
    s_sys_ota  = row_value(c, 92, "OTA");

    lv_label_set_text(s_sys_fw, "v0.5-Step18");
    lv_label_set_text(s_sys_up, "00:00:00");
    lv_label_set_text(s_sys_cache, "0 / 0");
    lv_label_set_text(s_sys_ota, "IDLE");

    (void)label_new(scr, "KEY0 LED    KEY3 BEEP", &lv_font_montserrat_14, COL_MUTED, 12, 184);
    (void)label_new(scr, "KEY1 <   KEY2 >", &lv_font_montserrat_14, COL_MUTED, 178, 210);
}

/* ------------------------------ 传感器页 ---------------------------------- */
static void page_sensors_create(void)
{
    lv_obj_t *scr = s_pages[3];
    topbar(scr, "ULTRASONIC", 3);

    lv_obj_t *dc = card_new(scr, 10, 42, 300, 110);
    (void)label_new(dc, "DISTANCE", &lv_font_montserrat_14, COL_MUTED, 12, 10);
    s_sens_dist = label_new(dc, "---", &lv_font_montserrat_20, COL_TEXT, 12, 40);
    (void)label_new(dc, "cm", &lv_font_montserrat_14, COL_MUTED, 104, 48);
    (void)label_new(scr, "KEY1 <   KEY2 >", &lv_font_montserrat_14, COL_MUTED, 178, 210);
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
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(0x2A3542), LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);

    s_ota_pct = label_new(s_ota_overlay, "0%", &lv_font_montserrat_14, COL_MUTED, 12, 58);
    lv_obj_add_flag(s_ota_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* ------------------------------ 周期刷新 ---------------------------------- */
static void update_system(void)
{
    uint32_t sec = (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
    char buf[32];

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
    (void)snprintf(buf, sizeof(buf), "ip: %s", (ip[0] != '\0') ? ip : "--");
    lv_label_set_text(s_dash_ip, buf);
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
        if (p > 100u) p = 100u;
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
    screen_new(0);
    screen_new(1);
    screen_new(2);
    screen_new(3);

    page_home_create();
    page_cloud_create();
    page_system_create();
    page_sensors_create();
    ota_overlay_create();

    s_page_idx = 0;
    s_page_req = 0;
    s_last_sys_ms = (uint32_t)xTaskGetTickCount();
    lv_scr_load(s_pages[0]);
}

void gui_home_page_request(int delta)
{
    s_page_req = delta;
}

void gui_home_process(void)
{
    int req = s_page_req;
    if (req != 0)
    {
        s_page_req = 0;
        int idx = (s_page_idx + req + PAGE_COUNT) % PAGE_COUNT;
        s_page_idx = idx;
        lv_scr_load(s_pages[idx]);
        s_last_sys_ms = 0u;
    }

    uint32_t now = (uint32_t)xTaskGetTickCount();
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
}

void gui_home_update_distance(uint16_t dist_cm, uint8_t valid)
{
    char buf[16];
    if (s_sens_dist != NULL)
    {
        if (valid)
        {
            (void)snprintf(buf, sizeof(buf), "%u", (unsigned)dist_cm);
        }
        else
        {
            (void)snprintf(buf, sizeof(buf), "---");
        }
        lv_label_set_text(s_sens_dist, buf);
    }
}

void gui_home_update_cloud(app_cloud_state_t st, const char *host)
{
    const char *name = "boot";
    uint32_t color = COL_MUTED;
    char buf[48];

    switch (st)
    {
        case APP_CLOUD_ONLINE: name = "online"; color = COL_ACCENT; break;
        case APP_CLOUD_MQTT:   name = "MQTT..."; color = COL_WARN; break;
        case APP_CLOUD_TCP:    name = "TCP..."; color = COL_WARN; break;
        case APP_CLOUD_WIFI:   name = "WiFi..."; color = COL_WARN; break;
        case APP_CLOUD_RETRY:  name = "retry..."; color = COL_ERROR; break;
        default:               name = "boot"; color = COL_MUTED; break;
    }

    if (s_dash_cloud != NULL)
    {
        if (st == APP_CLOUD_ONLINE && host != NULL && host[0] != '\0')
        {
            (void)snprintf(buf, sizeof(buf), "cloud: %s", host);
        }
        else
        {
            (void)snprintf(buf, sizeof(buf), "cloud: %s", name);
        }
        lv_label_set_text(s_dash_cloud, buf);
        lv_obj_set_style_text_color(s_dash_cloud, lv_color_hex(color), 0);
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
