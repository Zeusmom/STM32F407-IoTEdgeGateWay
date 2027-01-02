/**
  ******************************************************************************
  * @file    bsp_bh1750.c
  * @brief   BH1750 光照传感器驱动（硬件 I2C2，轮询方式）
  *
  *  只被传感器任务调用，无并发访问，不需要互斥锁。
  *  未接模块时 HAL 返回超时错误，调用方按"本次无效"处理，不影响其它传感器。
  ******************************************************************************
  */
#include "bsp_sensor_i2c.h"
#include "bsp_bh1750.h"
#include "main.h"
#include "stm32f4xx_hal.h"


#define BH1750_ADDR_W        (BH1750_ADDR7 << 1)
#define BH1750_CMD_POWER_ON  0x01u
#define BH1750_CMD_CONT_H    0x10u
#define BH1750_I2C_TIMEOUT   50u   /* ms，400kHz 下 1 字节远小于此值 */

static int bh1750_write_cmd(uint8_t cmd)
{
    HAL_StatusTypeDef st = HAL_I2C_Master_Transmit(SENSOR_I2C, BH1750_ADDR_W,
                                                   &cmd, 1u, BH1750_I2C_TIMEOUT);
    return (st == HAL_OK) ? 0 : -1;
}

int bh1750_init(void)
{
    if (bh1750_write_cmd(BH1750_CMD_POWER_ON) != 0)
    {
        return -1;
    }
    return bh1750_write_cmd(BH1750_CMD_CONT_H);
}

int bh1750_read(uint16_t *lux)
{
    uint8_t  buf[2];
    uint32_t raw;
    uint32_t val;

    if (lux == NULL)
    {
        return -1;
    }

    if (HAL_I2C_Master_Receive(SENSOR_I2C, BH1750_ADDR_W, buf, 2u,
                               BH1750_I2C_TIMEOUT) != HAL_OK)
    {
        return -1;
    }

    raw = ((uint32_t)buf[0] << 8) | (uint32_t)buf[1];
    /* 先乘后除保留整数部分的精度，结果以整勒克斯返回。 */
    val = (raw * 10u) / 12u;          /* raw / 1.2，整数运算 */
    if (val > 65535u)
    {
        val = 65535u;
    }
    *lux = (uint16_t)val;
    return 0;
}
