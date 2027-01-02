/**
  ******************************************************************************
  * @file    device_control.c
  * @brief   协调按键、界面和远程命令对指示灯与蜂鸣器的控制
  *
  *  - 蜂鸣器区分手动常响、短鸣测试、间歇报警和报警静音，报警优先。
  *  - 按键任务周期检查经过的时间，完成短鸣关断和报警节奏切换。
  ******************************************************************************
  */
#include "device_control.h"
#include "bsp_gpio.h"
#include "FreeRTOS.h"
#include "task.h"

/* 报警独占蜂鸣器，接管时取消手动常响和测试脉冲，解除后保持关闭。 */
typedef enum
{
    BEEP_IDLE,
    BEEP_MANUAL,
    BEEP_TEST,
    BEEP_ALARM,
    BEEP_MUTED
} beep_mode_t;

static beep_mode_t s_mode;
static TickType_t s_changed;

void device_led_set(uint8_t on)
{
    taskENTER_CRITICAL();
    if (on) LED0_ON(); else LED0_OFF();
    taskEXIT_CRITICAL();
}

void device_led_toggle(void)
{
    taskENTER_CRITICAL();
    LED0_TOGGLE();
    taskEXIT_CRITICAL();
}

uint8_t device_led_on(void)
{
    return LED0_IS_ON() ? 1u : 0u;
}

uint8_t device_beep_on(void)
{
    return BEEP_IS_ON() ? 1u : 0u;
}

static int alarm_owns_beep(void)
{
    /* 静音只关闭输出，报警仍占用蜂鸣器，普通测试请求不能打破静音。 */
    return s_mode == BEEP_ALARM || s_mode == BEEP_MUTED;
}

/* 状态与引脚在同一临界区更新，避免过期的关断动作覆盖新请求。 */
static void set_mode(beep_mode_t mode)
{
    s_mode = mode;
    s_changed = xTaskGetTickCount();
    if (mode == BEEP_IDLE || mode == BEEP_MUTED) BEEP_OFF();
    else BEEP_ON();
}

uint8_t device_beep_test(uint8_t on)
{
    taskENTER_CRITICAL();
    uint8_t accepted = !alarm_owns_beep();
    if (accepted && (!on || s_mode != BEEP_MANUAL))
        set_mode(on ? BEEP_TEST : BEEP_IDLE);
    taskEXIT_CRITICAL();
    return accepted;
}

void device_beep_toggle(void)
{
    taskENTER_CRITICAL();
    if (!alarm_owns_beep())
        set_mode(s_mode == BEEP_IDLE ? BEEP_MANUAL : BEEP_IDLE);
    taskEXIT_CRITICAL();
}

void device_alarm_set(uint8_t active, uint8_t muted)
{
    taskENTER_CRITICAL();
    if (active)
    {
        beep_mode_t next = muted ? BEEP_MUTED : BEEP_ALARM;
        /* 仅在模式变化时重置计时起点，持续越限的每次采样都不应重新触发第一声。 */
        if (next != s_mode) set_mode(next);
    }
    else if (alarm_owns_beep())
    {
        set_mode(BEEP_IDLE);
    }
    taskEXIT_CRITICAL();
}

void device_control_step(void)
{
    taskENTER_CRITICAL();
    TickType_t now = xTaskGetTickCount();
    TickType_t elapsed = now - s_changed;
    if (s_mode == BEEP_TEST && elapsed >= pdMS_TO_TICKS(200u))
    {
        set_mode(BEEP_IDLE);
    }
    else if (s_mode == BEEP_ALARM)
    {
        /* 从实际切换时间计时，调度延迟不会造成连续补响。 */
        uint8_t on = device_beep_on();
        if (elapsed >= pdMS_TO_TICKS(on ? 200u : 800u))
        {
            if (on) BEEP_OFF(); else BEEP_ON();
            s_changed = now;
        }
    }
    taskEXIT_CRITICAL();
}
