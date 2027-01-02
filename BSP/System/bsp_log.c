/**
  ******************************************************************************
  * @file    bsp_log.c
  * @brief   按等级过滤日志并由独立任务串行输出
  *
  *  - 启动阶段直接写串口，建立队列后按整行复制，业务任务无需等待串口发送。
  *  - 静态队列可容纳十六行；队列满或串口发送失败时累计丢弃次数。
  ******************************************************************************
  */
#include "bsp_log.h"
#include "bsp_uart.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdalign.h>

#define LOG_DEPTH 16u
typedef struct {
    uint16_t len;
    char text[128];
} log_line_t;

static QueueHandle_t s_queue;
static volatile uint32_t s_dropped;

uint32_t log_dropped(void)
{
    return s_dropped;
}

static void count_drop(void)
{
    taskENTER_CRITICAL();
    ++s_dropped;
    taskEXIT_CRITICAL();
}

static void log_task(void *arg)
{
    (void)arg;
    log_line_t line;
    for (;;)
    {
        if (xQueueReceive(s_queue, &line, portMAX_DELAY) == pdPASS &&
            !bsp_uart_write(line.text, line.len))
            count_drop();
    }
}

/* 在 app_tasks_create 中调用一次。独立静态栈，不占业务任务的 FreeRTOS 堆。 */
void log_start(void)
{
    static StaticQueue_t queue;
    static alignas(max_align_t) uint8_t pool[LOG_DEPTH * sizeof(log_line_t)];
    static StaticTask_t task;
    static StackType_t stack[256];
    s_queue = xQueueCreateStatic(LOG_DEPTH, sizeof(log_line_t), pool, &queue);
    configASSERT(s_queue != NULL);
    TaskHandle_t handle = xTaskCreateStatic(log_task, "log", 256, NULL, 1, stack, &task);
    configASSERT(handle != NULL);
    (void)handle;
}

void log_write(log_level_t level, const char *fmt, ...)
{
    log_line_t line;
    if ((unsigned)level > LOG_LEVEL_TRACE || level > LOG_LEVEL) return;
#if LOG_TIMESTAMP_ENABLE
    int off = snprintf(line.text, sizeof line.text, "[%6lu] [%c] ",
                       (unsigned long)(xTaskGetTickCount() / configTICK_RATE_HZ),
                       "EWIDT"[level]);
#else
    int off = snprintf(line.text, sizeof line.text, "[%c] ", "EWIDT"[level]);
#endif
    if (off <= 0 || (size_t)off >= sizeof line.text) return;
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(line.text + off, sizeof line.text - off, fmt, args);
    va_end(args);
    if (len <= 0) return;
    /* 格式化返回的是未截断时所需长度。超长时只发送有效区，末尾补回换行，避免两行粘连。 */
    if ((size_t)len >= sizeof line.text - off)
    {
        line.len = sizeof line.text - 1u;
        line.text[line.len - 2u] = '\r';
        line.text[line.len - 1u] = '\n';
    }
    else line.len = (uint16_t)(off + len);

    if (!s_queue)
    {
        /* 调度前只有启动线程运行。 */
        if (!bsp_uart_write(line.text, line.len)) ++s_dropped;
    }
    else if (xQueueSend(s_queue, &line, 0) != pdPASS)
        count_drop();
}

void log_banner(const char *version)
{
    LOG_INFO("[BOOT] IoTEdgeGateway %s STM32F407ZGT6 @168MHz USART1 115200 8N1\r\n", version);
}
