/**
  ******************************************************************************
  * @file    bsp_i2c_at24c02.c
  * @brief   AT24C02 EEPROM 驱动实现（软件 I2C，约 100kHz）
  *
  *  开漏+上拉配置：写 1 即释放总线（靠上拉回高），无需切换输入方向；
  *  读 SDA 直接读 IDR。位间隔 5us（≈100kHz），留足 AT24C02 时序余量。
  ******************************************************************************
  */
#include "bsp_i2c_at24c02.h"
#include "FreeRTOS.h"
#include "task.h"

#define AT24C02_DEV_W    0xA0u
#define AT24C02_DEV_R    0xA1u

#define IIC_SCL_H()  HAL_GPIO_WritePin(IIC_SCL_GPIO_Port, IIC_SCL_Pin, GPIO_PIN_SET)
#define IIC_SCL_L()  HAL_GPIO_WritePin(IIC_SCL_GPIO_Port, IIC_SCL_Pin, GPIO_PIN_RESET)
#define IIC_SDA_H()  HAL_GPIO_WritePin(IIC_SDA_GPIO_Port, IIC_SDA_Pin, GPIO_PIN_SET)
#define IIC_SDA_L()  HAL_GPIO_WritePin(IIC_SDA_GPIO_Port, IIC_SDA_Pin, GPIO_PIN_RESET)
#define IIC_SDA_RD() HAL_GPIO_ReadPin(IIC_SDA_GPIO_Port, IIC_SDA_Pin)

/* ---------------------------- DWT 微秒延时 -------------------------------- */
static void at24_dwt_enable(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void i2c_delay(void)   /* 半位周期 ≈5us → 100kHz */
{
    uint32_t start = DWT->CYCCNT;
    uint32_t cyc = SystemCoreClock / 200000u;   /* 半个时钟周期约五微秒 */
    uint32_t guard = 0u;

    /* CYCCNT 未使能时计数恒为 0，(0 - 0) < cyc 永远成立 → 死循环。
     * 加 guard 兜底：即便 DWT 被意外关闭，延时也一定会结束。 */
    while ((DWT->CYCCNT - start) < cyc)
    {
        if (++guard > 100000u)
        {
            break;
        }
    }
}

/* ---------------------------- I2C 基础时序 -------------------------------- */
static void i2c_start(void)
{
    IIC_SDA_H();
    IIC_SCL_H();
    i2c_delay();
    IIC_SDA_L();          /* SCL 高时 SDA 下降沿 = START */
    i2c_delay();
    IIC_SCL_L();
    i2c_delay();
}

static void i2c_stop(void)
{
    IIC_SCL_L();
    IIC_SDA_L();
    i2c_delay();
    IIC_SCL_H();          /* SCL 高时 SDA 上升沿 = STOP */
    i2c_delay();
    IIC_SDA_H();
    i2c_delay();
}

/* 写 1 字节，返回 0=收到 ACK，1=NACK/无器件 */
static uint8_t i2c_write_byte(uint8_t b)
{
    uint8_t i;

    for (i = 0; i < 8; i++)
    {
        if (b & 0x80u) { IIC_SDA_H(); } else { IIC_SDA_L(); }
        b <<= 1;
        i2c_delay();
        IIC_SCL_H();      /* 主机释放 SCL，从机在此时采样 */
        i2c_delay();
        IIC_SCL_L();
        i2c_delay();
    }

    /* 第 9 位：读 ACK */
    IIC_SDA_H();          /* 释放 SDA */
    i2c_delay();
    IIC_SCL_H();
    i2c_delay();
    uint8_t nack = (IIC_SDA_RD() == GPIO_PIN_SET) ? 1u : 0u;
    IIC_SCL_L();
    i2c_delay();
    return nack;
}

/* 读 1 字节，ack=1 发 ACK 继续，ack=0 发 NACK 结束 */
static uint8_t i2c_read_byte(uint8_t ack)
{
    uint8_t i, b = 0;

    IIC_SDA_H();          /* 释放 SDA */
    for (i = 0; i < 8; i++)
    {
        b <<= 1;
        i2c_delay();
        IIC_SCL_H();
        i2c_delay();
        if (IIC_SDA_RD() == GPIO_PIN_SET) { b |= 1u; }
        IIC_SCL_L();
        i2c_delay();
    }

    if (ack) { IIC_SDA_L(); } else { IIC_SDA_H(); }
    i2c_delay();
    IIC_SCL_H();
    i2c_delay();
    IIC_SCL_L();
    i2c_delay();
    IIC_SDA_H();          /* 释放 SDA */
    return b;
}

/* ---------------------------- 接口 ---------------------------------------- */
uint8_t at24c02_init(void)
{
    at24_dwt_enable();
    IIC_SCL_H();          /* 总线空闲态 */
    IIC_SDA_H();
    i2c_delay();
    return AT24C02_OK;
}

uint8_t at24c02_read(uint8_t addr, uint8_t *buf, uint16_t len)
{
    at24_dwt_enable();   /* 惰性使能：不依赖上层是否调过 at24c02_init() */

    if (buf == NULL || len == 0)
    {
        return AT24C02_ERR_PARAM;
    }

    /* 设置读地址 */
    i2c_start();
    if (i2c_write_byte(AT24C02_DEV_W))
    {
        i2c_stop();
        return AT24C02_ERR_ACK;
    }
    if (i2c_write_byte(addr))
    {
        i2c_stop();
        return AT24C02_ERR_ACK;
    }

    /* 保持总线占用，发出重复起始条件后转入读模式 */
    i2c_start();
    if (i2c_write_byte(AT24C02_DEV_R))
    {
        i2c_stop();
        return AT24C02_ERR_ACK;
    }

    for (uint16_t i = 0; i < len; i++)
    {
        buf[i] = i2c_read_byte((i < (len - 1)) ? 1u : 0u);   /* 最后一字节 NACK */
    }
    i2c_stop();
    return AT24C02_OK;
}

/* 页写越过八字节边界会回卷到本页起点，因此每轮最多写到当前页的最后一个字节。 */
uint8_t at24c02_write(uint8_t addr, const uint8_t *buf, uint16_t len)
{
    at24_dwt_enable();   /* 惰性使能：不依赖上层是否调过 at24c02_init() */

    if (buf == NULL || len == 0)
    {
        return AT24C02_ERR_PARAM;
    }

    while (len > 0u)
    {
        uint16_t page_off = addr % AT24C02_PAGE_SIZE;
        uint16_t chunk = AT24C02_PAGE_SIZE - page_off;
        if (chunk > len)
        {
            chunk = len;
        }

        i2c_start();
        if (i2c_write_byte(AT24C02_DEV_W))
        {
            i2c_stop();
            return AT24C02_ERR_ACK;
        }
        if (i2c_write_byte(addr))
        {
            i2c_stop();
            return AT24C02_ERR_ACK;
        }
        for (uint16_t i = 0; i < chunk; i++)
        {
            if (i2c_write_byte(buf[i]))
            {
                i2c_stop();
                return AT24C02_ERR_ACK;
            }
        }
        i2c_stop();

        /* ACK 轮询等待内部写周期完成（tWR≈5ms，最多等 20ms） */
        uint8_t ready = 0;
        for (uint8_t poll = 0; poll < 40; poll++)
        {
            vTaskDelay(1);
            i2c_start();
            if (i2c_write_byte(AT24C02_DEV_W) == 0u)
            {
                ready = 1;
                break;
            }
        }
        i2c_stop();
        if (!ready)
        {
            return AT24C02_ERR_ACK;
        }

        addr += (uint8_t)chunk;
        buf  += chunk;
        len  -= chunk;
    }
    return AT24C02_OK;
}
