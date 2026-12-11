/**
  ******************************************************************************
  * @file    bsp_gpio.c
  * @brief   板级 GPIO 驱动实现：LED/KEY/BEEP
  *
  *  引脚初始化由 CubeMX 在 MX_GPIO_Init() 中完成（User Label 已配置），
  *  本文件只提供运行时封装与按键扫描。
  *
  *  key_scan 用法：由 FreeRTOS 任务以 10ms 固定周期调用（vTaskDelay(10)），
  *  内部状态机完成消抖，按下产生一次事件、松开后才允许下一次事件。
  ******************************************************************************
  */
#include "bsp_gpio.h"

/* ------------------------- 上电默认电平检查 ------------------------------
 * LED 低电平亮 → 全部写 1（灭）；蜂鸣器高电平响 → 写 0（关）。
 * GPIO 初始化已在 MX_GPIO_Init() 完成，这里只兜底强制安全电平。
 * ------------------------------------------------------------------------ */
void bsp_gpio_init_check(void)
{
    LED0_OFF();
    LED1_OFF();
    LED2_OFF();
    BEEP_OFF();
}

/* ------------------------- 非阻塞按键扫描 -------------------------------
 * 10ms 周期调用。状态机：
 *   IDLE  → 检测到低电平 → DEBOUNCE（记下按键号）
 *   DEBOUNCE → 下次调用仍为低 → PRESSED（等待松开）
 *           → 已回高 → 抖动，回 IDLE
 *   PRESSED → 检测到回高 → RELEASE（再确认一次松开）→ 返回单击事件，回 IDLE
 * ------------------------------------------------------------------------ */
typedef enum
{
    KS_IDLE = 0,
    KS_DEBOUNCE,
    KS_PRESSED,
    KS_RELEASE,
} key_state_t;

key_event_t key_scan(void)
{
    static key_state_t state = KS_IDLE;
    static uint8_t key_no = 0;              /* 1~4 对应 KEY0~KEY3 */
    key_event_t event = KEY_NONE;

    /* 读当前按下状态：bit0=KEY0 ... bit3=KEY3（同时按下取先检测到的） */
    uint8_t now = 0;
    if (KEY0_DOWN()) { now = 1; }
    else if (KEY1_DOWN()) { now = 2; }
    else if (KEY2_DOWN()) { now = 3; }
    else if (KEY3_DOWN()) { now = 4; }

    switch (state)
    {
        case KS_IDLE:
            if (now != 0)
            {
                key_no = now;
                state = KS_DEBOUNCE;        /* 首次检测到按下，等下次调用确认 */
            }
            break;

        case KS_DEBOUNCE:
            if (now == key_no)
            {
                state = KS_PRESSED;         /* 两次采样均为低 → 确认按下（约20ms消抖） */
            }
            else
            {
                state = KS_IDLE;            /* 抖动或干扰，丢弃 */
            }
            break;

        case KS_PRESSED:
            if (now == 0)
            {
                state = KS_RELEASE;         /* 已回高，等再次确认 */
            }
            break;

        case KS_RELEASE:
            if (now == 0)
            {
                state = KS_IDLE;
                event = (key_event_t)key_no; /* 松开确认 → 返回单击事件 */
            }
            else
            {
                state = KS_PRESSED;         /* 又按下（长按），继续等松开 */
            }
            break;

        default:
            state = KS_IDLE;
            break;
    }

    return event;
}
