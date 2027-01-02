/**
  ******************************************************************************
  * @file    app_gui_task.c
  * @brief   驱动触摸界面并向其他任务提供图形库内存快照
  *
  *  - 等存储自检完成后初始化显示和触摸，按通道变化刷新读数及有效状态。
  *  - 界面任务独占控件和堆遍历；定时器中断只递增图形库时基。
  *  - 校准等待期间通过进度回调签到，避免把正常等待误判为任务停滞。
  ******************************************************************************
  */
#include "app_gui_task.h"
#include "app_tasks.h"
#include "app_health.h"
#include "app_probe.h"
#include "app_selftest.h"
#include "app_msg.h"
#include "app_cloud.h"
#include "bsp_lcd.h"
#include "bsp_touch.h"
#include "bsp_log.h"
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "gui_home.h"
#include "lvgl.h"

static uint8_t s_mem_request;
static unsigned s_total, s_available;
static TickType_t s_mem_tick;

void app_gui_request_mem(void)
{
    taskENTER_CRITICAL();
    s_mem_request = 1u;
    taskEXIT_CRITICAL();
}

void app_gui_get_mem(unsigned *total, unsigned *available)
{
    taskENTER_CRITICAL();
    uint8_t fresh = xTaskGetTickCount() - s_mem_tick <= pdMS_TO_TICKS(15000u);
    *total = fresh ? s_total : 0u;
    *available = fresh ? s_available : 0u;
    taskEXIT_CRITICAL();
}

/* 仅界面任务遍历 LVGL 堆，临界区只用于交换请求和快照。 */
static void monitor_memory(void)
{
    taskENTER_CRITICAL();
    uint8_t requested = s_mem_request;
    s_mem_request = 0u;
    taskEXIT_CRITICAL();
    TickType_t now = xTaskGetTickCount();
    /* 平时每五秒更新一次统计；收到显式请求时跳过节流，并在采样后输出详细日志。 */
    if (!requested && s_total && now - s_mem_tick < pdMS_TO_TICKS(5000u)) return;

    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    taskENTER_CRITICAL();
    s_total = mon.total_size;
    s_available = mon.free_size;
    s_mem_tick = now;
    taskEXIT_CRITICAL();
    if (requested)
        LOG_INFO("[MEM] LVGL total=%lu free=%lu max_used=%lu frag=%u%%\r\n",
                   (unsigned long)mon.total_size, (unsigned long)mon.free_size,
                   (unsigned long)mon.max_used, (unsigned)mon.frag_pct);
}

static void refresh_sensors(void)
{
    static sensor_msg_t last;
    static uint32_t seq;
    sensor_msg_t msg;
    if (!app_sensor_fetch_latest(&msg, &seq, NULL)) return;

    /* 有效性变化也要刷新，掉线时清除旧读数。 */
    if (msg.valid != last.valid || msg.temp_x10 != last.temp_x10 || msg.humi_x10 != last.humi_x10)
        gui_home_update_sensor(msg.temp_x10, msg.humi_x10, msg.valid);
    if (msg.lux_valid != last.lux_valid || msg.lux != last.lux)
        gui_home_update_lux(msg.lux, msg.lux_valid);
    if (msg.press_valid != last.press_valid || msg.press_pa != last.press_pa)
        gui_home_update_press(msg.press_pa, msg.press_valid);
    if (msg.rs_valid != last.rs_valid || msg.rs_temp_x10 != last.rs_temp_x10 ||
        msg.rs_humi_x10 != last.rs_humi_x10)
        gui_home_update_rs485(msg.rs_temp_x10, msg.rs_humi_x10, msg.rs_valid);
    if (msg.rs_lux_valid != last.rs_lux_valid || msg.rs_mlux != last.rs_mlux)
        gui_home_update_rs_light(msg.rs_mlux, msg.rs_lux_valid);
    last = msg;
}

/* 四点校准可能等待用户数十秒，只有等待循环仍在推进才签到。 */
static void calibration_progress(void)
{
    app_health_beat(APP_HEALTH_GUI);
}

void vGuiTask(void *argument)
{
    (void)argument;
    app_selftest_wait();
    lcd_init();
    lv_port_disp_init();
    touch_set_progress_callback(calibration_progress);
    lv_port_indev_init();
    gui_home_show();

    int last_state = -1;
    for (;;)
    {
        lv_timer_handler();
        gui_home_process();
        monitor_memory();
        refresh_sensors();
        app_cloud_state_t state = app_cloud_get_state();
        if ((int)state != last_state)
        {
            gui_home_update_cloud(state, app_cloud_host());
            last_state = (int)state;
        }
        probe_inc(PROBE_GUI);
        app_health_beat(APP_HEALTH_GUI);
        vTaskDelay(pdMS_TO_TICKS(5u));
    }
}

/* 定时器中断仅推进 LVGL 时基。 */
void app_lvgl_tick_1ms(void)
{
    lv_tick_inc(1u);
}
