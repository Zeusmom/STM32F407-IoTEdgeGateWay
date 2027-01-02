/**
  ******************************************************************************
  * @file    bsp_aht20.c
  * @brief   AHT20 温湿度传感器驱动（I2C2，轮询 + CRC8 校验）
  *
  *  时序（数据手册）：
  *    上电 ≥100ms → 读状态(0x71) → CAL 位为 0 时发 0xBE 0x08 0x00 校准
  *    测量：0xAC 0x33 0x00 → ≥80ms → 读 7 字节（状态 1 字节、数据 5 字节、校验 1 字节）
  *
  *  数据格式（20 位）：
  *    d[1..2] 与 d[3] 高 4 位 = 湿度原始值，RH = raw/2^20*100
  *    d[3] 低 4 位与 d[4..5] = 温度原始值，T = raw/2^20*200 - 50
  *  全部用整数换算（×1000 → 0.1 单位），不引入浮点。
  ******************************************************************************
  */
#include "bsp_sensor_i2c.h"
#include "bsp_aht20.h"
#include "main.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"


#define AHT20_ADDR_W       (AHT20_ADDR7 << 1)
#define AHT20_I2C_TIMEOUT  50u

#define AHT20_CMD_STATUS   0x71u
#define AHT20_CMD_INIT     0xBEu   /* 后跟 0x08 0x00：初始化/校准 */
#define AHT20_CMD_TRIGGER  0xACu   /* 后跟 0x33 0x00：触发测量 */

#define AHT20_RAW_SCALE    1048576u   /* 2^20 */

/* CRC8：多项式 0x31，初值 0xFF，覆盖前 6 字节（数据手册标准表） */
static uint8_t aht20_crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0xFFu;
    uint8_t i, b;

    for (i = 0u; i < len; i++)
    {
        crc ^= data[i];
        for (b = 0u; b < 8u; b++)
        {
            crc = (crc & 0x80u) ? (uint8_t)((uint8_t)(crc << 1) ^ 0x31u)
                                : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static int aht20_send(const uint8_t *buf, uint16_t len)
{
    return (HAL_I2C_Master_Transmit(SENSOR_I2C, AHT20_ADDR_W,
                                    (uint8_t *)buf, len, AHT20_I2C_TIMEOUT) == HAL_OK) ? 0 : -1;
}

int aht20_init(void)
{
    uint8_t status = 0u;
    const uint8_t status_cmd = AHT20_CMD_STATUS;
    const uint8_t init_cmd[3] = { AHT20_CMD_INIT, 0x08u, 0x00u };

    /* 上电后至少等 100ms 才能通信 */
    vTaskDelay(pdMS_TO_TICKS(100));

    /* 先写 0x71 命令，再读 1 字节状态（AHT20 不是寄存器寻址器件） */
    if (aht20_send(&status_cmd, 1u) != 0)
    {
        return -1;
    }
    if (HAL_I2C_Master_Receive(SENSOR_I2C, AHT20_ADDR_W, &status, 1u,
                               AHT20_I2C_TIMEOUT) != HAL_OK)
    {
        return -1;
    }

    /* bit3 = CAL：0 表示未校准，需发初始化命令 */
    if ((status & 0x08u) == 0u)
    {
        if (aht20_send(init_cmd, sizeof(init_cmd)) != 0)
        {
            return -1;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return 0;
}

int aht20_trigger(void)
{
    const uint8_t cmd[3] = { AHT20_CMD_TRIGGER, 0x33u, 0x00u };
    return aht20_send(cmd, sizeof(cmd));
}

int aht20_read(int16_t *temp_x10, uint16_t *humi_x10)
{
    uint8_t  d[7];
    uint32_t raw_h, raw_t;
    uint32_t h, t;

    if (temp_x10 == NULL || humi_x10 == NULL)
    {
        return -1;
    }
    if (HAL_I2C_Master_Receive(SENSOR_I2C, AHT20_ADDR_W, d, sizeof(d),
                               AHT20_I2C_TIMEOUT) != HAL_OK)
    {
        return -1;
    }

    /* bit7 = BUSY：仍忙说明 80ms 不够或上次触发未完成 */
    if ((d[0] & 0x80u) != 0u)
    {
        return -1;
    }
    if (aht20_crc8(d, 6u) != d[6])
    {
        return -2;
    }

    /* 两个二十位读数共用第 3 号字节，湿度取高半字节，温度取低半字节。 */
    raw_h = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | ((uint32_t)d[3] >> 4);
    raw_t = ((uint32_t)(d[3] & 0x0Fu) << 16) | ((uint32_t)d[4] << 8) | (uint32_t)d[5];

    /* ×1000 得 0.1 单位：raw*1000 最大约 1.05e9，raw*2000 最大约 2.10e9，
     * 均在 uint32 范围内，不会溢出 */
    h = (raw_h * 1000u) / AHT20_RAW_SCALE;              /* 相对湿度，单位为 0.1% */
    t = (raw_t * 2000u) / AHT20_RAW_SCALE;              /* 0.1 ℃ 偏移前 */

    *humi_x10 = (uint16_t)h;
    *temp_x10 = (int16_t)((int32_t)t - 500);            /* 减 50.0℃ 偏移 */
    return 0;
}
