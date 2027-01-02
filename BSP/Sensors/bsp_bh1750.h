/**
  ******************************************************************************
  * @file    bsp_bh1750.h
  * @brief   BH1750 光照传感器：I2C2（PB10=SCL / PB11=SDA），地址 0x23
  *
  *  工作模式：连续高分辨率模式（CONT_H，1 lx 分辨率，约 120ms 刷新一次），
  *  初始化后留出首次转换时间，随后每个采样周期直接读取最近一次结果。
  *  数值换算：lux = raw / 1.2（用整数 raw*10/12 实现，不引入浮点）。
  ******************************************************************************
  */
#ifndef BSP_BH1750_H
#define BSP_BH1750_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define BH1750_ADDR7    0x23u   /* ADDR 引脚接 GND 时的 7 位地址 */

/* 上电并进入连续高分辨率模式。0=成功，-1=无应答（未接模块/接线错误） */
int bh1750_init(void);

/* 读取当前光照值（单位 lx）。0=成功，-1=I2C 错误 */
int bh1750_read(uint16_t *lux);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BH1750_H */
