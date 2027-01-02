/**
  ******************************************************************************
  * @file    bsp_i2c_at24c02.h
  * @brief   AT24C02 EEPROM 驱动（软件模拟 I2C，PB8=SCL / PB9=SDA，开漏+上拉）
  *
  *  容量 256 字节（2Kbit），页大小 8B，页写后 tWR ≈ 5ms（用 ACK 轮询替代延时）
  *  器件地址 0xA0（写）/ 0xA1（读），A2A1A0 接地
  ******************************************************************************
  */
#ifndef BSP_I2C_AT24C02_H
#define BSP_I2C_AT24C02_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

#define AT24C02_SIZE         256u    /* 字节 */
#define AT24C02_PAGE_SIZE    8u

#define AT24C02_OK           0u
#define AT24C02_ERR_ACK      1u      /* 无 ACK：器件不在/地址错误 */
#define AT24C02_ERR_PARAM    2u

uint8_t at24c02_init(void);        /* 使能 DWT 微秒延时、总线置空闲态 */
uint8_t at24c02_read(uint8_t addr, uint8_t *buf, uint16_t len);         /* 允许跨页连续读取，调用方应确保范围不超过器件容量。 */
uint8_t at24c02_write(uint8_t addr, const uint8_t *buf, uint16_t len);  /* 页写自动拆分 + ACK 轮询 */

#ifdef __cplusplus
}
#endif

#endif /* BSP_I2C_AT24C02_H */
