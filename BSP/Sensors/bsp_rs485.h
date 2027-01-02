/**
  ******************************************************************************
  * @file    bsp_rs485.h
  * @brief   外接温湿度、光照读取和光照从站改址接口
  *
  *  - 温度和相对湿度放大十倍，光照以毫勒克斯返回；仅在读取成功时更新输出参数。
  *  - 错误码区分收发、超时、帧格式、校验、从站异常和量程问题。
  ******************************************************************************
  */
#ifndef BSP_RS485_H
#define BSP_RS485_H

#include <stdint.h>

/* 仅采集任务访问 USART6；读取失败时保留调用方原有输出值。 */
typedef enum {
    RS_OK, RS_TX, RS_RX, RS_TIMEOUT, RS_FRAME, RS_CRC, RS_EXCEPTION, RS_RANGE
} rs_result_t;

rs_result_t rs485_read_th(uint8_t address, int16_t *temp_x10, uint16_t *humi_x10);
rs_result_t rs485_read_light(uint8_t address, uint32_t *millilux);
/* 仅在总线单独连接一台 B-RS-L30 时使用，返回可直接用于命令回执的静态状态字符串。 */
const char *rs485_light_setup(uint8_t verify, uint8_t write);

#endif
