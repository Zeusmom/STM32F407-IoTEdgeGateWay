/**
  ******************************************************************************
  * @file    app_tasks.c
  * @brief   应用任务实现：vKeyTask（按键+心跳）、vSensorTask（DHT11）
  *
  *  任务/栈/优先级集中定义见文件末尾 app_tasks_create()，新增任务只改那里。
  ******************************************************************************
  */
#include "app_tasks.h"
#include "bsp_gpio.h"
#include "bsp_uart.h"
#include "bsp_dht11.h"
#include "bsp_ultrasonic.h"
#include "bsp_spi1_w25q.h"
#include "bsp_i2c_at24c02.h"
#include "bsp_lcd.h"
#include "bsp_touch.h"
#include "bsp_sram.h"
#include "lv_port_disp.h"
#include "lv_port_indev.h"
#include "gui_home.h"
#include "app_msg.h"
#include "app_pack.h"
#include "app_cloud.h"
#include "bsp_iwdg.h"
#include "main.h"
#include <string.h>

extern UART_HandleTypeDef huart1;
extern volatile uint32_t g_tim7_1ms;   /* TIM7 1ms 计数（main.c 定义） */

/* ============================ 任务间同步标志 ============================== */
/* SRAM 走马灯自检会重写全部 1MB（含 LVGL 堆区），GUI 任务必须等它结束 */
volatile uint8_t g_sram_test_done = 0;

/* 传感器采样序号（随 sensor_msg_t.seq 投递，供丢帧诊断） */
static uint32_t s_sensor_seq = 0;

/* ============================ 日志策略（调试降噪） ======================== */
/* 周期性日志改为"状态变化立即打印 + 相同状态按间隔提醒"，避免刷屏淹没调试信息 */
#define LOG_HEARTBEAT_SEC    10u   /* 心跳间隔秒数；0=完全关闭 */
#define LOG_DHT11_SAME_SEC   30u   /* DHT11 相同结果重复提醒间隔秒；0=只报变化 */
#define LOG_TOUCH_ECHO       1     /* 触摸坐标回显；0=静默（校准提示不受影响） */
#define GUI_BOOT_LOG         0     /* GUI 启动四步插桩日志；定位问题时改 1 */

/* ====================== 传感器数据源选择（Step12） ======================== */
/* 1=模拟温湿度（60s 缓变；仅用于无传感器时验证上屏/上行闭环）
 * 0=真实 DHT11 采样（数据脚 PA15 / CubeMX 标签 DHT11_TEMP，映射见 bsp_dht11.h）；
 *   当前已接真机并板验通过，需退回仿真时改回 1 重编译 */
#define SENSOR_SIMULATE      0

/* ============================ 按键 + 心跳任务 ============================= */
/* 10ms 周期扫描（key_scan 内部消抖）：KEY0 翻转 LED0，KEY1/KEY2 翻页，KEY3 蜂鸣器；
 * 每秒一条心跳日志（FreeRTOS tick 驱动，同时报告 TIM7 计数用于交叉验证）。 */
static void vKeyTask(void *pvParameters)
{
    key_event_t ev;
    static uint32_t last_ms = 0;

    bsp_gpio_init_check();
    log_banner();

    for (;;)
    {
        ev = key_scan();
        switch (ev)
        {
            case KEY0_EVENT: LED0_TOGGLE(); log_printf("[KEY] KEY0 -> LED0 toggle\r\n"); break;
            case KEY1_EVENT: gui_home_page_request(-1); log_printf("[KEY] KEY1 -> page prev\r\n"); break;
            case KEY2_EVENT: gui_home_page_request(1);  log_printf("[KEY] KEY2 -> page next\r\n"); break;
            case KEY3_EVENT:
                /* 报警期间 KEY3 静音，平时仍为蜂鸣器开关 */
                if (gui_home_alarm_active())
                {
                    gui_home_alarm_mute();
                    log_printf("[KEY] KEY3 -> mute alarm\r\n");
                }
                else
                {
                    BEEP_TOGGLE();
                    log_printf("[KEY] KEY3 -> BEEP toggle\r\n");
                }
                break;
            default: break;
        }

#if LOG_HEARTBEAT_SEC > 0
        uint32_t now = (uint32_t)xTaskGetTickCount();
        if ((now - last_ms) >= LOG_HEARTBEAT_SEC * 1000u)
        {
            last_ms = now;
            log_printf("[HEARTBEAT] up=%lu s, tim7_tick=%lu, tick=%lu\r\n",
                       (unsigned long)(now / 1000),
                       (unsigned long)g_tim7_1ms,
                       (unsigned long)now);
        }
#endif

        vTaskDelay(pdMS_TO_TICKS(10));   /* 与 key_scan 消抖节奏一致 */
    }
}

/* ============================ 存储自检（Step7） =========================== */
/* W25Q128：JEDEC ID + 扇区擦/写/读回比对；AT24C02：8B 写读回比对。
 * W25Q128 0x000000 扇区为测试区（后续 LittleFS/参数区将重新规划布局）。 */
static void storage_selftest(void)
{
    /* ---- W25Q128 ---- */
    uint8_t id[3] = {0};
    uint8_t ret = w25_read_jedec_id(id);
    uint8_t id_ok = (ret == W25_OK && id[0] == 0xEF && id[1] == 0x40 && id[2] == 0x18);

    if (ret != W25_OK)
    {
        log_printf("[W25] SPI error, check wiring (PB3/4/5, PG8=CS)\r\n");
    }
    else
    {
        log_printf("[W25] JEDEC ID: %02X %02X %02X %s\r\n", id[0], id[1], id[2],
                   id_ok ? "(W25Q128 OK)" : "(unexpected, check chip)");
    }

    if (id_ok)
    {
        static uint8_t wbuf[64], rbuf[64];
        for (uint32_t i = 0; i < sizeof(wbuf); i++)
        {
            wbuf[i] = (uint8_t)(i + 1);
        }

        uint8_t err = w25_erase_sector(0);
        if (err == W25_OK) { err = w25_write(0, wbuf, sizeof(wbuf)); }
        if (err == W25_OK) { err = w25_read(0, rbuf, sizeof(rbuf)); }

        if (err == W25_OK && memcmp(wbuf, rbuf, sizeof(wbuf)) == 0)
        {
            log_printf("[W25] erase/write/read test PASS (64B @ sector 0)\r\n");
        }
        else
        {
            log_printf("[W25] erase/write/read test FAIL (err=%u)\r\n", err);
        }
    }

    /* ---- AT24C02 ---- */
    static uint8_t aw[8] = {0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE};
    uint8_t ar[8] = {0};
    uint8_t ret2 = at24c02_write(0x00, aw, sizeof(aw));

    if (ret2 == AT24C02_OK)
    {
        ret2 = at24c02_read(0x00, ar, sizeof(ar));
    }

    if (ret2 == AT24C02_OK && memcmp(aw, ar, sizeof(aw)) == 0)
    {
        log_printf("[AT24C02] write/read test PASS (8B @ 0x00)\r\n");
    }
    else
    {
        log_printf("[AT24C02] test FAIL (err=%u, check PB8/PB9 pull-up)\r\n", ret2);
    }
}

/* ============================ DHT11 采样任务 ============================== */
/* 每 2s 采样一次（DHT11 要求采样间隔 ≥1s），上电先延时 1.5s 等传感器稳定。
 * Step12：采样结果封装成 sensor_msg_t，经 app_msg 发布/订阅快照送给 GUI/上云；
 * SENSOR_SIMULATE=1 时用模拟缓变温湿度替代真机采样（仅调试闭环用）。 */
#if SENSOR_SIMULATE
static void sensor_simulate(sensor_msg_t *msg)
{
    /* 60s 一循环的缓变：temp 25.0~27.9C，humi 50~59 %RH，步进与 DHT11 分辨率一致 */
    uint32_t t = ((uint32_t)xTaskGetTickCount() / 1000u) % 60u;
    msg->valid    = 1;
    msg->temp_int = (int16_t)(25 + t / 10);
    msg->temp_dec = (uint8_t)((t % 10) * 1);        /* 0~9，0.1C 步进 */
    msg->humi_int = (int16_t)(50 + t / 10);
    msg->humi_dec = (uint8_t)((t % 10) * 1);
}
#endif

static void vSensorTask(void *pvParameters)
{
    sensor_msg_t  msg;
    dht11_data_t  d;
    /* 降噪：状态/数值变化立即打印；不变时按 LOG_DHT11_SAME_SEC 提醒一次 */
    uint8_t  last_ret = 0xFF;
    uint8_t  last_temp = 0xFF, last_humi = 0xFF;
    uint32_t last_print_tick = 0;
    static char json[APP_PACK_JSON_SIZE];   /* 封包输出缓冲（静态，不占栈） */

    if (dht11_init() != 0)
    {
        log_printf("[DHT11] DWT init failed\r\n");
    }
    app_pack_init();   /* Step15：cJSON 钩子挂 FreeRTOS 堆 */

    storage_selftest();   /* Step7：W25Q128 + AT24C02 自检（一次性） */

    /* Step10：外部 SRAM 1MB 走马灯自检（一次性，~1.2s；结束前 GUI 禁用 SRAM） */
    uint32_t sram_fail_addr = 0;
    if (sram_selftest(&sram_fail_addr) == 0)
    {
        log_printf("[SRAM] 1MB walk test PASS (0x%08lX~0x%08lX)\r\n",
                   (unsigned long)SRAM_BASE_ADDR,
                   (unsigned long)(SRAM_BASE_ADDR + SRAM_SIZE - 1u));
    }
    else
    {
        log_printf("[SRAM] 1MB walk test FAIL @0x%08lX (check NE3/WriteOp/A0~A18)\r\n",
                   (unsigned long)sram_fail_addr);
    }
    g_sram_test_done = 1;

    vTaskDelay(pdMS_TO_TICKS(1500));

    for (;;)
    {
#if SENSOR_SIMULATE
        memset(&msg, 0, sizeof(msg));
        msg.seq     = ++s_sensor_seq;
        msg.tick_ms = (uint32_t)xTaskGetTickCount();
        sensor_simulate(&msg);
        uint8_t ret = DHT11_OK;
        d.temp_int = msg.temp_int;  d.temp_dec = msg.temp_dec;
        d.humi_int = msg.humi_int;  d.humi_dec = msg.humi_dec;
#else
        uint8_t ret = dht11_read(&d);
        memset(&msg, 0, sizeof(msg));
        msg.seq     = ++s_sensor_seq;
        msg.tick_ms = (uint32_t)xTaskGetTickCount();
        msg.valid   = (ret == DHT11_OK);
        if (ret == DHT11_OK)
        {
            msg.temp_int = d.temp_int;  msg.temp_dec = d.temp_dec;
            msg.humi_int = d.humi_int;  msg.humi_dec = d.humi_dec;
        }
#endif

        /* 超声波：发 Trig 脉冲后等 Echo 回波完成 */
        ultrasonic_start();

        vTaskDelay(pdMS_TO_TICKS(80));  /* SR04 最长 400cm ≈ 23ms，80ms 足够 */

        msg.distance_valid = ultrasonic_get_cm(&msg.distance_cm);

        /* 发布最新快照：gui/net 各自独立跟踪序号取数（互不抢消息） */
        app_sensor_publish(&msg);

        /* Step15：JSON 封包 + 回读自检（payload 即将来 MQTT 上报原文） */
        int jlen = app_pack_sensor_json(&msg, json, sizeof(json));
        if (jlen > 0 && app_pack_validate(json) == 0)
        {
            log_printf("[PACK] %s\r\n", json);
        }
        else
        {
            log_printf("[PACK] build/validate FAILED (len=%d)\r\n", jlen);
        }

        uint8_t changed = (ret != last_ret) ||
                          (ret == DHT11_OK && (d.temp_int != last_temp ||
                                               d.humi_int != last_humi));
        uint32_t now = (uint32_t)xTaskGetTickCount();

        if (changed || (now - last_print_tick) >= LOG_DHT11_SAME_SEC * 1000u)
        {
            last_print_tick = now;
            if (ret == DHT11_OK)
            {
                last_temp = d.temp_int;
                last_humi = d.humi_int;
            }
            switch (ret)
            {
                case DHT11_OK:
                    log_printf("[DHT11] temp=%d.%d C, humi=%d.%d %RH\r\n",
                               d.temp_int, d.temp_dec, d.humi_int, d.humi_dec);
                    break;
                case DHT11_ERR_CHECKSUM:
                    log_printf("[DHT11] checksum error, retry...\r\n");
                    break;
                default:
                    log_printf("[DHT11] no response, check wiring\r\n");
                    break;
            }
        }
        last_ret = ret;
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

/* ============================ GUI 任务（Step11） ========================== */
/* 由任意任务登记，GUI 任务在下一轮统一读取 LVGL 内存状态；重复请求可合并 */
static volatile uint8_t s_gui_mem_req;

static void gui_process_mem_request(void)
{
    lv_mem_monitor_t mon;

    if (s_gui_mem_req == 0u) return;
    s_gui_mem_req = 0u;

    lv_mem_monitor(&mon);
    log_printf("[MEM] LVGL total=%lu free=%lu max_used=%lu frag=%u%%\r\n",
               (unsigned long)mon.total_size,
               (unsigned long)mon.free_size,
               (unsigned long)mon.max_used,
               (unsigned)mon.frag_pct);
}

/* lv_init + 显示/输入端口初始化 + 主界面，循环调 lv_timer_handler()（5ms）。
 * LVGL 单任务访问模型：lv_* 调用只允许出现在本任务及其静态辅助函数。
 * 校准参数无效时 lv_port_indev_init 内部自动进四点校准（屏上黄十字）。 */
static void vGuiTask(void *pvParameters)
{
    sensor_msg_t  msg;
    sensor_msg_t  last = { .valid = 0 };   /* 最近一次有效数据（valid 后才上屏） */
    uint32_t      gui_last_seq = 0;        /* 本消费者已处理的序号（独立跟踪） */

    /* 等 SRAM 走马灯自检结束：它会重写整个 1MB（含 LVGL 堆/绘制缓冲区） */
    while (g_sram_test_done == 0)
    {
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    lcd_init();              /* FSMC + ILI9341 + 背光（内部 HAL_Delay 上电时序） */
#if GUI_BOOT_LOG
    log_printf("[GUI] step1 lcd ok\r\n");
#endif
    lv_port_disp_init();     /* 内部调 lv_init()，绘制缓冲在外部 SRAM */
#if GUI_BOOT_LOG
    log_printf("[GUI] step2 disp ok\r\n");
#endif
    lv_port_indev_init();    /* touch_init：加载/校准校准参数，注册 POINTER 设备 */
#if GUI_BOOT_LOG
    log_printf("[GUI] step3 indev ok\r\n");
#endif
    gui_home_show();         /* 首个验证界面 */
#if GUI_BOOT_LOG
    log_printf("[GUI] step4 home ok\r\n");
#endif

    log_printf("[GUI] lvgl %d.%d.%d started\r\n",
               lv_version_major(), lv_version_minor(), lv_version_patch());

    for (;;)
    {
        lv_timer_handler();               /* LVGL 任务处理（刷新/输入/动画） */
        gui_home_process();               /* 翻页请求 + 系统页周期刷新 */
        gui_process_mem_request();        /* mem 命令的 LVGL 部分只在此任务执行 */

        /* 非阻塞取最新快照（发布/订阅模型，见 app_msg.h）。
         * LVGL 单任务模型：lv_* 调用只在本任务，取数只是数据搬运不碰 lv。 */
        if (app_sensor_fetch_latest(&msg, &gui_last_seq, NULL))
        {
            last = msg;
        }
        if (last.valid)
        {
            /* 温湿度变化才刷新；DHT11 失效不影响超声波更新 */
            static int last_ti = -1, last_td = -1, last_hi = -1, last_hd = -1;
            if (last.temp_int != last_ti || last.temp_dec != last_td ||
                last.humi_int != last_hi || last.humi_dec != last_hd)
            {
                last_ti = last.temp_int;  last_td = last.temp_dec;
                last_hi = last.humi_int;  last_hd = last.humi_dec;
                gui_home_update_sensor(last.temp_int, last.temp_dec,
                                       last.humi_int, last.humi_dec);
            }
        }
        {
            static uint16_t last_dist = 0xFFFFu;
            static uint8_t last_dist_valid = 0xFFu;
            if (last.distance_cm != last_dist || last.distance_valid != last_dist_valid)
            {
                last_dist = last.distance_cm;
                last_dist_valid = last.distance_valid;
                gui_home_update_distance(last.distance_cm, last.distance_valid);
            }
        }

        /* 上云状态：状态或 IP 变化才刷新 */
        {
            static int  last_cs = -1;
            static char last_host[32] = "";
            app_cloud_state_t cs = app_cloud_get_state();
            const char *host = app_cloud_host();

            if ((int)cs != last_cs || strcmp(host, last_host) != 0)
            {
                last_cs = (int)cs;
                strncpy(last_host, host, sizeof(last_host) - 1u);
                last_host[sizeof(last_host) - 1u] = '\0';
                gui_home_update_cloud(cs, last_host);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(5));     /* 配合 LV_DISP_DEF_REFR_PERIOD=30ms */
    }
}

/* ============================ LVGL 时间基准 =============================== */
/* TIM7 1ms 中断调用（main.c 回调），lv_tick_inc 仅递增计数，中断安全 */
void app_lvgl_tick_1ms(void)
{
    lv_tick_inc(1);
}

/* ============================ 栈溢出钩子 ================================== */
/* configCHECK_FOR_STACK_OVERFLOW=2 时触发：直接 UART 报出任务名后死循环 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    const char msg[] = "\r\n[ASSERT] Stack overflow in task: ";
    HAL_UART_Transmit(&huart1, (uint8_t *)msg, sizeof(msg) - 1, 100);
    HAL_UART_Transmit(&huart1, (uint8_t *)pcTaskName, strlen(pcTaskName), 100);
    const char msg2[] = "\r\n";
    HAL_UART_Transmit(&huart1, (uint8_t *)msg2, sizeof(msg2) - 1, 100);
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
    }
}

/* ============================ 看门狗任务 ================================== */
/* 最低优先级周期喂狗：高优先级任务若长期不让出 CPU，本任务得不到调度，
 * IWDG 超时后复位，可捕获调度器停摆/死循环/硬件异常挂死。 */
static void vWatchdogTask(void *pvParameters)
{
    (void)pvParameters;
    for (;;)
    {
        bsp_iwdg_refresh();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* ============================ 任务创建（集中定义） ======================== */
typedef struct
{
    TaskFunction_t fn;
    const char    *name;
    uint16_t       stack_words;   /* 单位：字（4字节） */
    UBaseType_t    prio;
} app_task_def_t;

static const app_task_def_t s_task_table[] =
{
    /* fn            name       stack  prio */
    { vKeyTask,     "key",     512,   2 },   /* 需容纳 log_printf/vsnprintf */
    { vSensorTask,  "sensor",  512,   2 },
    { vCloudTask,   "cloud",  1024,   2 },   /* Step14：ESP8266 AT + 手搓 MQTT（USART6） */
    { vGuiTask,     "gui",    2048,   1 },   /* LVGL：调用链深 + 绘制局部量，8KB 栈 */
    { vWatchdogTask,"wdg",     256,   1 },   /* 1s 喂狗，IWDG 约 8s 超时 */
};

static TaskHandle_t s_task_handles[sizeof(s_task_table) / sizeof(s_task_table[0])];

void app_tasks_create(void)
{
    for (uint32_t i = 0; i < sizeof(s_task_table) / sizeof(s_task_table[0]); i++)
    {
        BaseType_t r = xTaskCreate(s_task_table[i].fn, s_task_table[i].name,
                                   s_task_table[i].stack_words, NULL,
                                   s_task_table[i].prio, &s_task_handles[i]);
        configASSERT(r == pdPASS);
    }
}

void app_tasks_log_mem(void)
{
    UBaseType_t i;

    log_printf("[MEM] FreeRTOS heap free=%lu min=%lu\r\n",
               (unsigned long)xPortGetFreeHeapSize(),
               (unsigned long)xPortGetMinimumEverFreeHeapSize());

    for (i = 0; i < (UBaseType_t)(sizeof(s_task_table) / sizeof(s_task_table[0])); i++)
    {
        if (s_task_handles[i] != NULL)
        {
            log_printf("[MEM] %-6s stack_free=%lu words\r\n",
                       s_task_table[i].name,
                       (unsigned long)uxTaskGetStackHighWaterMark(s_task_handles[i]));
        }
    }

    /* LVGL 堆非线程安全，交由 GUI 任务读取，禁止在此处直接调 lv_mem_monitor */
    s_gui_mem_req = 1u;
}
