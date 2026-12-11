/**
  ******************************************************************************
  * @file    bsp_uart.c
  * @brief   串口日志输出实现（USART1 @115200，阻塞发送）
  *
  *  发送走 HAL_UART_Transmit 阻塞模式：
  *   - 日志只在任务上下文调用（当前仅 key 任务），115200 下每字符约 87us，
  *     一条 100 字节日志阻塞约 9ms，对 10ms 扫描周期任务可接受；
  *   - 后续如需低抖动日志可改为 DMA 或专用低优先级日志任务。
  ******************************************************************************
  */
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

extern UART_HandleTypeDef huart1;

/* ------------------- printf 重定向（syscalls.c _write 调用） -------------- */
int __io_putchar(int ch)
{
    uint8_t c = (uint8_t)ch;
    HAL_UART_Transmit(&huart1, &c, 1, 10);   /* 超时 10ms，防卡死 */
    return ch;
}

/* ------------------- 轻量格式化日志：整包发送 ----------------------------- */
void log_printf(const char *fmt, ...)
{
    char buf[128];                           /* 足够日常日志行，降低栈占用 */
    va_list args;

#if LOG_TIMESTAMP_ENABLE
    int off = snprintf(buf, sizeof(buf), "[%6lu] ",
                       (unsigned long)((uint32_t)xTaskGetTickCount() / 1000u));
    if (off <= 0 || off >= (int)sizeof(buf))
    {
        return;
    }
#else
    const int off = 0;
#endif

    va_start(args, fmt);
    int len = vsnprintf(buf + off, sizeof(buf) - off, fmt, args);
    va_end(args);

    if (len <= 0)
    {
        return;
    }
    len += off;
    if (len > (int)(sizeof(buf) - 1))
    {
        len = (int)(sizeof(buf) - 1);        /* 截断保护（超长日志会被截断） */
    }
    HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)len, 100);
}

/* ------------------- 上电 Banner ------------------------------------------ */
void log_banner(void)
{
    /* 与 .ioc 时钟树一致：HSE 8MHz → PLL → SYSCLK/HCLK 168MHz，APB2=84MHz */
    log_printf("\r\n\r\n==============================\r\n");
    log_printf("  IoTEdgeGateway  v0.3-Step3\r\n");
    log_printf("  STM32F407ZGT6 @168MHz\r\n");
    log_printf("  FreeRTOS V11.1.0, HAL tick=TIM6\r\n");
    log_printf("  USART1 debug log @115200 8N1\r\n");
    log_printf("==============================\r\n");
}
