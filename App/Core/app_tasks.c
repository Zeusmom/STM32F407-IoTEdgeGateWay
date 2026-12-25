/**
  ******************************************************************************
  * @file    app_tasks.c
  * @brief   应用任务实现：vKeyTask（按键+心跳）、vSensorTask（多传感器采集）
  *
  *  任务/栈/优先级集中定义见文件末尾 app_tasks_create()，新增任务只改那里。
  ******************************************************************************
  */
#include "app_tasks.h"
#include "app_ota.h"
#include <stdio.h>
#include "bsp_gpio.h"
#include "bsp_uart.h"
#include "bsp_bh1750.h"
#include "bsp_aht20.h"
#include "bsp_bmp280.h"
#include "bsp_rs485.h"
#include "bsp_i2c_scan.h"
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
#include "app_config.h"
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

/* ====================== 任务探针（复位后定位卡死点） ====================== */
/* 计数器存放在 RTC 备份寄存器 BKP8R~BKP13R：IWDG/软件复位不清零（仅掉电丢）。
 * 每次上电打印一次上一轮的值再清零，用于回答"复位前哪个任务的循环停止推进了"。
 * PROBE_ENABLE=1 启用（排查复位/卡死时打开）；=0 全部编译为空操作。 */
#define PROBE_ENABLE   0

#define PROBE_SENSOR   8u
#define PROBE_GUI      10u
#define PROBE_KEY      11u
#define PROBE_WDG      12u
#define PROBE_STAGE    13u   /* 传感器任务阶段：1=扫描 2=初始化 3=存储 4=SRAM 5=主循环，
                              * 10~18=存储自检细分（JEDEC/擦除/写/读/AT24C02） */

#if PROBE_ENABLE
static volatile uint32_t *probe_reg(uint32_t idx)
{
    return (volatile uint32_t *)(RTC_BASE + 0x50u + (idx * 4u));
}

void probe_inc(uint32_t idx)
{
    *probe_reg(idx) = (*probe_reg(idx) + 1u) & 0xFFFFFu;
}

void probe_set(uint32_t idx, uint32_t v)
{
    *probe_reg(idx) = v & 0xFFFFFu;
}

static void probe_report(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    log_printf("[PROBE] sensor=%lu cloud=%lu gui=%lu key=%lu wdg=%lu stage=%lu\r\n",
               (unsigned long)*probe_reg(PROBE_SENSOR),
               (unsigned long)*probe_reg(9u),
               (unsigned long)*probe_reg(PROBE_GUI),
               (unsigned long)*probe_reg(PROBE_KEY),
               (unsigned long)*probe_reg(PROBE_WDG),
               (unsigned long)*probe_reg(PROBE_STAGE));
    for (uint32_t i = 8u; i <= 13u; i++)
    {
        probe_set(i, 0u);
    }
}
#else
void probe_inc(uint32_t idx)          { (void)idx; }
void probe_set(uint32_t idx, uint32_t v) { (void)idx; (void)v; }
static void probe_report(void)         { }
#endif

/* ============================ 日志策略（调试降噪） ======================== */
/* 周期性日志改为"状态变化立即打印 + 相同状态按间隔提醒"，避免刷屏淹没调试信息 */
#define LOG_HEARTBEAT_SEC    10u   /* 心跳间隔秒数（排查期间临时调小；稳定后改回 10）；0=关闭 */
#define LOG_TOUCH_ECHO       1     /* 触摸坐标回显；0=静默（校准提示不受影响） */
#define GUI_BOOT_LOG         0     /* GUI 启动四步插桩日志；定位问题时改 1 */

/* ====================== 传感器数据源选择（Step12） ======================== */
/* 1=模拟温湿度（60s 缓变；仅用于无传感器时验证上屏/上行闭环）
 * 0=真实采样：温湿度来自 AHT20（I2C1 0x38，DHT11 已于 Step33 移除）；
 *   需退回仿真时改回 1 重编译 */
#define SENSOR_SIMULATE      0

/* ====================== 传感器使能开关（逐个排查用） ====================== */
/* 1=启用该传感器，0=完全跳过（不初始化、不读取、不打印）。
 * 未启用的通道在云端上报为 null、界面显示 ---，不影响其它通道。 */
#define SENSOR_EN_BH1750     1
#define SENSOR_EN_AHT20      1
#define SENSOR_EN_BMP280     1
/* 以太网启用后 PA2(MDIO) 被占，板载 MAX485 的 USART2 不可用；
 * 待外接 MAX485 模块并改到 UART4(PC10/PC11) 后再置 1。 */
#if APP_NET_ETH
#define SENSOR_EN_RS485      0
#else
#define SENSOR_EN_RS485      1   /* KTH2-R Modbus RTU（USART2 + PG6 方向控制） */
#endif

/* ====================== 采样节拍（Step35 提速） ========================== */
/* AHT20 转换固定 80ms，是单拍硬下限；其它通道塞进该窗口后单拍约 85ms。
 * 500ms 周期留足余量（RS485 连续超时重试最坏 ~450ms 仍在周期内）。 */
#define SENSOR_PERIOD_MS     500u
#define AHT20_CONV_MS        80u

/* 上电存储自检（W25Q128 擦写读 + AT24C02 写读）。纯诊断用途，置 0 可跳过 */
#define STORAGE_SELFTEST_EN  1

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
        probe_inc(PROBE_KEY);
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
            log_printf("[HEARTBEAT] up=%lu s, tim7_tick=%lu, tick=%lu, wdg_feed=%lu\r\n",
                       (unsigned long)(now / 1000),
                       (unsigned long)g_tim7_1ms,
                       (unsigned long)now,
                       (unsigned long)bsp_iwdg_feed_count());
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
    probe_set(PROBE_STAGE, 10u);          /* 10=读 JEDEC 前 */
    uint8_t ret = w25_read_jedec_id(id);
    probe_set(PROBE_STAGE, 11u);          /* 11=已读 JEDEC */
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

        probe_set(PROBE_STAGE, 12u);      /* 12=擦除前 */
        uint8_t err = w25_erase_sector(0);
        probe_set(PROBE_STAGE, 13u);      /* 13=擦除后，写入前 */
        if (err == W25_OK) { err = w25_write(0, wbuf, sizeof(wbuf)); }
        probe_set(PROBE_STAGE, 14u);      /* 14=写入后，读取前 */
        if (err == W25_OK) { err = w25_read(0, rbuf, sizeof(rbuf)); }
        probe_set(PROBE_STAGE, 15u);      /* 15=读取后 */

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
    probe_set(PROBE_STAGE, 16u);          /* 16=AT24C02 写入前 */
    uint8_t ret2 = at24c02_write(0x00, aw, sizeof(aw));
    probe_set(PROBE_STAGE, 17u);          /* 17=AT24C02 写入后 */

    if (ret2 == AT24C02_OK)
    {
        ret2 = at24c02_read(0x00, ar, sizeof(ar));
        probe_set(PROBE_STAGE, 18u);      /* 18=AT24C02 读取后 */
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
    static char json[APP_PACK_JSON_SIZE];   /* 封包输出缓冲（静态，不占栈） */

    /* 上电先扫一次 I2C 总线：全 NACK=总线级故障，部分 ACK=个别器件问题 */
    probe_set(PROBE_STAGE, 1u);
    (void)bsp_i2c_scan();
    probe_set(PROBE_STAGE, 2u);

#if SENSOR_EN_BH1750
    if (bh1750_init() != 0)
    {
        log_printf("[BH1750] init failed, check PB6/PB7 wiring\r\n");
    }
#endif
#if SENSOR_EN_AHT20
    if (aht20_init() != 0)
    {
        log_printf("[AHT20] init failed, check PB6/PB7 wiring\r\n");
    }
#endif
#if SENSOR_EN_BMP280
    {
        int bmp_ret = bmp280_init();
        if (bmp_ret != 0)
        {
            if (bmp280_chip_id() == 0u)
            {
                log_printf("[BMP280] no ack on 0x76/0x77 (check VCC=3.3V, SCL/SDA, CSB->VCC)\r\n");
            }
            else
            {
                log_printf("[BMP280] wrong chip id=0x%02X (expect 0x58/0x60)\r\n",
                           (unsigned)bmp280_chip_id());
            }
        }
    }
#endif
#if SENSOR_EN_RS485
    /* P15 必须装 1-2/3-4 跳线帽，变送器 A/B 与 P4 对应；首次通信失败先查共地与 A/B 极性 */
    (void)rs485_init(RS485_BAUD);
    log_printf("[RS485] Modbus RTU master ready (USART2 9600 8N1, addr=%u)\r\n",
               (unsigned)RS485_ADDR);
#endif
    probe_set(PROBE_STAGE, 3u);
    app_pack_init();   /* Step15：cJSON 钩子挂 FreeRTOS 堆 */

    probe_set(PROBE_STAGE, 4u);
#if STORAGE_SELFTEST_EN
    storage_selftest();   /* Step7：W25Q128 + AT24C02 自检（一次性） */
#endif

    /* Step10：外部 SRAM 1MB 走马灯自检（一次性，~1.2s；结束前 GUI 禁用 SRAM） */
    probe_set(PROBE_STAGE, 5u);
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
        probe_inc(PROBE_SENSOR);
        uint32_t t_cycle_ms = (uint32_t)xTaskGetTickCount();
#if SENSOR_SIMULATE
        memset(&msg, 0, sizeof(msg));
        msg.seq     = ++s_sensor_seq;
        msg.tick_ms = (uint32_t)xTaskGetTickCount();
        sensor_simulate(&msg);
#else
        memset(&msg, 0, sizeof(msg));
        msg.seq     = ++s_sensor_seq;
        msg.tick_ms = (uint32_t)xTaskGetTickCount();
#endif

        /* 采集顺序（Step35）：先触发 AHT20，把 80ms 转换窗口用来采其它通道，
         * 窗口末尾再读 AHT20 结果，单拍从 ~105ms 降到 ~85ms。 */
        int      aht_ret = -1;
        uint32_t t_aht_ms = 0u;
#if SENSOR_EN_AHT20
        aht_ret  = aht20_trigger();                    /* 先触发，稍后取结果 */
        t_aht_ms = (uint32_t)xTaskGetTickCount();
#endif
#if SENSOR_EN_BH1750
        msg.lux_valid = (uint8_t)(bh1750_read(&msg.lux) == 0);
#endif

        /* 气压：Normal 模式，读取零等待 */
        int16_t  bmp_t = 0;
        uint32_t press_pa = 0u;
#if SENSOR_EN_BMP280
        msg.press_valid = (uint8_t)(bmp280_read(&press_pa, &bmp_t) == 0);
        if (msg.press_valid)
        {
            msg.press_pa = press_pa;
        }
#endif

#if SENSOR_EN_RS485
        /* 外部温湿度：KTH2-R，03 读 0x0300/0x0301，失败按无效上报（不伪造 0） */
        {
            int16_t  rs_t = 0;
            uint16_t rs_h = 0;
            int      rs_ret = -2;

            for (uint8_t attempt = 0u; attempt <= RS485_RETRY; attempt++)
            {
                rs_ret = rs485_read_th(RS485_ADDR, &rs_t, &rs_h, RS485_TIMEOUT_MS);
                if (rs_ret == 0)
                {
                    break;
                }
            }

            msg.rs_valid = (uint8_t)(rs_ret == 0);
            if (msg.rs_valid)
            {
                msg.rs_temp_x10 = rs_t;
                msg.rs_humi_x10 = rs_h;
            }

            /* 状态或数值变化才打印，避免 2s 一条刷屏 */
            static uint8_t  last_rs_ok = 0xFFu;
            static int16_t  last_rs_t  = 0x7FFF;
            static uint16_t last_rs_h  = 0xFFFF;

            if ((msg.rs_valid != last_rs_ok) ||
                (msg.rs_valid && (rs_t != last_rs_t || rs_h != last_rs_h)))
            {
                last_rs_ok = msg.rs_valid;
                if (msg.rs_valid)
                {
                    int16_t     rt = rs_t;
                    const char *sg = (rt < 0) ? "-" : "";
                    if (rt < 0) { rt = (int16_t)(-rt); }
                    last_rs_t = rs_t;
                    last_rs_h = rs_h;
                    log_printf("[RS485] temp=%s%d.%d C, humi=%u.%u %%RH\r\n",
                               sg, rt / 10, rt % 10,
                               (unsigned)(rs_h / 10u), (unsigned)(rs_h % 10u));
                }
                else if (rs_ret == -2)
                {
                    log_printf("[RS485] timeout: check P15(1-2/3-4), A/B polarity, 12V & GND\r\n");
                }
                else if (rs_ret == -4)
                {
                    log_printf("[RS485] crc mismatch (check 9600 8N1 / bus interference)\r\n");
                }
                else if (rs_ret == -5)
                {
                    log_printf("[RS485] slave exception (check addr=%u)\r\n",
                               (unsigned)RS485_ADDR);
                }
                else
                {
                    log_printf("[RS485] read failed (%d)\r\n", rs_ret);
                }
            }
        }
#endif

        /* 温湿度：AHT20 为唯一数据源。此处只补足 80ms 转换窗口的剩余时间，
         * CRC8 校验通过（aht_ret==0）才置 valid；失败则本拍温湿度无效 */
        int16_t  aht_t = 0;
        uint16_t aht_h = 0;
        if (aht_ret == 0)
        {
            uint32_t elapsed_ms = (uint32_t)((xTaskGetTickCount() - t_aht_ms) * portTICK_PERIOD_MS);
            if (elapsed_ms < AHT20_CONV_MS)
            {
                vTaskDelay(pdMS_TO_TICKS(AHT20_CONV_MS - elapsed_ms));
            }
            aht_ret = aht20_read(&aht_t, &aht_h);
        }
        if (aht_ret == 0)
        {
            msg.valid    = 1u;
            msg.temp_int = (int16_t)(aht_t / 10);
            msg.temp_dec = (uint8_t)((aht_t % 10 < 0) ? -(aht_t % 10) : (aht_t % 10));
            msg.humi_int = (int16_t)(aht_h / 10);
            msg.humi_dec = (uint8_t)(aht_h % 10);
        }

        /* 发布最新快照：gui/net 各自独立跟踪序号取数（互不抢消息） */
        app_sensor_publish(&msg);

        /* Step15：JSON 封包 + 回读自检（payload 即将来 MQTT 上报原文） */
        int jlen = app_pack_sensor_json(&msg, json, sizeof(json));
        if (jlen > 0 && app_pack_validate(json) == 0)
        {
            /* 500ms 节拍下不再每拍打印，改为每 10 拍一条（5s）；失败始终打印 */
            static uint32_t pack_cnt = 0u;
            if ((++pack_cnt % 10u) == 0u)
            {
                log_printf("[PACK] %s\r\n", json);
            }
        }
        else
        {
            log_printf("[PACK] build/validate FAILED (len=%d)\r\n", jlen);
        }

        /* 光照：数值变化才打印，避免 2s 一条刷屏。 */
        {
#if SENSOR_EN_BH1750
            static uint16_t last_lux = 0xFFFFu;
#endif
#if SENSOR_EN_BH1750
            if (msg.lux_valid && (msg.lux != last_lux))
            {
                last_lux = msg.lux;
                log_printf("[BH1750] %u lx\r\n", (unsigned)msg.lux);
            }
#endif
        }

        /* 温湿度（AHT20）/ 气压（BMP280）：数值变化才打印 */
        {
            static int16_t  last_at = 0x7FFF;
            static uint16_t last_ah = 0xFFFF;
            static uint32_t last_pa = 0u;
            static int      last_aht_ret = 0x7FFF;
            static uint8_t  last_bmp_ok = 0xFFu;

#if SENSOR_EN_AHT20
            if ((aht_ret != last_aht_ret) ||
                (aht_ret == 0 && (aht_t != last_at || aht_h != last_ah)))
            {
                last_aht_ret = aht_ret;
                if (aht_ret == 0)
                {
                    int16_t  at   = aht_t;
                    const char *sg = (at < 0) ? "-" : "";
                    if (at < 0) { at = (int16_t)(-at); }
                    last_at = aht_t;
                    last_ah = aht_h;
                    log_printf("[AHT20] temp=%s%d.%d C, humi=%d.%d %%RH\r\n",
                               sg, at / 10, at % 10, aht_h / 10, aht_h % 10);
                }
                else if (aht_ret == -2)
                {
                    log_printf("[AHT20] crc error, frame dropped\r\n");
                }
                else
                {
                    log_printf("[AHT20] no response, check PB6/PB7\r\n");
                }
            }
#endif

#if SENSOR_EN_BMP280
            if ((msg.press_valid != last_bmp_ok) || (msg.press_valid && (msg.press_pa != last_pa)))
            {
                last_bmp_ok = msg.press_valid;
                if (msg.press_valid)
                {
                    int16_t bt = bmp_t;
                    const char *sg = (bt < 0) ? "-" : "";
                    if (bt < 0) { bt = (int16_t)(-bt); }
                    last_pa = msg.press_pa;
                    log_printf("[BMP280] %lu.%lu hPa, t=%s%d.%d C\r\n",
                               (unsigned long)(msg.press_pa / 100u),
                               (unsigned long)((msg.press_pa / 10u) % 10u),
                               sg, bt / 10, bt % 10);
                }
                else
                {
                    log_printf("[BMP280] read failed\r\n");
                }
            }
#endif
        }

        /* 周期统计 + 按固定节拍补足等待：period - 本拍耗时（最坏情况保底 1 tick） */
        {
            uint32_t cycle_ms = (uint32_t)((xTaskGetTickCount() - t_cycle_ms) * portTICK_PERIOD_MS);
            static uint32_t cycle_cnt = 0u;

            if ((++cycle_cnt % 10u) == 0u)
            {
                log_printf("[SENSOR] cycle=%lu ms (period=%u ms)\r\n",
                           (unsigned long)cycle_ms, (unsigned)SENSOR_PERIOD_MS);
            }
            vTaskDelay(pdMS_TO_TICKS((cycle_ms < SENSOR_PERIOD_MS)
                                     ? (SENSOR_PERIOD_MS - cycle_ms) : 1u));
        }
    }
}

/* ============================ GUI 任务（Step11） ========================== */
/* 由任意任务登记，GUI 任务在下一轮统一读取 LVGL 内存状态；重复请求可合并 */
static volatile uint8_t s_gui_mem_req;
static uint32_t lv_total, lv_free, lv_tick;
static const char *reset_cause = "unknown";

static void gui_process_mem_request(void)
{
    lv_mem_monitor_t mon;

    uint8_t requested = s_gui_mem_req;
    uint32_t now = xTaskGetTickCount();
    if (!requested && lv_total && now - lv_tick < pdMS_TO_TICKS(5000)) return;
    s_gui_mem_req = 0u;

    lv_mem_monitor(&mon);
    taskENTER_CRITICAL();
    lv_total = mon.total_size;
    lv_free = mon.free_size;
    lv_tick = now;
    taskEXIT_CRITICAL();
    if (!requested) return;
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
        probe_inc(PROBE_GUI);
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
            /* 温湿度变化才刷新；AHT20 失效不影响光照/气压更新 */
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
            static uint16_t last_lux = 0xFFFFu;
            static uint8_t  last_lux_valid = 0xFFu;
            if (last.lux != last_lux || last.lux_valid != last_lux_valid)
            {
                last_lux = last.lux;
                last_lux_valid = last.lux_valid;
                gui_home_update_lux(last.lux, last.lux_valid);
            }
        }
        {
            static uint32_t last_pa = 0u;
            static uint8_t  last_pa_valid = 0xFFu;
            if (last.press_pa != last_pa || last.press_valid != last_pa_valid)
            {
                last_pa = last.press_pa;
                last_pa_valid = last.press_valid;
                gui_home_update_press(last.press_pa, last.press_valid);
            }
        }
        {
            static int16_t  last_rt = 0x7FFF;
            static uint16_t last_rh = 0xFFFF;
            static uint8_t  last_rv = 0xFFu;
            if (last.rs_temp_x10 != last_rt || last.rs_humi_x10 != last_rh ||
                last.rs_valid != last_rv)
            {
                last_rt = last.rs_temp_x10;
                last_rh = last.rs_humi_x10;
                last_rv = last.rs_valid;
                gui_home_update_rs485(last.rs_temp_x10, last.rs_humi_x10, last.rs_valid);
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
        probe_inc(PROBE_WDG);
        if (app_ota_trial_expired()) NVIC_SystemReset();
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

/* 返回 JSON 成员列表。只在 GUI 任务中遍历 LVGL 分配器。 */
int app_tasks_diag_json(char *buf, size_t cap)
{
    taskENTER_CRITICAL();
    unsigned total = lv_total, free_bytes = lv_free;
    uint32_t tick = lv_tick;
    taskEXIT_CRITICAL();
    if (xTaskGetTickCount() - tick > pdMS_TO_TICKS(15000)) total = free_bytes = 0;
    int n = snprintf(buf, cap, "\"reset\":\"%s\",\"heap_total\":%u,\"heap_free\":%u,"
                     "\"heap_min\":%u,\"lv_total\":%u,\"lv_free\":%u,\"stack_words\":{",
                     reset_cause, (unsigned)configTOTAL_HEAP_SIZE, (unsigned)xPortGetFreeHeapSize(),
                     (unsigned)xPortGetMinimumEverFreeHeapSize(), total, free_bytes);
    if (n <= 0 || (size_t)n >= cap) return -1;
    for (unsigned i = 0; i < sizeof(s_task_table)/sizeof(s_task_table[0]); ++i)
    {
        if (!s_task_handles[i]) return -1;
        int len = snprintf(buf+n, cap-n, "%s\"%s\":%u", i ? "," : "", s_task_table[i].name,
                           (unsigned)uxTaskGetStackHighWaterMark(s_task_handles[i]));
        if (len <= 0 || (size_t)len >= cap-n) return -1;
        n += len;
    }
    if ((size_t)n + 2 > cap) return -1;
    buf[n++] = '}';
    buf[n] = 0;
    return n;
}

/* 复位原因诊断：区分看门狗 / 掉电 / 软件复位，复位标志读后必须清零，
 * 否则下次上电仍会显示上一次的原因 */
static void log_reset_cause(void)
{
    uint32_t csr = RCC->CSR;
    const char *cause;

    if ((csr & RCC_CSR_IWDGRSTF) != 0u)       { cause = "IWDG watchdog"; }
    else if ((csr & RCC_CSR_WWDGRSTF) != 0u)  { cause = "WWDG watchdog"; }
    else if ((csr & RCC_CSR_SFTRSTF) != 0u)   { cause = "software"; }
    else if ((csr & RCC_CSR_PORRSTF) != 0u)   { cause = "power-on"; }
    else if ((csr & RCC_CSR_BORRSTF) != 0u)   { cause = "brownout"; }
    else if ((csr & RCC_CSR_PINRSTF) != 0u)   { cause = "NRST pin"; }
    else                                      { cause = "unknown"; }

    log_printf("[RST] cause=%s (csr=0x%08lX)\r\n", cause, (unsigned long)csr);
    reset_cause = cause;
    __HAL_RCC_CLEAR_RESET_FLAGS();
}


void app_tasks_create(void)
{
    log_reset_cause();
    probe_report();
    app_cloud_cfg_init();   /* 读 AT24C02：云端档位 + 上报周期（须在 GUI 建页前完成） */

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
