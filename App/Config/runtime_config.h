/**
  ******************************************************************************
  * @file    runtime_config.h
  * @brief   上报周期的运行时配置接口
  *
  *  - 启动时先恢复已保存的周期，再创建使用该值的界面。
  *  - 设置接口以秒为单位，越界值限制到允许范围，实际写入由轮询接口完成。
  ******************************************************************************
  */
#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include <stdint.h>

void runtime_config_init(void);
uint32_t runtime_config_interval_s(void);
void runtime_config_set_interval_s(uint32_t seconds);
void runtime_config_step(void);

#endif
