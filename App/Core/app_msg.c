/**
  ******************************************************************************
  * @file    app_msg.c
  * @brief   在采集任务和多个读者之间共享最新快照
  *
  *  - 发布时整体替换上一帧，读者各自保存已读序号，互不消耗对方的数据。
  *  - 比较序号和复制快照在同一临界区完成，慢读者可统计跳过的帧数。
  ******************************************************************************
  */
#include "app_msg.h"
#include "FreeRTOS.h"
#include "task.h"

static sensor_msg_t s_latest;

void app_sensor_publish(const sensor_msg_t *msg)
{
    taskENTER_CRITICAL();
    s_latest = *msg;
    taskEXIT_CRITICAL();
}

uint8_t app_sensor_fetch_latest(sensor_msg_t *out, uint32_t *last_seq, uint32_t *lost)
{
    /* 同一临界区内读序号和数据，避免漏帧计数与实际取出的快照错位。 */
    taskENTER_CRITICAL();
    uint8_t changed = s_latest.seq != *last_seq;
    if (changed)
    {
        *out = s_latest;
        /* 无符号序号按模相减，再扣掉本次取出的这一帧；相邻序号跨过零时也不会误报。 */
        if (lost != NULL) *lost = out->seq - *last_seq - 1u;
        *last_seq = out->seq;
    }
    taskEXIT_CRITICAL();
    return changed;
}
