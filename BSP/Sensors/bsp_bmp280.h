/**
  ******************************************************************************
  * @file    bsp_bmp280.h
  * @brief   BMP280 气压传感器：I2C2（PB10=SCL / PB11=SDA），地址 0x76 或 0x77
  *
  *  SDO→GND 时地址 0x76（SDO→VCC 则 0x77）；CSB→VCC 选择 I2C 模式。
  *  工作模式：Normal（连续测量，每 500ms 自更新），读取零等待。
  *  温度仅作补偿中间量（±1℃），对外只提供气压；温度以 AHT20 为准。
  ******************************************************************************
  */
#ifndef BSP_BMP280_H
#define BSP_BMP280_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define BMP280_ADDR7    0x76u

/* 复位 + 读校准系数 + 进入 Normal 模式（内部阻塞约 5ms）。
 * 0=成功，-1=无应答或芯片 ID 不是 0x58/0x60 */
int bmp280_init(void);

/* 读取气压（Pa）与温度（×10，仅供日志参考）。
 * 0=成功，-1=I2C 无应答（0x76/0x77 均不通），-2=芯片 ID 不是 0x58/0x60 */
int bmp280_read(uint32_t *press_pa, int16_t *temp_x10);

/* 初始化时探测到的芯片 ID：0=I2C 无应答，0x58=BMP280，0x60=BME280。
 * 未初始化前返回 0，用于上层打印诊断信息 */
uint8_t bmp280_chip_id(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BMP280_H */
