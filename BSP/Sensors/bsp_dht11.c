/**
  ******************************************************************************
  * @file    bsp_dht11.c
  * @brief   DHT11 温湿度传感器单总线驱动实现（数据脚 PD3）
  *
  *  调用约束：只能在任务上下文调用（含 18ms 阻塞 + 位采样轮询）。
  *  位时序用"测量高电平持续时间"判 0/1（阈值 50us），对中断抖动不敏感。
  *  数据脚由 bsp_dht11.h 的 DHT11_DATA_* 映射，切换引脚只需改该处。
  ******************************************************************************
  */
#include "bsp_dht11.h"

#define DHT11_CYCLES_PER_US     (SystemCoreClock / 1000000u)   /* 168 */

/* ---------------------------- DWT 微秒延时 ------------------------------- */
uint8_t dht11_init(void)
{
    /* PD3 由 CubeMX 配成上拉推挽输出（标签 DHT11），这里只需使能 DWT */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
    if ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) == 0)
    {
        return 1;                            /* 内核不支持/未生效 */
    }
    return 0;
}

static void dht11_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    while ((DWT->CYCCNT - start) < us * DHT11_CYCLES_PER_US)
    {
    }
}

/* ---------------------------- 方向切换（MODER） --------------------------- */
static void dht11_mode_output(void)
{
    uint32_t pos = POSITION_VAL(DHT11_DATA_Pin);
    DHT11_DATA_GPIO_Port->MODER = (DHT11_DATA_GPIO_Port->MODER & ~(3UL << (pos * 2u)))
                                |  (1UL << (pos * 2u));       /* 01: 输出 */
    HAL_GPIO_WritePin(DHT11_DATA_GPIO_Port, DHT11_DATA_Pin, GPIO_PIN_SET);
}

static void dht11_mode_input(void)
{
    uint32_t pos = POSITION_VAL(DHT11_DATA_Pin);
    DHT11_DATA_GPIO_Port->MODER &= ~(3UL << (pos * 2u));      /* 00: 输入（保留上拉） */
}

/* ---------------------------- 电平等待（带超时） -------------------------- */
/* 等待数据线变为指定电平，超时返回 1 */
static uint8_t dht11_wait(GPIO_PinState level, uint32_t timeout_us)
{
    uint32_t start = DWT->CYCCNT;
    while (HAL_GPIO_ReadPin(DHT11_DATA_GPIO_Port, DHT11_DATA_Pin) != level)
    {
        if ((DHT11_CYCLES_PER_US != 0u) &&
            ((DWT->CYCCNT - start) > timeout_us * DHT11_CYCLES_PER_US))
        {
            return 1;
        }
    }
    return 0;
}

/* ---------------------------- 读取一次 ------------------------------------ */
uint8_t dht11_read(dht11_data_t *out)
{
    uint8_t bytes[5] = {0};
    uint8_t i;

    /* 1. 起始信号：拉低 ≥18ms → 拉高 30us → 释放总线 */
    dht11_mode_output();
    HAL_GPIO_WritePin(DHT11_DATA_GPIO_Port, DHT11_DATA_Pin, GPIO_PIN_RESET);
    dht11_us(20000);
    HAL_GPIO_WritePin(DHT11_DATA_GPIO_Port, DHT11_DATA_Pin, GPIO_PIN_SET);
    dht11_us(30);
    dht11_mode_input();

    /* 2. DHT 响应：低 80us + 高 80us */
    if (dht11_wait(GPIO_PIN_RESET, 100) ||
        dht11_wait(GPIO_PIN_SET,   100) ||
        dht11_wait(GPIO_PIN_RESET, 100))
    {
        dht11_mode_output();                 /* 恢复空闲态，避免总线悬空 */
        return DHT11_ERR_NO_SENSOR;
    }

    /* 3. 读取 40bit：每 bit 以 50us 低电平开头 */
    for (i = 0; i < 40; i++)
    {
        if (dht11_wait(GPIO_PIN_SET,   80))          /* 等高电平开始 */
        {
            dht11_mode_output();
            return DHT11_ERR_NO_SENSOR;
        }
        uint32_t t0 = DWT->CYCCNT;
        if (dht11_wait(GPIO_PIN_RESET, 100))         /* 等高电平结束 */
        {
            dht11_mode_output();
            return DHT11_ERR_NO_SENSOR;
        }
        uint32_t high_us = (DWT->CYCCNT - t0) / DHT11_CYCLES_PER_US;

        bytes[i / 8u] <<= 1;
        if (high_us > 50)                             /* 0≈26~28us，1≈70us */
        {
            bytes[i / 8u] |= 1;
        }
    }

    /* 4. 恢复总线空闲态（推挽输出、高电平） */
    dht11_mode_output();

    /* 5. 校验 */
    if ((uint8_t)(bytes[0] + bytes[1] + bytes[2] + bytes[3]) != bytes[4])
    {
        return DHT11_ERR_CHECKSUM;
    }

    out->humi_int = bytes[0];
    out->humi_dec = bytes[1];
    out->temp_int = bytes[2];
    out->temp_dec = bytes[3];
    return DHT11_OK;
}
