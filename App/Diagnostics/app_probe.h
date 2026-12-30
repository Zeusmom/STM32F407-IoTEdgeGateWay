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
