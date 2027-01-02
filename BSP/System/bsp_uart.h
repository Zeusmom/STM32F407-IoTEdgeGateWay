/**
  ******************************************************************************
  * @file    bsp_uart.h
  * @brief   串口文本发送与故障寄存器打印接口
  *
  *  - 普通发送显式指定字节数，返回值表示本次发送是否成功。
  *  - 异常入口可直接输出以空字符结尾的文本或八位十六进制数。
  ******************************************************************************
  */
#ifndef BSP_UART_H
#define BSP_UART_H

#include <stdint.h>

int __io_putchar(int ch);
int bsp_uart_write(const char *data, uint16_t len);
/* 仅供不可恢复的故障路径使用，不依赖调度器或 HAL 时基。 */
void bsp_uart_fault_puts(const char *text);
void bsp_uart_fault_hex(uint32_t value);

#endif
