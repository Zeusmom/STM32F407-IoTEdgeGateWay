/**
  ******************************************************************************
  * @file    app_key_task.c
  * @brief   按键事件分发、蜂鸣器定时更新和运行心跳
  *
  *  - 按键 0 切换指示灯，按键 1、2 翻页，按键 3 优先处理报警静音。
  *  - 约每十毫秒扫描一次，即使没有按键事件也要推进蜂鸣器计时并签到。
  ******************************************************************************
  */
#include "app_tasks.h"
#include "app_config.h"
#include "app_health.h"
#include "app_probe.h"
#include "alarm_service.h"
#include "device_control.h"
#include "bsp_gpio.h"
#include "bsp_log.h"
#include "bsp_iwdg.h"
#include "gui_home.h"

extern volatile uint32_t g_tim7_1ms;

void vKeyTask(void *argument)
{
    (void)argument;
    TickType_t last = 0u;
    log_banner(APP_FW_VERSION);
    for (;;)
    {
        switch (key_scan())
        {
            case KEY0_EVENT: device_led_toggle(); break;
            case KEY1_EVENT: gui_home_page_request(-1); break;
            case KEY2_EVENT: gui_home_page_request(1); break;
            case KEY3_EVENT:
                /* 报警期间只静音，避免重复按键重新开启蜂鸣器。 */
                if (!alarm_mute()) device_beep_toggle();
                break;
            default: break;
        }
        /* 蜂鸣器的短鸣和间歇报警依赖周期调用，即使所有按键都已松开也要继续计时。 */
        device_control_step();
        probe_inc(PROBE_KEY);
        app_health_beat(APP_HEALTH_KEY);

        TickType_t now = xTaskGetTickCount();
        if (now - last >= pdMS_TO_TICKS(10000u))
        {
            last = now;
            LOG_DEBUG("[HEARTBEAT] up=%lu s, tim7_tick=%lu, tick=%lu, wdg_feed=%lu\r\n",
                       (unsigned long)(now / configTICK_RATE_HZ), (unsigned long)g_tim7_1ms,
                       (unsigned long)now, (unsigned long)bsp_iwdg_feed_count());
        }
        vTaskDelay(pdMS_TO_TICKS(10u));
    }
}
