/**
  ******************************************************************************
  * @file    bsp_log.h
  * @brief   应用和板级驱动共用的分级日志接口
  *
  *  - 按配置等级筛选消息，可附加启动以来的秒数和等级标记。
  *  - 普通日志使用任务上下文；故障处理调用独立的串口轮询接口。
  ******************************************************************************
  */
#ifndef BSP_LOG_H
#define BSP_LOG_H

#include <stdint.h>

typedef enum {
    LOG_LEVEL_ERROR, LOG_LEVEL_WARN, LOG_LEVEL_INFO, LOG_LEVEL_DEBUG, LOG_LEVEL_TRACE
} log_level_t;

#ifndef LOG_LEVEL
#define LOG_LEVEL LOG_LEVEL_INFO
#endif
#ifndef LOG_TIMESTAMP_ENABLE
#define LOG_TIMESTAMP_ENABLE 1
#endif

/* 只在启动代码或任务中使用。关掉的等级不求值参数。 */
#define LOG_AT(level, ...) do { if ((level) <= LOG_LEVEL) log_write(level, __VA_ARGS__); } while (0)
#define LOG_ERROR(...) LOG_AT(LOG_LEVEL_ERROR, __VA_ARGS__)
#define LOG_WARN(...)  LOG_AT(LOG_LEVEL_WARN, __VA_ARGS__)
#define LOG_INFO(...)  LOG_AT(LOG_LEVEL_INFO, __VA_ARGS__)
#define LOG_DEBUG(...) LOG_AT(LOG_LEVEL_DEBUG, __VA_ARGS__)
#define LOG_TRACE(...) LOG_AT(LOG_LEVEL_TRACE, __VA_ARGS__)

void log_start(void);
void log_write(log_level_t level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void log_banner(const char *version);
uint32_t log_dropped(void);

#endif
