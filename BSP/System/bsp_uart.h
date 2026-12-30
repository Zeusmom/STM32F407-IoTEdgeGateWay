#ifndef BSP_UART_H
#define BSP_UART_H

#include <stdint.h>

int __io_putchar(int ch);
int bsp_uart_write(const char *data, uint16_t len);
/* 仅供不可恢复的故障路径使用，不依赖调度器或 HAL 时基。 */
void bsp_uart_fault_puts(const char *text);
void bsp_uart_fault_hex(uint32_t value);

#endif
