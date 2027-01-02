/**
  ******************************************************************************
  * @file    app_fixed.h
  * @brief   将放大十倍的有符号整数格式化为一位小数
  *
  *  - 界面与遥测共用同一套符号处理规则，例如输入 -5 显示为 -0.5。
  *  - 用无符号减法求幅值，避免直接对最小有符号整数取负。
  ******************************************************************************
  */
#ifndef APP_FIXED_H
#define APP_FIXED_H

#include <stdint.h>
#include <stdio.h>

/* 先取符号再拆分整数和小数，保留 -0.5 等负温度的负号。 */
static inline void app_format_x10(char *out, size_t size, int32_t value)
{
    uint32_t magnitude = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
    snprintf(out, size, "%s%lu.%lu", value < 0 ? "-" : "",
             (unsigned long)(magnitude / 10u), (unsigned long)(magnitude % 10u));
}

#endif
