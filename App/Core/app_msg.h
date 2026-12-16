/**
  ******************************************************************************
  * @file    app_msg.h
  * @brief   应用层消息定义：传感器数据的发布/订阅中心（Step12 建，StepE 改造）
  *
  *  设计原则：sensor_msg_t 是全系统传感器上报的统一载体。
  *  旧版"单队列多消费者"有缺陷：xQueueReceive 会抢消息，gui/net 各收一半
  *  （StepE 板验实锤）。现改为"最新值快照 + 序号跟踪"的发布/订阅模型：
  *  - 发布者（采集任务）每拍写快照
  *  - 每个消费者自持 last_seq，独立判断有无新数据，互不影响
  *  - 消费者漏拍可通过 seq 差值统计（诊断用）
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
    uint8_t  valid;      /* 1=温湿度有效（AHT20 CRC 通过），0=采样失败 */
    int16_t  temp_int;   /* 温度整数部分，如 25 */
    uint8_t  temp_dec;   /* 温度小数部分，如 5（25.5C） */
    int16_t  humi_int;   /* 湿度整数部分 */
    uint8_t  humi_dec;   /* 湿度小数部分 */
    uint16_t lux;        /* 光照强度，单位 lx（BH1750） */
    uint8_t  lux_valid;  /* 1=本次读取成功，0=I2C 失败/未接模块 */
    uint16_t uv_x10;     /* UV 指数 ×10（32 表示 3.2，GUVA-S12SD） */
    uint8_t  uv_valid;   /* 1=本次采样成功，0=ADC 失败 */
    uint16_t tvoc;       /* TVOC 浓度，µg/m³（TVOC-301，USART3 异步广播） */
    uint16_t hcho;       /* 甲醛浓度，µg/m³ */
    uint16_t eco2;       /* 等效 CO₂，ppm */
    uint8_t  gas_valid;  /* 1=最近 5s 内收到过有效帧，0=无数据/模块离线 */
    uint32_t press_pa;   /* 气压，单位 Pa（BMP280，典型 30000~110000） */
    uint8_t  press_valid;/* 1=本次读取成功，0=I2C 失败/未接模块 */
} sensor_msg_t;

/* ========================= 发布 / 订阅（StepE 定案） ====================== */
/* 发布：采集任务每拍调用（临界区保护快照+序号） */
void app_sensor_publish(const sensor_msg_t *msg);

/* 消费：每个消费者持有独立的 last_seq（初值 0），非阻塞轮询。
 * 返回 1=有新数据（out=最新快照，*lost=本消费者漏掉的拍数）；0=无更新。
 * 漏拍是设计预期（消费者只关心最新值，中间帧自动跳过）。 */
uint8_t app_sensor_fetch_latest(sensor_msg_t *out, uint32_t *last_seq, uint32_t *lost);

#ifdef __cplusplus
}
#endif

#endif /* APP_MSG_H */
