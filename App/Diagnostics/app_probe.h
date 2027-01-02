/**
  ******************************************************************************
  * @file    app_probe.h
  * @brief   任务进度探针的开关和备份寄存器分配
  *
  *  - 使用第 8 至 13 号备份寄存器，避开授时标志所在的第 1 号寄存器。
  *  - 关闭探针时保留空操作接口，业务代码无需重复判断编译选项。
  ******************************************************************************
  */
#ifndef APP_PROBE_H
#define APP_PROBE_H

#include <stdint.h>

/* 复位后可从备份寄存器读取各任务上次运行的计数和自检阶段。 */
#define PROBE_ENABLE 0
enum
{
    PROBE_SENSOR = 8u,
    PROBE_NETWORK,
    PROBE_GUI,
    PROBE_KEY,
    PROBE_WDG,
    PROBE_STAGE
};

#if PROBE_ENABLE
void probe_report(void);
void probe_inc(uint32_t idx);
void probe_set(uint32_t idx, uint32_t value);
#else
static inline void probe_report(void) {}
static inline void probe_inc(uint32_t idx) { (void)idx; }
static inline void probe_set(uint32_t idx, uint32_t value) { (void)idx; (void)value; }
#endif

#endif
