/**
  ******************************************************************************
  * @file    alarm_service.h
  * @brief   报警通道、阈值设置与状态快照接口
  *
  *  - 状态同时给出所选通道的上下限和读数，以及所有通道的越限位图。
  *  - 上下限按整单位设置，实际生效值由设置函数返回，供界面回显。
  ******************************************************************************
  */
#ifndef ALARM_SERVICE_H
#define ALARM_SERVICE_H

#include "app_msg.h"

typedef enum
{
    ALARM_CH_TEMP,
    ALARM_CH_HUMI,
    ALARM_CH_LUX,
    ALARM_CH_COUNT
} alarm_channel_t;

/* 界面一次读取所选通道和整机报警状态。阈值为整数，读数保留采样精度。 */
typedef struct
{
    int32_t lo, hi;
    int32_t value;
    uint8_t valid;
    uint8_t bad_mask;
    uint8_t muted;
} alarm_status_t;

void alarm_update(const sensor_msg_t *msg);
alarm_status_t alarm_status(alarm_channel_t channel);
int32_t alarm_set_limit(alarm_channel_t channel, int upper, int32_t value);
uint8_t alarm_mute(void);

#endif
