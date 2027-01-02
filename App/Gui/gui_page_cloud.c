/**
  ******************************************************************************
  * @file    gui_page_cloud.c
  * @brief   显示以太网连接信息和离线缓存积压量
  *
  *  - 建页时填入本机地址和上行主题，连接状态或服务器信息变化时单独刷新。
  *  - 待传数量由公共界面循环传入，页面无需直接读取闪存记录。
  ******************************************************************************
  */
#include "gui_internal.h"
#include "app_cloud.h"

#include <stdio.h>

/* 云端页 */
static lv_obj_t *s_cloud_state;
static lv_obj_t *s_cloud_host;
static lv_obj_t *s_cloud_pending;

/* ------------------------------ 云端页 ------------------------------------ */
void gui_page_cloud_create(lv_obj_t *scr)
{
    gui_topbar(scr, "云端链路", PAGE_CLOUD);

    lv_obj_t *c = gui_card_new(scr, 10, 42, 300, 108);
    s_cloud_state   = gui_row_value(c, 4,  "状态");
    lv_label_set_text(gui_row_value(c, 24, "链路"), "Ethernet / RK3568");
    s_cloud_host    = gui_row_value(c, 44, "服务器");
    lv_label_set_text(gui_row_value(c, 64, "本机地址"), app_cloud_ip());
    lv_label_set_text(gui_row_value(c, 84, "主题"), app_cloud_topic());

    lv_label_set_text(s_cloud_state, "启动");
    lv_label_set_text(s_cloud_host, app_cloud_host());

    lv_obj_t *p = gui_card_new(scr, 10, 156, 300, 44);
    s_cloud_pending = gui_row_value(p, 12, "缓存");
    gui_nav_create(scr, PAGE_CLOUD);
}

void gui_page_cloud_pending(uint32_t pending)
{
    char buf[32];
    (void)snprintf(buf, sizeof(buf), "%lu 待传", (unsigned long)pending);
    lv_label_set_text(s_cloud_pending, buf);
}

void gui_page_cloud_status(const char *name, uint32_t color, const char *host)
{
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
