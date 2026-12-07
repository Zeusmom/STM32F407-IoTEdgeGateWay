/**
  ******************************************************************************
  * @file    app_msg.h
  * @brief   应用层消息定义：任务间通信的统一数据结构（Step12 任务骨架）
  *
  *  设计原则：sensor_msg_t 是全系统传感器上报的统一载体，
  *  采集任务（sensor）、显示任务（gui）、上云任务（Step13 MN316 / Step14 ESP8266）
  *  都围绕同一结构工作，后续接入新传感器只扩字段不改架构。
  * ******************************************************************************
  */
#ifndef APP_MSG_H
#define APP_MSG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* ============================ 传感器上报消息 ============================== */
/* 全整数设计：printf 未链接 _printf_float，整数格式化零额外开销 */
typedef struct
{
    uint32_t seq;        /* 递增序号（丢帧诊断用） */
    uint32_t tick_ms;    /* 采样时刻（xTaskGetTickCount，ms） */
    uint8_t  valid;      /* 1=数据有效（DHT11_OK），0=采样失败 */
    int16_t  temp_int;   /* 温度整数部分，如 25 */
    uint8_t  temp_dec;   /* 温度小数部分，如 5（25.5C） */
    int16_t  humi_int;   /* 湿度整数部分 */
    uint8_t  humi_dec;   /* 湿度小数部分 */
} sensor_msg_t;

/* ============================ 传感器数据队列 ============================== */
/* 深度 4：sensor 2s 一拍，gui 5ms 一拍消费，正常情况下永远不满；
 * 用 xQueueOverwrite（队列须建为长度 1 的 OVERWRITE 队列）或 xQueueSend 均可，
 * 本工程选 xQueueSend + 满则丢最旧（发送侧 fail 即视为积压，打印计数） */
#define SENSOR_QUEUE_LEN     4u

/* 队列创建（在 app_tasks_create() 前调用一次） */
void app_msg_init(void);

/* 获取队列句柄（供采集/显示/上云任务使用；未初始化返回 NULL） */
void *app_sensor_queue(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_MSG_H */
