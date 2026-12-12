/**
  ******************************************************************************
  * @file    bsp_gpio.h
  * @brief   板级 GPIO 驱动封装：LED0~2 / KEY0~3 / BEEP
  *          对应 STM32F407ZGT6 开发板原理图
  *
  *  硬件说明：
  *   - LED0/LED1/LED2 = PE3/PE4/PG9，共阳接 3.3V，低电平点亮
  *   - 蜂鸣器 BEED    = PG7，经 S8050 三极管驱动，高电平响
  *   - 按键 KEY0~KEY3 = PF9/PF8/PF7/PF6，按下为低电平（上拉输入）
  *   - 按键丝印与引脚对应关系：KEY0=PF9、KEY1=PF8、KEY2=PF7、KEY3=PF6（易反，以实测为准）
  *   - 中间键 = RESET，由硬件复位，软件不处理
  ******************************************************************************
  */
#ifndef BSP_GPIO_H
#define BSP_GPIO_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/* ============================ LED（低电平亮） ============================ */
#define LED0_ON()        HAL_GPIO_WritePin(LED0_GPIO_Port, LED0_Pin, GPIO_PIN_RESET)
#define LED0_OFF()       HAL_GPIO_WritePin(LED0_GPIO_Port, LED0_Pin, GPIO_PIN_SET)
#define LED0_TOGGLE()    HAL_GPIO_TogglePin(LED0_GPIO_Port, LED0_Pin)

#define LED1_ON()        HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, GPIO_PIN_RESET)
#define LED1_OFF()       HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, GPIO_PIN_SET)
#define LED1_TOGGLE()    HAL_GPIO_TogglePin(LED1_GPIO_Port, LED1_Pin)

#define LED2_ON()        HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, GPIO_PIN_RESET)
#define LED2_OFF()       HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, GPIO_PIN_SET)
#define LED2_TOGGLE()    HAL_GPIO_TogglePin(LED2_GPIO_Port, LED2_Pin)

/* ============================ 蜂鸣器（高电平响） ========================= */
#define BEEP_ON()        HAL_GPIO_WritePin(BEED_GPIO_Port, BEED_Pin, GPIO_PIN_SET)
#define BEEP_OFF()       HAL_GPIO_WritePin(BEED_GPIO_Port, BEED_Pin, GPIO_PIN_RESET)
#define BEEP_TOGGLE()    HAL_GPIO_TogglePin(BEED_GPIO_Port, BEED_Pin)

/* 从输出寄存器读取真实状态，KEY、云端和 GUI 操作后保持一致 */
#define LED0_IS_ON()     ((LED0_GPIO_Port->ODR & LED0_Pin) == 0u)
#define BEEP_IS_ON()     ((BEED_GPIO_Port->ODR & BEED_Pin) != 0u)

/* ============================ 按键（按下为低） =========================== */
#define KEY0_DOWN()      (HAL_GPIO_ReadPin(KEY0_GPIO_Port, KEY0_Pin) == GPIO_PIN_RESET)  /* PF9 */
#define KEY1_DOWN()      (HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin) == GPIO_PIN_RESET)  /* PF8 */
#define KEY2_DOWN()      (HAL_GPIO_ReadPin(KEY2_GPIO_Port, KEY2_Pin) == GPIO_PIN_RESET)  /* PF7 */
#define KEY3_DOWN()      (HAL_GPIO_ReadPin(KEY3_GPIO_Port, KEY3_Pin) == GPIO_PIN_RESET)  /* PF6 */

/* 按键事件编号（key_scan 返回值） */
typedef enum
{
    KEY_NONE = 0,
    KEY0_EVENT = 1,   /* KEY0 按下并松开（单击） */
    KEY1_EVENT = 2,
    KEY2_EVENT = 3,
    KEY3_EVENT = 4,
} key_event_t;

/* 函数接口 */
void bsp_gpio_init_check(void);        /* 上电默认电平检查（LED 全灭、蜂鸣器关） */
key_event_t key_scan(void);            /* 非阻塞扫描，10ms 周期调用一次，返回单击事件 */

#ifdef __cplusplus
}
#endif

#endif /* BSP_GPIO_H */
