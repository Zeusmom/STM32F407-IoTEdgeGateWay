/**
  ******************************************************************************
  * @file    bsp_bmp280.c
  * @brief   BMP280 气压传感器驱动（I2C2 寄存器寻址 + 数据手册整数补偿算法）
  *
  *  流程：读芯片 ID(0xD0) → 软复位(0xE0=0xB6) → 读 24 字节校准系数(0x88~0xA1)
  *        → 配置 0xF5(待机 500ms + 滤波 x4) → 0xF4(温压 x1 + Normal 模式)
  *        → 每拍直接读 0xF7 起 6 字节（Normal 模式无需触发等待）
  *
  *  补偿运算严格按数据手册：温度 int32、气压 int64（用 64 位避免精度崩塌）。
  ******************************************************************************
  */
#include "bsp_sensor_i2c.h"
#include "bsp_bmp280.h"
#include "main.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"


#define BMP280_ADDR_W       (BMP280_ADDR7 << 1)
#define BMP280_I2C_TIMEOUT  50u

#define BMP280_REG_ID       0xD0u
#define BMP280_REG_RESET    0xE0u
#define BMP280_REG_CALIB    0x88u
#define BMP280_REG_CONFIG   0xF5u
#define BMP280_REG_CTRL     0xF4u
#define BMP280_REG_DATA     0xF7u

#define BMP280_ID_BMP280    0x58u
#define BMP280_ID_BME280    0x60u   /* 同系列，气压算法一致，放宽判断 */

/* 校准系数（读入时统一扩成 int32，便于补偿运算） */
static int32_t s_dig_T1, s_dig_T2, s_dig_T3;
static int32_t s_dig_P1, s_dig_P2, s_dig_P3, s_dig_P4, s_dig_P5;
static int32_t s_dig_P6, s_dig_P7, s_dig_P8, s_dig_P9;

static int32_t s_t_fine;            /* 温度补偿中间量，气压补偿要用 */

/* 运行时确定的写地址与芯片 ID（SDO 接 GND=0x76，接 VCC/悬空=0x77，自动探测） */
static uint8_t s_addr_w   = (BMP280_ADDR7 << 1);
static uint8_t s_chip_id;

static int bmp280_write_reg(uint8_t reg, uint8_t val)
{
    return (HAL_I2C_Mem_Write(SENSOR_I2C, s_addr_w, reg, I2C_MEMADD_SIZE_8BIT,
                              &val, 1u, BMP280_I2C_TIMEOUT) == HAL_OK) ? 0 : -1;
}

static int bmp280_read_regs(uint8_t reg, uint8_t *buf, uint16_t len)
{
    return (HAL_I2C_Mem_Read(SENSOR_I2C, s_addr_w, reg, I2C_MEMADD_SIZE_8BIT,
                             buf, len, BMP280_I2C_TIMEOUT) == HAL_OK) ? 0 : -1;
}

static int16_t le16(const uint8_t *p)
{
    return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

int bmp280_init(void)
{
    uint8_t id = 0u;
    uint8_t cal[24];
    static const uint8_t addr_cand[2] = { (uint8_t)(0x76u << 1), (uint8_t)(0x77u << 1) };
    uint8_t i;

    /* 地址自动探测：SDO 接 GND → 0x76；接 VCC 或悬空 → 0x77。
     * 探测失败时 s_chip_id 保持 0，便于上层打印诊断信息 */
    s_chip_id = 0u;
    for (i = 0u; i < 2u; i++)
    {
        if (HAL_I2C_Mem_Read(SENSOR_I2C, addr_cand[i], BMP280_REG_ID, I2C_MEMADD_SIZE_8BIT,
                             &id, 1u, BMP280_I2C_TIMEOUT) == HAL_OK)
        {
            s_addr_w  = addr_cand[i];
            s_chip_id = id;
            break;
        }
    }
    if (s_chip_id == 0u)
    {
        return -1;                        /* 两个地址都无应答：供电/接线/上拉 */
    }
    if ((s_chip_id != BMP280_ID_BMP280) && (s_chip_id != BMP280_ID_BME280))
    {
        return -2;                        /* 有应答但型号不符（可能是 BMP180/其他芯片） */
    }

    if (bmp280_write_reg(BMP280_REG_RESET, 0xB6u) != 0)
    {
        return -1;
    }
    vTaskDelay(pdMS_TO_TICKS(5));          /* 软复位后需 ≥2ms 才能访问 */

    if (bmp280_read_regs(BMP280_REG_CALIB, cal, sizeof(cal)) != 0)
    {
        return -1;
    }

    s_dig_T1 = (int32_t)((uint16_t)cal[0] | ((uint16_t)cal[1] << 8));
    s_dig_T2 = (int32_t)le16(&cal[2]);
    s_dig_T3 = (int32_t)le16(&cal[4]);
    s_dig_P1 = (int32_t)((uint16_t)cal[6] | ((uint16_t)cal[7] << 8));
    s_dig_P2 = (int32_t)le16(&cal[8]);
    s_dig_P3 = (int32_t)le16(&cal[10]);
    s_dig_P4 = (int32_t)le16(&cal[12]);
    s_dig_P5 = (int32_t)le16(&cal[14]);
    s_dig_P6 = (int32_t)le16(&cal[16]);
    s_dig_P7 = (int32_t)le16(&cal[18]);
    s_dig_P8 = (int32_t)le16(&cal[20]);
    s_dig_P9 = (int32_t)le16(&cal[22]);

    /* 0xF5：待机 500ms(bit7:5=100) + IIR 滤波 x4(bit4:2=010) */
    if (bmp280_write_reg(BMP280_REG_CONFIG, 0x88u) != 0)
    {
        return -1;
    }
    /* 0xF4：温度 x1(bit7:5=001) + 气压 x1(bit4:2=001) + Normal(bit1:0=11) */
    if (bmp280_write_reg(BMP280_REG_CTRL, 0x27u) != 0)
    {
        return -1;
    }
    return 0;
}

/* 温度补偿（数据手册 BMP280_compensate_T_int32），返回 0.01℃ */
static int32_t bmp280_compensate_T(int32_t adc_T)
{
    int32_t var1, var2;

    var1 = ((((adc_T >> 3) - (s_dig_T1 << 1))) * s_dig_T2) >> 11;
    var2 = (((((adc_T >> 4) - s_dig_T1) * ((adc_T >> 4) - s_dig_T1)) >> 12) * s_dig_T3) >> 14;

    s_t_fine = var1 + var2;
    return (s_t_fine * 5 + 128) >> 8;
}

/* 气压补偿（数据手册 BMP280_compensate_P_int64），返回 Pa */
static uint32_t bmp280_compensate_P(int32_t adc_P)
{
    int64_t var1, var2, p;

    var1 = ((int64_t)s_t_fine) - 128000;
    var2 = var1 * var1 * (int64_t)s_dig_P6;
    var2 = var2 + ((var1 * (int64_t)s_dig_P5) << 17);
    var2 = var2 + (((int64_t)s_dig_P4) << 35);
    var1 = ((var1 * var1 * (int64_t)s_dig_P3) >> 8) + ((var1 * (int64_t)s_dig_P2) << 12);
    var1 = (((((int64_t)1) << 47) + var1)) * ((int64_t)s_dig_P1) >> 33;

    if (var1 == 0)
    {
        return 0u;                       /* 避免除零（校准数据异常） */
    }

    p = 1048576 - adc_P;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (((int64_t)s_dig_P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (((int64_t)s_dig_P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (((int64_t)s_dig_P7) << 4);

    /* 手册注：上式返回值是 Q24.8 定点（24 位整数 + 8 位小数），
     * 例如 24674867 表示 24674867/256 = 96386.2 Pa。
     * 必须右移 8 位才是整数 Pa，否则数值会被放大 256 倍。 */
    return (uint32_t)(p >> 8);
}

int bmp280_read(uint32_t *press_pa, int16_t *temp_x10)
{
    uint8_t  d[6];
    int32_t  adc_P, adc_T;
    uint32_t pa;
    int32_t  t;

    if (press_pa == NULL || temp_x10 == NULL)
    {
        return -1;
    }
    if (bmp280_read_regs(BMP280_REG_DATA, d, sizeof(d)) != 0)
    {
        return -1;
    }

    adc_P = (int32_t)(((uint32_t)d[0] << 12) | ((uint32_t)d[1] << 4) | ((uint32_t)d[2] >> 4));
    adc_T = (int32_t)(((uint32_t)d[3] << 12) | ((uint32_t)d[4] << 4) | ((uint32_t)d[5] >> 4));

    /* 必须先计算同一帧的温度补偿中间量，随后计算气压时会读取该值。 */
    t  = bmp280_compensate_T(adc_T);     /* 0.01℃ */
    pa = bmp280_compensate_P(adc_P);
    if (pa == 0u)
    {
        return -2;
    }

    *press_pa  = pa;
    *temp_x10  = (int16_t)(t / 10);      /* 0.01℃ → 0.1℃ */
    return 0;
}

uint8_t bmp280_chip_id(void)
{
    return s_chip_id;                     /* 0=I2C 无应答；0x58/0x60=正常 */
}
