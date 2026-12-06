/**
  ******************************************************************************
  * @file    bsp_dht11.h
  * @brief   DHT11 温湿度传感器单总线驱动（数据脚 PD3）
  *
  *  协议：主机拉低 ≥18ms → 释放总线 → DHT 响应(低80us+高80us)
  *        → 40bit 数据（湿整/湿小/温整/温小/校验和，每bit=50us低+26~28us高(0)/70us高(1)）
  *
  *  时序延时用 DWT 周期计数器（168MHz），不占用任何定时器外设。
  *  数据脚方向运行时切换：MODER 寄存器直接改，上拉配置保持不变。
  ******************************************************************************
  */
#ifndef BSP_DHT11_H
#define BSP_DHT11_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

typedef struct
{
    uint8_t humi_int;    /* 湿度整数部分 %RH */
    uint8_t humi_dec;    /* 湿度小数部分 */
    uint8_t temp_int;    /* 温度整数部分 ℃ */
    uint8_t temp_dec;    /* 温度小数部分 */
} dht11_data_t;

#define DHT11_OK              0u
#define DHT11_ERR_NO_SENSOR   1u   /* 无响应/超时：传感器不在或接线松 */
#define DHT11_ERR_CHECKSUM    2u   /* 校验和错误：数据线干扰 */

uint8_t dht11_init(void);                 /* 使能 DWT 微秒延时，返回 0=成功 */
uint8_t dht11_read(dht11_data_t *out);    /* 读取一次，阻塞约 25~30ms（含18ms起始信号） */

#ifdef __cplusplus
}
#endif

#endif /* BSP_DHT11_H */
