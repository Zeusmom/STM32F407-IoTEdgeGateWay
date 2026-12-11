/**
  ******************************************************************************
  * @file    app_msg.c
  * @brief   传感器数据发布/订阅中心实现（StepE 定案，替代旧竞争队列）
  *
  *  旧版：xQueueSensor 单队列，gui/net 两任务 xQueueReceive 抢消息，
  *        各收一半（板验发现序列不完整）。本版改为最新值快照模型：
  *  - 发布：临界区内拷贝快照+置序号（两步原子）
  *  - 消费：读序号判断，有新再临界区拷贝快照并更新 last_seq
  *  - 32bit 对齐的 uint32_t 在 Cortex-M4 上读写天然原子
  * ******************************************************************************
  */
#include "app_msg.h"
#include "FreeRTOS.h"
#include "task.h"

static sensor_msg_t s_latest;        /* 最新快照（发布者写，消费者读） */
static uint32_t     s_published_seq = 0u;   /* 最新已发布序号 */

void app_sensor_publish(const sensor_msg_t *msg)
{
    taskENTER_CRITICAL();
    s_latest        = *msg;
    s_published_seq = msg->seq;
    taskEXIT_CRITICAL();
}

uint8_t app_sensor_fetch_latest(sensor_msg_t *out, uint32_t *last_seq, uint32_t *lost)
{
    uint32_t cur = s_published_seq;
    if (cur == *last_seq)
    {
        return 0u;
    }
    if (lost != NULL)
    {
        *lost = cur - *last_seq - 1u;    /* 本消费者跳过的中间帧数 */
    }
    taskENTER_CRITICAL();
    *out      = s_latest;
    *last_seq = s_published_seq;         /* 以临界区内的最新序号为准 */
    taskEXIT_CRITICAL();
    return 1u;
}
