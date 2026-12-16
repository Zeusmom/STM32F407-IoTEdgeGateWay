/**
  ******************************************************************************
  * @file    bsp_guva_s12sd.h
  * @brief   GUVA-S12SD 紫外线传感器：ADC1_IN14（PC4），模拟量直读
  *
  *  输出特性：约 0~1.1V（3.3V 供电），100mV 对应 1 个 UV 指数。
  *  高阻信号源，CubeMX 已配 480 周期采样时间；本驱动再取 8 次平均降噪。
  ******************************************************************************
  */
#ifndef BSP_GUVA_S12SD_H
#define BSP_GUVA_S12SD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* 读取 UV：uv_x10 = UV 指数 ×10（32 表示 3.2），mv = 引脚电压(mV)。
 * 两个出参均可传 NULL。0=成功，-1=ADC 转换失败 */
int guva_read(uint16_t *uv_x10, uint16_t *mv);

#ifdef __cplusplus
}
#endif

#endif /* BSP_GUVA_S12SD_H */
