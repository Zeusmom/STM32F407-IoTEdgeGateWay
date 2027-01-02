/**
  ******************************************************************************
  * @file    gui_page_system.c
  * @brief   系统页的固件信息、运行时间、缓存和升级状态
  *
  *  - 运行时间由调度节拍换算，无需等待网络授时；缓存栏依次显示待传和丢弃数。
  *  - 校准按钮只触发传入的确认回调，确认框由公共界面模块管理。
  ******************************************************************************
  */
#include "gui_internal.h"
#include "app_config.h"
#include "app_offline.h"
#include "app_ota.h"
#include "FreeRTOS.h"
#include "task.h"

#include <stdio.h>

/* 系统页 */
static lv_obj_t *s_sys_fw;
static lv_obj_t *s_sys_up;
static lv_obj_t *s_sys_cache;
static lv_obj_t *s_sys_ota;

/* ------------------------------ 系统页 ------------------------------------ */
void gui_page_system_create(lv_obj_t *scr, lv_event_cb_t calibrate)
{
    gui_topbar(scr, "系统", PAGE_SYSTEM);

    lv_obj_t *c = gui_card_new(scr, 10, 42, 300, 100);
    s_sys_fw    = gui_row_value(c, 2,  "固件");
    s_sys_up    = gui_row_value(c, 26, "运行时间");
    s_sys_cache = gui_row_value(c, 50, "缓存");
    s_sys_ota   = gui_row_value(c, 74, "升级");

    lv_label_set_text(s_sys_fw, APP_FW_VERSION);
    lv_label_set_text(s_sys_up, "00:00:00");
    lv_label_set_text(s_sys_cache, "0 / 0");
    lv_label_set_text(s_sys_ota, "空闲");

    (void)gui_button_new(scr, 10, 150, 300, 44, "触摸校准",
                     calibrate, NULL);
    gui_nav_create(scr, PAGE_SYSTEM);
}

void gui_page_system_update(uint32_t pending)
{
    uint32_t sec = (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
    char buf[32];

    (void)snprintf(buf, sizeof(buf), "%02lu:%02lu:%02lu",
                   (unsigned long)(sec / 3600u),
                   (unsigned long)((sec / 60u) % 60u),
                   (unsigned long)(sec % 60u));
    lv_label_set_text(s_sys_up, buf);

    /* 第一项是当前积压量，第二项是缓存满时累计丢弃的新报文数。 */
    uint32_t dropped = offline_cache_dropped();
    (void)snprintf(buf, sizeof(buf), "%lu / %lu",
                   (unsigned long)pending, (unsigned long)dropped);
    lv_label_set_text(s_sys_cache, buf);

    app_ota_state_t st = app_ota_get_state();
    if (st == APP_OTA_DOWNLOAD)
    {
        (void)snprintf(buf, sizeof(buf), "下载 %lu%%",
                       (unsigned long)app_ota_get_progress());
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_ACCENT), 0);
    }
    else if (st == APP_OTA_READY)
    {
        (void)snprintf(buf, sizeof(buf), "就绪");
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_ACCENT), 0);
    }
    else if (st == APP_OTA_ERROR)
    {
        (void)snprintf(buf, sizeof(buf), "错误");
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_ERROR), 0);
    }
    else
    {
        (void)snprintf(buf, sizeof(buf), "空闲");
        lv_obj_set_style_text_color(s_sys_ota, lv_color_hex(COL_MUTED), 0);
    }
    lv_label_set_text(s_sys_ota, buf);
}
