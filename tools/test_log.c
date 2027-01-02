/**
  ******************************************************************************
  * @file    test_log.c
  * @brief   分级日志和串口输出队列的主机测试
  *
  *  - 模拟静态任务、消息队列和串口，按需运行日志任务并收集实际输出。
  *  - 检查等级过滤、发送顺序、队列溢出、串口失败和长行截断处理。
  ******************************************************************************
  */
#include <assert.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
#define configTICK_RATE_HZ 1000u
#define configASSERT assert
#define xTaskGetTickCount() 42000u
#define taskENTER_CRITICAL() (++critical)
#define taskEXIT_CRITICAL() (--critical)
typedef uint32_t StackType_t;
typedef int StaticTask_t, *TaskHandle_t;
typedef struct {
    uint8_t *pool;
    size_t size, count, depth;
} StaticQueue_t, *QueueHandle_t;

static int critical, uart_ok = 1;
static char output[18][128];
static unsigned writes;
static jmp_buf empty;
static void (*worker)(void *);

static TaskHandle_t xTaskCreateStatic(void (*fn)(void *), const char *name,
                                     unsigned depth, void *arg, unsigned prio,
                                     StackType_t *stack, StaticTask_t *task)
{
    assert(!strcmp(name, "log") && depth && !arg && prio == 1 && stack);
    worker = fn;
    return task;
}

static QueueHandle_t xQueueCreateStatic(size_t depth, size_t size, uint8_t *pool,
                                        StaticQueue_t *q)
{
    assert(depth == 16 && pool);
    *q = (StaticQueue_t){pool, size, 0, depth};
    return q;
}

static int xQueueSend(QueueHandle_t q, const void *item, uint32_t wait)
{
    assert(wait == 0);
    if (q->count == q->depth) return 0;
    memcpy(q->pool + q->count++ * q->size, item, q->size);
    return pdPASS;
}

static int xQueueReceive(QueueHandle_t q, void *item, uint32_t wait)
{
    assert(wait == portMAX_DELAY);
    /* 队列为空时实际调度器会阻塞任务，测试在此退出任务循环。 */
    if (!q->count) longjmp(empty, 1);
    memcpy(item, q->pool, q->size);
    memmove(q->pool, q->pool + q->size, --q->count * q->size);
    return pdPASS;
}

int bsp_uart_write(const char *data, uint16_t len)
{
    assert(!critical && len && len < sizeof output[0]);
    if (!uart_ok) return 0;
    assert(writes < sizeof output / sizeof output[0]);
    memcpy(output[writes], data, len);
    output[writes++][len] = '\0';
    return 1;
}

#include "bsp_log.c"

static void drain(void)
{
    assert(worker);
    if (setjmp(empty) == 0) worker(NULL);
    assert(!critical);
}

int main(void)
{
    int evaluations = 0;
    LOG_DEBUG("%d", ++evaluations);
    LOG_TRACE("%d", ++evaluations);
    log_write(LOG_LEVEL_DEBUG, "hidden");
    log_write((log_level_t)-1, "invalid");
    assert(!evaluations && !writes && !log_dropped());

    LOG_INFO("startup\r\n");
    assert(writes == 1 && !strcmp(output[0], "[    42] [I] startup\r\n"));
    uart_ok = 0;
    LOG_ERROR("early failure");
    assert(log_dropped() == 1);
    uart_ok = 1;
    log_start();
    for (unsigned i = 0; i < 16; ++i) LOG_WARN("line %u\r\n", i);
    assert(writes == 1 && log_dropped() == 1);
    LOG_ERROR("overflow");
    assert(log_dropped() == 2);
    drain();
    assert(writes == 17);
    for (unsigned i = 0; i < 16; ++i) {
        char expected[64];
        snprintf(expected, sizeof expected, "[    42] [W] line %u\r\n", i);
        assert(!strcmp(output[i + 1], expected));
    }

    uart_ok = 0;
    LOG_INFO("queued failure");
    drain();
    assert(log_dropped() == 3 && writes == 17);
    uart_ok = 1;
    LOG_ERROR("%0200u", 1u);
    drain();
    assert(writes == 18 && strlen(output[17]) == 127);
    assert(strstr(output[17], "[E] ") && !strcmp(output[17] + 125, "\r\n"));
    assert(log_dropped() == 3);
    puts("PASS: log filtering, startup, FIFO, overflow, UART failure and truncation");
    return 0;
}
