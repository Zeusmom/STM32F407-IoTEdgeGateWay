/**
  ******************************************************************************
  * @file    alarm_service.c
  * @brief   板载温湿度和光照的阈值判定与静音管理
  *
  *  - 采样或阈值变化后重新计算各通道越限位，读数等于边界时仍属正常。
  *  - 静音作用于本轮全部报警；所有越限位清除后，下一次报警可重新发声。
  ******************************************************************************
  */
#include "alarm_service.h"
#include "device_control.h"
#include "FreeRTOS.h"
#include "task.h"

static struct
{
    int32_t lo, hi, value;
    uint8_t valid;
} s_channels[ALARM_CH_COUNT] = {
    [ALARM_CH_TEMP] = { .hi = 50 },
    [ALARM_CH_HUMI] = { .hi = 100 },
    [ALARM_CH_LUX]  = { .hi = 2000 }
};
static uint8_t s_bad, s_muted;

/* 采样和阈值变化都立即重算。无效通道退出判定，全部解除后才取消静音。 */
static void evaluate(void)
{
    s_bad = 0u;
    for (unsigned i = 0; i < ALARM_CH_COUNT; ++i)
    {
        /* 阈值按整单位保存，先放大阈值再比较，以保留刚好超过边界的十分位读数。 */
        int32_t scale = i == ALARM_CH_LUX ? 1 : 10;
        if (s_channels[i].valid &&
            (s_channels[i].value < s_channels[i].lo * scale ||
             s_channels[i].value > s_channels[i].hi * scale))
            s_bad |= (uint8_t)(1u << i);
    }
    if (!s_bad) s_muted = 0u;
    device_alarm_set(s_bad != 0u, s_muted);
}

void alarm_update(const sensor_msg_t *msg)
{
    taskENTER_CRITICAL();
    s_channels[ALARM_CH_TEMP].value = msg->temp_x10;
    s_channels[ALARM_CH_HUMI].value = msg->humi_x10;
    s_channels[ALARM_CH_LUX].value = msg->lux;
    s_channels[ALARM_CH_TEMP].valid = msg->valid;
    s_channels[ALARM_CH_HUMI].valid = msg->valid;
    s_channels[ALARM_CH_LUX].valid = msg->lux_valid;
    evaluate();
    taskEXIT_CRITICAL();
}

alarm_status_t alarm_status(alarm_channel_t ch)
{
    taskENTER_CRITICAL();
    alarm_status_t status = {
        s_channels[ch].lo, s_channels[ch].hi, s_channels[ch].value,
        s_channels[ch].valid, s_bad, s_muted
    };
    taskEXIT_CRITICAL();
    return status;
}

/* 上下限互锁，返回实际生效值供滑块回显。 */
int32_t alarm_set_limit(alarm_channel_t ch, int upper, int32_t value)
{
    taskENTER_CRITICAL();
    if (upper)
    {
        if (value < s_channels[ch].lo) value = s_channels[ch].lo;
        s_channels[ch].hi = value;
    }
    else
    {
        if (value > s_channels[ch].hi) value = s_channels[ch].hi;
        s_channels[ch].lo = value;
    }
    evaluate();
    taskEXIT_CRITICAL();
    return value;
}

uint8_t alarm_mute(void)
{
    taskENTER_CRITICAL();
    uint8_t active = s_bad != 0u;
    if (active)
    {
        s_muted = 1u;
        device_alarm_set(1u, 1u);
    }
    taskEXIT_CRITICAL();
    return active;
}
