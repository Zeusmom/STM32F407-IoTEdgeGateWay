/**
  ******************************************************************************
  * @file    app_msg.c
  * @brief   应用层消息队列实现（Step12 任务骨架）
  *
  *  队列集中在此创建，任务通过 app_sensor_queue() 取句柄：
  *  - vSensorTask：xQueueSend 投递采样结果（不满即发，满则丢并计数）
  *  - vGuiTask：  xQueueReceive 非阻塞取最新数据上屏
  *  - Step13/14 上云任务将来同样取该队列或订阅副本，不改采集侧
  * ******************************************************************************
  */
#include "app_msg.h"
#include "FreeRTOS.h"
#include "queue.h"

static QueueHandle_t s_sensor_queue = NULL;

void app_msg_init(void)
{
    if (s_sensor_queue == NULL)
    {
        s_sensor_queue = xQueueCreate(SENSOR_QUEUE_LEN, sizeof(sensor_msg_t));
        configASSERT(s_sensor_queue != NULL);
    }
}

void *app_sensor_queue(void)
{
    return (void *)s_sensor_queue;
}
