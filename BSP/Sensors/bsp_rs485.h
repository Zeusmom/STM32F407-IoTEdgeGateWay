/**
  ******************************************************************************
  * @file    bsp_rs485.h
  * @brief   RS485 温湿度变送器（KTH2-R）Modbus RTU 主站
  *
  *  硬件通路（板载 MAX485 U7，经 P15 跳线 1-2 / 3-4 接到 USART2）：
  *    PA2 = 485_TX / PA3 = 485_RX / PG6 = 485_RE（高=发送，低=接收）
  *  变送器出厂参数：地址 1、9600-8-N-1；
  *    0x0300 = 温度、0x0301 = 湿度，实际值 = 寄存器值 × 0.1
  *
  *  接收用 HAL_UARTEx_ReceiveToIdle_IT（IDLE 中断判帧），不占用定时器。
  *  仅被传感器任务调用，无并发访问。
  ******************************************************************************
  */
#ifndef BSP_RS485_H
#define BSP_RS485_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* KTH2-R 保持寄存器映射（连续两个寄存器，一次 03 读完） */
#define RS485_REG_TEMP      0x0300u   /* 温度 ×0.1 ℃ */
#define RS485_REG_HUMI      0x0301u   /* 湿度 ×0.1 %RH */
#define RS485_REG_COUNT     2u

/* 初始化：方向脚置接收、清空接收状态并武装 IDLE 接收。
 * baud 仅作记录（实际波特率由 CubeMX 的 USART2 配置决定）。0=成功 */
int rs485_init(uint32_t baud);

/* 读一次温湿度（功能码 03，连续读温度/湿度两个寄存器）。
 * 返回值：0=成功；-1=发送失败；-2=接收超时；-3=帧格式错误；
 *         -4=CRC 校验失败；-5=从站异常应答；-6=参数错误 */
int rs485_read_th(uint8_t addr, int16_t *temp_x10, uint16_t *humi_x10,
                  uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* BSP_RS485_H */
