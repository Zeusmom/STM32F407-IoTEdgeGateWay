/**
  ******************************************************************************
  * @file    bsp_aht20.h
  * @brief   AHT20 温湿度传感器：I2C2（PB10=SCL / PB11=SDA），地址 0x38
  *
  *  与 BH1750/BMP280 共用一条 I2C 总线，仅被传感器任务调用，无需互斥锁。
  *
  *  两段式接口（避免 BSP 层内部阻塞 80ms）：
  *    aht20_trigger();  ...做别的事...  vTaskDelay(80);  aht20_read(...);
  * ******************************************************************************
  */
#ifndef BSP_AHT20_H
#define BSP_AHT20_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define AHT20_ADDR7     0x38u   /* 7 位地址，固定不可改 */

/* 上电等待 + 校准状态检查（内部最多阻塞约 110ms，仅任务上下文调用）。
 * 0=成功，-1=无应答/校准失败（未接模块或接线错误） */
int aht20_init(void);

/* 触发一次测量（发送 0xAC 0x33 0x00 后立即返回）。
 * 调用方须等待 ≥80ms 再调用 aht20_read()。0=成功 */
int aht20_trigger(void);

/* 读取测量结果并做 CRC8 校验。
 * temp_x10: 温度 ×10（234 = 23.4℃）；humi_x10: 湿度 ×10（572 = 57.2%RH）
 * 0=成功，-1=I2C 错误，-2=CRC 校验失败（数据丢弃） */
int aht20_read(int16_t *temp_x10, uint16_t *humi_x10);

#ifdef __cplusplus
}
#endif

#endif /* BSP_AHT20_H */
