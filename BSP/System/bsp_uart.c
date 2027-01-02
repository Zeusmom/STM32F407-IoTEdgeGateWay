/**
  ******************************************************************************
  * @file    bsp_uart.c
  * @brief   调试串口的常规发送与故障现场输出
  *
  *  - 普通日志通过 USART1 限时发送，同时提供标准输出的单字符适配。
  *  - 故障时直接轮询发送寄存器，每个字符都有等待上限，无需调度器或系统节拍。
  ******************************************************************************
  */
#include "bsp_uart.h"
#include "main.h"

extern UART_HandleTypeDef huart1;

int bsp_uart_write(const char *data, uint16_t len)
{
    return HAL_UART_Transmit(&huart1, (const uint8_t *)data, len, 100u) == HAL_OK;
}

int __io_putchar(int ch)
{
    char c = (char)ch;
    return bsp_uart_write(&c, 1u) ? ch : -1;
}

void bsp_uart_fault_puts(const char *text)
{
    /* 故障可能早于串口初始化，也可能发生在节拍中断已停用时，等待上限使用循环次数。 */
    if (!(RCC->APB2ENR & RCC_APB2ENR_USART1EN)) return;
    while (*text)
    {
        uint32_t guard = 100000u;
        while (!(USART1->SR & USART_SR_TXE))
            if (--guard == 0u) return;
        USART1->DR = (uint8_t)*text++;
    }
}

void bsp_uart_fault_hex(uint32_t value)
{
    char text[9];
    text[8] = '\0';
    for (int i = 7; i >= 0; --i)
    {
        text[i] = "0123456789ABCDEF"[value & 15u];
        value >>= 4;
    }
    bsp_uart_fault_puts(text);
}
