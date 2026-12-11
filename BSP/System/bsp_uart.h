/**
  ******************************************************************************
  * @file    bsp_uart.h
  * @brief   串口日志输出封装（USART1，USB-TTL 调试口）
  *
  *  - __io_putchar  : 标准 printf 重定向（配合 Core/Src/syscalls.c 的 _write）
  *  - log_printf    : 任务安全的轻量日志接口（格式化后整包发送，避免逐字节 printf）
  *  - log_banner    : 上电 Banner
  *
  *  注意：浮点 %f 需在 CubeIDE 链接器 Misc 加 -u _printf_float，未加时
  *        请用 %d*1000 形式输出（本模块代码不依赖浮点重定向）。
  ******************************************************************************
  */
#ifndef BSP_UART_H
#define BSP_UART_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/* 每条日志自动带秒级时间戳前缀 "[   42] "，便于区分并发日志来源；0=关闭 */
#ifndef LOG_TIMESTAMP_ENABLE
#define LOG_TIMESTAMP_ENABLE   1
#endif

int  __io_putchar(int ch);                                  /* printf 重定向入口 */
void log_printf(const char *fmt, ...);                       /* 轻量格式化日志 */
void log_banner(void);                                       /* 上电 Banner */

#ifdef __cplusplus
}
#endif

#endif /* BSP_UART_H */
