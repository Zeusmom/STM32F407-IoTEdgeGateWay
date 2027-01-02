/**
  ******************************************************************************
  * @file    bsp_iwdg.h
  * @brief   独立看门狗 IWDG（LSI 32kHz，约 8s 超时）
  *
  *  直接用寄存器实现，不经过 CubeMX：
  *    PR=4  → LSI/64 = 500Hz
  *    RLR=4000 → 4000/500 = 8s（LSI 有 ±50% 偏差，实际约 5~16s）
  *  启动后不可关闭，必须由任务周期刷新（bsp_iwdg_refresh）。
  ******************************************************************************
  */
#ifndef BSP_IWDG_H
#define BSP_IWDG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

void bsp_iwdg_init(void);      /* 启动 IWDG，调用后约 8s 内必须开始刷新 */
void bsp_iwdg_refresh(void);   /* 喂狗 */
uint32_t bsp_iwdg_feed_count(void);  /* 初始化后的周期刷新次数，不含启动时的首次刷新 */

#ifdef __cplusplus
}
#endif

#endif /* BSP_IWDG_H */
