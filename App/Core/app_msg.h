/**
  ******************************************************************************
  * @file    app_msg.h
  * @brief   定义传感器快照、从站统计和发布订阅接口
  *
  *  - 温湿度用十分之一单位，气压用帕，板载光照用勒克斯，外接光照用毫勒克斯。
  *  - 使用读数前先检查对应有效位；从站统计是累计值，不能代替本帧有效位。
  ******************************************************************************
  */
#ifndef APP_MSG_H
#define APP_MSG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

typedef struct {
    uint32_t total, ok, timeout, crc;
    uint8_t failures; /* 连续失败次数，达到三次后保持不变，成功时清零。 */
} rs_poll_stats_t;

/* 采集任务发布完整快照，各通道独立报告有效性。 */
typedef struct
{
    uint32_t seq;        /* 递增序号（丢帧诊断用） */
    uint32_t tick_ms;    /* 采样时刻（xTaskGetTickCount，ms） */
    uint8_t  valid;      /* 1=温湿度有效（AHT20 CRC 通过），0=采样失败 */
    int16_t  temp_x10;   /* 温度，单位 0.1 摄氏度 */
    uint16_t humi_x10;   /* 相对湿度，单位 0.1% */
    uint16_t lux;        /* 光照强度，单位 lx（BH1750） */
    uint8_t  lux_valid;  /* 1=本次读取成功，0=I2C 失败/未接模块 */
    uint32_t press_pa;   /* 气压，单位 Pa（BMP280，典型 30000~110000） */
    uint8_t  press_valid;/* 1=本次读取成功，0=I2C 失败/未接模块 */
    int16_t  rs_temp_x10; /* 外部 RS485 变送器温度，单位 0.1 摄氏度 */
    uint16_t rs_humi_x10; /* 外部 RS485 变送器湿度，单位 0.1% */
    uint8_t  rs_valid;    /* 1=本次 Modbus 读取成功，0=超时/CRC/未接线 */
    uint32_t rs_mlux;     /* B-RS-L30 原始值，单位 0.001 lx */
    uint8_t  rs_lux_valid;
    rs_poll_stats_t rs_th_stats, rs_light_stats;
} sensor_msg_t;

void app_sensor_publish(const sensor_msg_t *msg);

/* 各消费者独立维护从零开始的序号；有更新时返回 1，可选统计跳过的帧数。 */
uint8_t app_sensor_fetch_latest(sensor_msg_t *out, uint32_t *last_seq, uint32_t *lost);

#ifdef __cplusplus
}
#endif

#endif /* APP_MSG_H */
