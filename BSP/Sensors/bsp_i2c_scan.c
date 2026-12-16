/**
  ******************************************************************************
  * @file    bsp_i2c_scan.c
  * @brief   I2C 总线扫描实现（HAL_I2C_IsDeviceReady 逐地址探测）
  ******************************************************************************
  */
#include "bsp_sensor_i2c.h"
#include "bsp_i2c_scan.h"
#include "bsp_uart.h"
#include "main.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"


/* 单次探测的超时（ms）：NACK 时 HAL 会等满该时间，112 个地址最坏约 350ms */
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
            map |= (1UL << addr);
            found++;
            log_printf("[I2C] ack 0x%02X\r\n", (unsigned)addr);
        }

        /* 每 8 个地址让出一次 CPU：总线无人应答时单个探测要等满超时，
         * 整趟扫描可达 2~3s，不让出会让最低优先级的喂狗任务被饿死 */
        if (((addr & 0x07u) == 0u))
        {
            vTaskDelay(1);
        }
    }

    if (found == 0u)
    {
        log_printf("[I2C] no device on bus (check GND / 3.3V / SCL SDA / pull-up)\r\n");
    }
    else
    {
        log_printf("[I2C] scan done: %u device(s)\r\n", (unsigned)found);
    }
    return map;
}
