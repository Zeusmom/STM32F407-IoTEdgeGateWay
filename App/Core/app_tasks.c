/**
  ******************************************************************************
  * @file    app_tasks.c
  * @brief   创建网关任务并汇总内存诊断信息
  *
  *  - 先恢复配置、安装 JSON 内存钩子并启动日志，再按任务表创建业务任务。
  *  - 保存任务句柄用于查询栈余量；图形库的堆数据取自界面任务维护的快照。
  ******************************************************************************
  */
#include "app_tasks.h"
#include "app_gui_task.h"
#include "app_probe.h"
#include "app_pack.h"
#include "bsp_gpio.h"
#include "bsp_log.h"
#include "network_task.h"
#include "runtime_config.h"
#include <stdio.h>

static const char *reset_cause;

typedef struct
{
    TaskFunction_t fn;
    const char    *name;
    uint16_t       stack_words;   /* 单位：字（4字节） */
    UBaseType_t    prio;
} app_task_def_t;

static const app_task_def_t s_task_table[] =
{
    /* 入口、诊断名称、栈字数、优先级 */
    { vKeyTask,     "key",     512,   2 },   /* 需容纳日志格式化缓冲 */
    { vSensorTask,  "sensor",  512,   2 },
    { vNetworkTask, "cloud",  1024,   2 },   /* RK 诊断协议固定读取 stack_words.cloud */
    { vGuiTask,     "gui",    2048,   1 },   /* LVGL：调用链深 + 绘制局部量，8KB 栈 */
    { vWatchdogTask,"wdg",     512,   1 },   /* 预留超时诊断日志的栈空间 */
};

static TaskHandle_t s_task_handles[sizeof(s_task_table) / sizeof(s_task_table[0])];

/* 返回 JSON 成员列表。只在 GUI 任务中遍历 LVGL 分配器。 */
int app_tasks_diag_json(char *buf, size_t cap)
{
    unsigned total, free_bytes;
    app_gui_get_mem(&total, &free_bytes);
    int n = snprintf(buf, cap, "\"reset\":\"%s\",\"heap_total\":%u,\"heap_free\":%u,"
                     "\"heap_min\":%u,\"lv_total\":%u,\"lv_free\":%u,"
                     "\"log_dropped\":%lu,\"stack_words\":{",
                     reset_cause, (unsigned)configTOTAL_HEAP_SIZE, (unsigned)xPortGetFreeHeapSize(),
                     (unsigned)xPortGetMinimumEverFreeHeapSize(), total, free_bytes,
                     (unsigned long)log_dropped());
    if (n <= 0 || (size_t)n >= cap) return -1;
    for (unsigned i = 0; i < sizeof(s_task_table)/sizeof(s_task_table[0]); ++i)
    {
        if (!s_task_handles[i]) return -1;
        int len = snprintf(buf+n, cap-n, "%s\"%s\":%u", i ? "," : "", s_task_table[i].name,
                           (unsigned)uxTaskGetStackHighWaterMark(s_task_handles[i]));
        if (len <= 0 || (size_t)len >= cap-n) return -1;
        n += len;
    }
    if ((size_t)n + 2 > cap) return -1;
    buf[n++] = '}';
    buf[n] = 0;
    return n;
}

void app_tasks_create(void)
{
    reset_cause = app_reset_cause_read();
    bsp_gpio_init_check();
    probe_report();
    runtime_config_init();   /* 在 GUI 建页前从 AT24C02 读取上报周期 */
    app_pack_init();         /* 所有任务创建前注册 cJSON 的 FreeRTOS 堆钩子 */
    log_start();

    /* 任务表和句柄数组用同一个下标，后续诊断按此对应关系输出任务名和剩余栈字数。 */
    for (uint32_t i = 0; i < sizeof(s_task_table) / sizeof(s_task_table[0]); i++)
    {
        BaseType_t r = xTaskCreate(s_task_table[i].fn, s_task_table[i].name,
                                   s_task_table[i].stack_words, NULL,
                                   s_task_table[i].prio, &s_task_handles[i]);
        configASSERT(r == pdPASS);
    }
}

void app_tasks_log_mem(void)
{
    UBaseType_t i;

    LOG_INFO("[MEM] FreeRTOS heap free=%lu min=%lu log_dropped=%lu\r\n",
               (unsigned long)xPortGetFreeHeapSize(),
               (unsigned long)xPortGetMinimumEverFreeHeapSize(), (unsigned long)log_dropped());

    for (i = 0; i < (UBaseType_t)(sizeof(s_task_table) / sizeof(s_task_table[0])); i++)
    {
        if (s_task_handles[i] != NULL)
        {
            LOG_INFO("[MEM] %-6s stack_free=%lu words\r\n",
                       s_task_table[i].name,
                       (unsigned long)uxTaskGetStackHighWaterMark(s_task_handles[i]));
        }
    }

    /* LVGL 堆非线程安全，交由 GUI 任务读取，禁止在此处直接调 lv_mem_monitor */
    app_gui_request_mem();
}
