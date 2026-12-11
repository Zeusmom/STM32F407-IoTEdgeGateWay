/**
  ******************************************************************************
  * @file    bsp_ultrasonic.h
  * @brief   HC-SR04：PB11 TRIG + PB10/TIM2_CH3 输入捕获
  *
  *  TIM2=1MHz，上升沿/下降沿分别读取 CCR3，距离 cm = 高电平 us / 58。
  *  Echo 为 5V 输出时，PB10 前必须使用 1k/2k 分压到不超过 3.3V。
  ******************************************************************************
  */
#ifndef BSP_ULTRASONIC_H
#define BSP_ULTRASONIC_H

#include <stdint.h>

/* 启动 TIM2_CH3 输入捕获；TRIG 的 10us 延时使用 DWT，但不用于测距计时 */
void ultrasonic_init(void);

/* 启动一次测距。0=已触发；-1=上次测量仍在等待且未超时 */
int ultrasonic_start(void);

/* 读取本次结果：1=有效距离；0=未完成、超时或超出量程。out_cm 可空 */
uint8_t ultrasonic_get_cm(uint16_t *out_cm);

#endif /* BSP_ULTRASONIC_H */
