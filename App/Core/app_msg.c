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
        if (lost != NULL) *lost = out->seq - *last_seq - 1u;
        *last_seq = out->seq;
    }
    taskEXIT_CRITICAL();
    return changed;
}
