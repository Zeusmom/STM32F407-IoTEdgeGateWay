/**
  ******************************************************************************
  * @file    app_sensor_task.c
  * @brief   按固定节拍采集传感器并发布整帧快照
  *
  *  - 发起温湿度转换后读取其他通道，各设备分别记录有效性和失败次数。
  *  - 总线配置操作占用本轮外接采样时段，避免改址和普通轮询交错。
  *  - 目标周期为五百毫秒，超期后重新起算，避免连续补采。
  ******************************************************************************
  */
#include "app_tasks.h"
#include "app_health.h"
#include "app_probe.h"
#include "app_selftest.h"
#include "app_msg.h"
#include "alarm_service.h"
#include "app_config.h"
#include "bsp_log.h"
#include "FreeRTOS.h"
#include "task.h"

#define SENSOR_PERIOD_MS 500u

#if SENSOR_SIMULATE
/* 仿真构建不访问传感器总线，防止真实读数覆盖测试数据。 */
static void sample(sensor_msg_t *msg)
{
    uint32_t phase = (msg->tick_ms / 1000u) % 60u;
    msg->temp_x10 = (int16_t)(250u + phase);
    msg->humi_x10 = (uint16_t)(500u + phase);
    msg->valid = 1u;
}
#else
#include "bsp_aht20.h"
#include "bsp_bh1750.h"
#include "bsp_bmp280.h"
#include "bsp_i2c_scan.h"
#if SENSOR_EN_RS485
#include "bsp_rs485.h"
#include "command.h"

#include "rs485_poll.h"
#endif

typedef struct
{
    const char *name;
    int (*init)(void);
    TickType_t failed_at;
    uint8_t failures;
    uint8_t online;
    uint8_t probed;
} sensor_t;

static sensor_t s_aht = { .name = "AHT20", .init = aht20_init };
static sensor_t s_bh = { .name = "BH1750", .init = bh1750_init };
static sensor_t s_bmp = { .name = "BMP280", .init = bmp280_init };

static void probe_sensor(sensor_t *sensor)
{
    sensor->online = sensor->init() == 0;
    sensor->failures = 0u;
    sensor->failed_at = xTaskGetTickCount();
    if (sensor->online) LOG_INFO("[%s] ready\r\n", sensor->name);
    else if (!sensor->probed) LOG_WARN("[%s] offline\r\n", sensor->name);
    sensor->probed = 1u;
}

/* 连续失败才重新初始化；重探成功后等到下一拍再读，留出首次转换时间。 */
static uint8_t ready(sensor_t *sensor)
{
    if (sensor->online) return 1u;
    if (xTaskGetTickCount() - sensor->failed_at >= pdMS_TO_TICKS(5000u))
        probe_sensor(sensor);
    return 0u;
}

static void record_result(sensor_t *sensor, uint8_t valid)
{
    if (valid) sensor->failures = 0u;
    else if (++sensor->failures >= 3u)
    {
        sensor->online = 0u;
        sensor->failed_at = xTaskGetTickCount();
        LOG_WARN("[%s] offline\r\n", sensor->name);
    }
}

static void sample(sensor_msg_t *msg)
{
    /* 利用温湿度转换窗口采集其他通道，各通道独立标记本拍有效性。 */
    uint8_t read_aht = ready(&s_aht);
    int triggered = read_aht && aht20_trigger() == 0;
    TickType_t start = xTaskGetTickCount();
    if (ready(&s_bh))
    {
        msg->lux_valid = bh1750_read(&msg->lux) == 0;
        record_result(&s_bh, msg->lux_valid);
    }
    if (ready(&s_bmp))
    {
        int16_t temperature;
        msg->press_valid = bmp280_read(&msg->press_pa, &temperature) == 0;
        record_result(&s_bmp, msg->press_valid);
    }
#if SENSOR_EN_RS485
    /* 配置和轮询共用同一个收发缓冲区。本拍执行配置后，只发布已有统计，外接读数标为无效。 */
    rs_action_t action;
    int setup = command_rs_take(&action);
    if (setup) {
        const char *status = rs485_light_setup(action == RS_VERIFY, action == RS_WRITE);
        LOG_INFO("[485] setup: %s\r\n", status);
        command_rs_finish(status);
    }
    rs485_poll(msg, setup);
#endif
    if (triggered)
    {
        /* 多留一个时钟节拍，保证等待时间不少于 80 毫秒。 */
        xTaskDelayUntil(&start, pdMS_TO_TICKS(80u) + 1u);
        msg->valid = aht20_read(&msg->temp_x10, &msg->humi_x10) == 0;
    }
    if (read_aht) record_result(&s_aht, msg->valid);
}
#endif

void vSensorTask(void *argument)
{
    (void)argument;
#if !SENSOR_SIMULATE
    probe_set(PROBE_STAGE, 1u);
    (void)bsp_i2c_scan();
    probe_set(PROBE_STAGE, 2u);
    probe_sensor(&s_bh);
    probe_sensor(&s_aht);
    probe_sensor(&s_bmp);
    vTaskDelay(pdMS_TO_TICKS(180u));
#endif
    app_selftest_run();
    probe_set(PROBE_STAGE, 6u);
    uint32_t seq = 0u;
    TickType_t wake = xTaskGetTickCount();
    for (;;)
    {
        /* 每轮从零初始化快照，读取失败时不会沿用上一轮的有效标志或测量值。 */
        sensor_msg_t msg = { .seq = ++seq, .tick_ms = xTaskGetTickCount() };
        sample(&msg);
        alarm_update(&msg);
        app_sensor_publish(&msg);
        probe_inc(PROBE_SENSOR);
        app_health_beat(APP_HEALTH_SENSOR);

        /* 按绝对节拍采样；超期则重新起算，跳过积压的采样。 */
        if (xTaskDelayUntil(&wake, pdMS_TO_TICKS(SENSOR_PERIOD_MS)) == pdFALSE)
        {
            wake = xTaskGetTickCount();
            vTaskDelay(1u);
        }
    }
}
