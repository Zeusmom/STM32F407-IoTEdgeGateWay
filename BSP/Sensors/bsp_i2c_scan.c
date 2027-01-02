/**
  ******************************************************************************
  * @file    bsp_i2c_scan.c
  * @brief   启动时逐个探测传感器总线上的应答地址
  *
  *  - 扫描 0x08 至 0x77，按硬件接口要求将七位地址左移一位后发起探测。
  *  - 每隔八个地址让出处理器；完整应答地址请查看调试日志，返回位图只有 32 位。
  ******************************************************************************
  */
#include "bsp_sensor_i2c.h"
#include "bsp_i2c_scan.h"
#include "bsp_log.h"
#include "main.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"


/* 每个地址探测一次，超时参数以毫秒为单位。 */
#define I2C_SCAN_TIMEOUT_MS   3u

uint32_t bsp_i2c_scan(void)
{
    uint32_t map  = 0u;
    uint8_t  addr;
    uint8_t  found = 0u;

    for (addr = 0x08u; addr <= 0x77u; addr++)
    {
        /* 地址左移一位：HAL 要求 8 位格式（最低位为读写位，探测时传写地址） */
        if (HAL_I2C_IsDeviceReady(SENSOR_I2C, (uint16_t)((uint16_t)addr << 1),
                                  1u, I2C_SCAN_TIMEOUT_MS) == HAL_OK)
        {
            /* 注意：目标平台的无符号长整型只有 32 位，地址达到 32 时移位超出位宽，不能依赖该位图。 */
            map |= (1UL << addr);
            found++;
            LOG_DEBUG("[I2C] ack 0x%02X\r\n", (unsigned)addr);
        }

        /* 每 8 个地址让出一次 CPU：总线无人应答时单个探测要等满超时，
         * 主动让出可使较低优先级的看门狗任务得到运行机会。 */
        if (((addr & 0x07u) == 0u))
        {
            vTaskDelay(1);
        }
    }

    if (found == 0u)
    {
        LOG_WARN("[I2C] no device on bus (check GND / 3.3V / SCL SDA / pull-up)\r\n");
    }
    else
    {
        LOG_INFO("[I2C] scan done: %u device(s)\r\n", (unsigned)found);
    }
    return map;
}
