/**
  ******************************************************************************
  * @file    app_tasks.h
  * @brief   应用任务统一入口：所有 FreeRTOS 任务在此文件定义，
  *          main() 仅调用 app_tasks_create() 创建，减少硬编码技术债。
  ******************************************************************************
  */
#ifndef APP_TASKS_H
#define APP_TASKS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "FreeRTOS.h"
#include "task.h"

/* 创建全部应用任务（内部含任务优先级/栈大小集中定义） */
void app_tasks_create(void);

/* 内存审计：立即打印 FreeRTOS 堆/任务栈；LVGL 堆仅登记请求，由 GUI 任务打印 */
void app_tasks_log_mem(void);
int app_tasks_diag_json(char *buf, size_t cap);

/* LVGL 时间基准：TIM7 1ms 中断回调调用（内部 lv_tick_inc(1)，中断安全） */
void app_lvgl_tick_1ms(void);

/* FreeRTOS 栈溢出钩子（configCHECK_FOR_STACK_OVERFLOW=2） */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName);

#ifdef __cplusplus
}
#endif

#endif /* APP_TASKS_H */
