#ifndef APP_TASKS_H
#define APP_TASKS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "FreeRTOS.h"
#include "task.h"

/* 启动入口与任务表中的实现。 */
void vKeyTask(void *argument);
void vSensorTask(void *argument);
void vGuiTask(void *argument);
void vWatchdogTask(void *argument);
const char *app_reset_cause_read(void);
void app_tasks_create(void);

/* 输出 FreeRTOS 堆与任务栈；LVGL 堆请求由 GUI 任务执行。 */
void app_tasks_log_mem(void);
int app_tasks_diag_json(char *buf, size_t cap);

/* LVGL 时间基准：TIM7 1ms 中断回调调用（内部 lv_tick_inc(1)，中断安全） */
void app_lvgl_tick_1ms(void);

/* FreeRTOS 栈溢出钩子，触发后输出任务名并等待复位。 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName);

#ifdef __cplusplus
}
#endif

#endif /* APP_TASKS_H */
