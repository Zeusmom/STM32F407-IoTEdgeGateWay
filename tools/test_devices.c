/**
  ******************************************************************************
  * @file    test_devices.c
  * @brief   采样快照、任务签到和设备控制的主机测试
  *
  *  - 使用可控节拍覆盖启动宽限、运行超时、计数回绕和多读者漏帧统计。
  *  - 用变量模拟引脚，检查短鸣、报警抢占、静音、恢复和阈值互锁。
  ******************************************************************************
  */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef uint32_t TickType_t;
static TickType_t tick;
static uint8_t led, beep;
#define xTaskGetTickCount() tick
#define pdMS_TO_TICKS(n) (n)
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
#define LED0_IS_ON() led
#define LED0_TOGGLE() (led = !led)
#define LED0_ON() (led = 1)
#define LED0_OFF() (led = 0)
#define BEEP_IS_ON() beep
#define BEEP_ON() (beep = 1)
#define BEEP_OFF() (beep = 0)

#include "app_msg.c"
#include "app_health.c"
#include "device_control.c"
#include "alarm_service.c"

static void test_health(void)
{
    tick = 14999u;
    assert(!app_health_stalled());
    ++tick;
    assert(app_health_stalled() == 15u);
    tick = UINT32_MAX - 1000u;
    for (unsigned i = 0; i < APP_HEALTH_COUNT; ++i) app_health_beat(i);
    tick += 2999u;
    assert(!app_health_stalled());
    app_health_beat(APP_HEALTH_SENSOR);
    app_health_beat(APP_HEALTH_GUI);
    app_health_beat(APP_HEALTH_KEY);
    ++tick;
    assert(app_health_stalled() == (1u << APP_HEALTH_NETWORK));
    app_health_beat(APP_HEALTH_NETWORK);
    assert(!app_health_stalled());
}

static void test_snapshot(void)
{
    uint32_t gui = 0u, net = 0u, lost;
    sensor_msg_t msg;
    assert(!app_sensor_fetch_latest(&msg, &gui, NULL));
    app_sensor_publish(&(sensor_msg_t){.seq = 1, .temp_x10 = -5});
    assert(app_sensor_fetch_latest(&msg, &gui, &lost) && !lost && msg.temp_x10 == -5);
    assert(!app_sensor_fetch_latest(&msg, &gui, NULL));
    app_sensor_publish(&(sensor_msg_t){.seq = 2});
    assert(app_sensor_fetch_latest(&msg, &net, &lost) && lost == 1 && net == 2);
    assert(app_sensor_fetch_latest(&msg, &gui, &lost) && !lost && gui == 2);
    gui = UINT32_MAX;
    app_sensor_publish(&(sensor_msg_t){.seq = 0});
    assert(app_sensor_fetch_latest(&msg, &gui, &lost) && !lost && !gui);
}

static void advance(uint32_t ms)
{
    tick += ms;
    device_control_step();
}

static void test_control(void)
{
    tick = UINT32_MAX - 100u;
    device_led_set(1u);
    device_led_toggle();
    assert(!device_led_on());
    assert(device_beep_test(1u));
    advance(199);
    assert(beep);
    advance(1);
    assert(!beep);
    device_beep_toggle();
    assert(device_beep_test(1u));
    advance(250);
    assert(beep);
    device_beep_toggle();
    assert(!beep);

    sensor_msg_t msg = {.valid = 1, .temp_x10 = 500, .lux_valid = 1, .lux = 2000};
    alarm_update(&msg);
    assert(!beep && !alarm_mute());
    device_beep_test(1u);
    advance(150);
    msg.temp_x10 = -5;
    alarm_update(&msg);
    advance(50);
    assert(beep && !device_beep_test(0u));
    assert(alarm_status(ALARM_CH_TEMP).bad_mask == 1u);
    advance(150);
    assert(!beep);
    alarm_update(&msg);
    advance(799);
    assert(!beep);
    advance(1);
    assert(beep && alarm_mute() && !beep);
    assert(!device_beep_test(1u));
    msg.lux = 2001;
    msg.valid = 0;
    alarm_update(&msg);
    assert(alarm_status(ALARM_CH_LUX).bad_mask == 4u && !beep);
    msg.lux = 10;
    alarm_update(&msg);
    assert(!alarm_status(ALARM_CH_LUX).muted);
    assert(alarm_set_limit(ALARM_CH_LUX, 1, 9) == 9 && beep);
    assert(alarm_set_limit(ALARM_CH_LUX, 0, 20) == 9);
    msg.lux_valid = 0;
    alarm_update(&msg);
    assert(!beep && !alarm_status(ALARM_CH_LUX).bad_mask);
}

int main(void)
{
    test_health();
    test_snapshot();
    test_control();
    puts("PASS: task health, tick wrap, snapshots, alarm priority and mute");
    return 0;
}
