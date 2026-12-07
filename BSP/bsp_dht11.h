/**
  ******************************************************************************
  * @file    bsp_dht11.h
  * @brief   DHT11 温湿度传感器单总线驱动（数据脚 PA15 / 标签 DHT11_TEMP）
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

/* ------------------------------ 数据脚映射 ---------------------------------
 * 真机接线走 P12 排针 PA15（CubeMX 标签 DHT11_TEMP）；P8 专用座的 PD3
 * 标签 DHT11 仍保留在 .ioc 中，若沿用 DHT11_Pin 会读到空脚 → 永远 no response。
 * 因此显式按优先级选择数据脚：存在 DHT11_TEMP 标签时用它，否则回退 PD3。
 * CubeMX 已把该脚配成推挽输出 + 上拉 + 默认高，驱动运行时只切 MODER。
 */
#if defined(DHT11_TEMP_Pin) && defined(DHT11_TEMP_GPIO_Port)
#define DHT11_DATA_Pin        DHT11_TEMP_Pin
#define DHT11_DATA_GPIO_Port  DHT11_TEMP_GPIO_Port
#else
#define DHT11_DATA_Pin        DHT11_Pin
#define DHT11_DATA_GPIO_Port  DHT11_GPIO_Port
#endif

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
