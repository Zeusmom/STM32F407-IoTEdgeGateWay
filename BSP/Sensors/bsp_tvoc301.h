/**
  ******************************************************************************
  * @file    bsp_tvoc301.h
  * @brief   TVOC-301 空气质量模块（USART3：PB10=TX / PB11=RX，9600-8-N-1）
  *
  *  帧格式（9 字节定长，模组周期广播，主机无需发指令）：
  *    [0] 0x2C 帧头   [1] 0xE4 固定保留
  *    [2..3] TVOC  µg/m³      [4..5] 甲醛 µg/m³
  *    [6..7] 等效 eCO₂ ppm    [8] 前 8 字节累加和（低 8 位）
  *
  *  双字节同步（0x2C + 0xE4）比单帧头抗丢字节：帧中途丢数据时，
  *  下一个 0x2C 不会被当成 payload 吞掉，而是立刻重新对齐。
  *
  *  接收路径：USART3 RX 单字节中断 -> 环形缓冲（ISR 写 / 任务读）-> 状态机拼帧
  ******************************************************************************
  */
#ifndef BSP_TVOC301_H
#define BSP_TVOC301_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* 编译开关：1=编译驱动本体（需 CubeMX 中启用 USART3，否则 huart3 未定义会链接失败）
 * 0=整体不编译，仅保留源码；与 app_tasks.c 的 SENSOR_EN_TVOC301 保持一致 */
#define TVOC301_ENABLED   0

typedef struct
{
    uint16_t tvoc;      /* TVOC 浓度，µg/m³（0~5000） */
    uint16_t hcho;      /* 甲醛浓度，µg/m³（0~2000） */
    uint16_t eco2;      /* 等效 CO₂，ppm（0~5000） */
    uint32_t tick_ms;   /* 该帧到达时刻（HAL_GetTick） */
} tvoc301_data_t;

/* 启动 USART3 单字节中断接收。0=成功，-1=HAL 启动失败 */
int tvoc301_init(void);

/* 任务上下文调用：从环形缓冲取数并拼帧。
 * 返回 1=收到一帧有效数据（out 被填充），0=本次无完整帧 */
uint8_t tvoc301_read(tvoc301_data_t *out);

/* 中断上下文调用（由 HAL_UART_RxCpltCallback 分派） */
void tvoc301_rx_isr(void);

/* 中断上下文调用：UART 错误（ORE/FE/NE）后重新武装接收 */
void tvoc301_error_isr(void);

uint32_t tvoc301_ok_cnt(void);    /* 累计有效帧数（诊断） */
uint32_t tvoc301_err_cnt(void);   /* 累计校验/同步失败次数（诊断） */

#ifdef __cplusplus
}
#endif

#endif /* BSP_TVOC301_H */
