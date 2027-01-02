/**
  ******************************************************************************
  * @file    bsp_sensor_i2c.h
  * @brief   传感器 I2C 总线统一入口
  *
  *  三个 I2C 传感器（BH1750 / AHT20 / BMP280）与总线扫描共用此句柄。
  *  当前使用 I2C2（PB10=SCL / PB11=SDA，P7 排针）；迁移总线时还需同步外设初始化和引脚配置，
  *  各驱动内部不再直接引用具体句柄。
  ******************************************************************************
  */
#ifndef BSP_SENSOR_I2C_H
#define BSP_SENSOR_I2C_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

extern I2C_HandleTypeDef hi2c2;   /* main.c 中由 MX_I2C2_Init() 初始化 */

#define SENSOR_I2C   (&hi2c2)

#ifdef __cplusplus
}
#endif

#endif /* BSP_SENSOR_I2C_H */
