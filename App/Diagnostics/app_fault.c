/**
  ******************************************************************************
  * @file    app_fault.c
  * @brief   任务栈溢出处理与上次复位原因识别
  *
  *  - 栈异常时关闭中断并用串口轮询输出任务名，避免依赖已受影响的调度器。
  *  - 启动时按优先顺序识别复位原因，记录原始状态寄存器后清除标志。
  ******************************************************************************
  */
#include "app_tasks.h"
#include "bsp_uart.h"
#include "main.h"
#include "bsp_log.h"

/* 任务栈异常时绕开普通日志路径，直接输出任务名后等待硬件复位。 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    taskDISABLE_INTERRUPTS();
    bsp_uart_fault_puts("\r\n[ASSERT] Stack overflow in task: ");
    bsp_uart_fault_puts(pcTaskName);
    bsp_uart_fault_puts("\r\n");
    for (;;)
    {
    }
}

/* 复位标志会累积，启动时读取一次并清除。 */
const char *app_reset_cause_read(void)
{
    uint32_t csr = RCC->CSR;
    const char *cause;

    if ((csr & RCC_CSR_IWDGRSTF) != 0u)       { cause = "IWDG watchdog"; }
    else if ((csr & RCC_CSR_WWDGRSTF) != 0u)  { cause = "WWDG watchdog"; }
    else if ((csr & RCC_CSR_SFTRSTF) != 0u)   { cause = "software"; }
    else if ((csr & RCC_CSR_PORRSTF) != 0u)   { cause = "power-on"; }
    else if ((csr & RCC_CSR_BORRSTF) != 0u)   { cause = "brownout"; }
    else if ((csr & RCC_CSR_PINRSTF) != 0u)   { cause = "NRST pin"; }
    else                                      { cause = "unknown"; }

    LOG_INFO("[RST] cause=%s (csr=0x%08lX)\r\n", cause, (unsigned long)csr);
    __HAL_RCC_CLEAR_RESET_FLAGS();
    return cause;
}
