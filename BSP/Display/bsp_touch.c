/**
  ******************************************************************************
  * @file    bsp_touch.c
  * @brief   XPT2046 电阻触摸驱动实现
  *
  *  时序（软件 SPI，DCLK 空闲低）：
  *    拉低 CS → 8bit 命令（上升沿锁存）→ 连续读 16bit（下降沿后采样）
  *    12bit 转换结果左对齐，raw16 >> 4 得到 ADC 值
  *  命令：0x90 读 X，0xD0 读 Y（12bit 差分模式）
  *
  *  校准：四点仿射最小二乘拟合
  *    x_screen = ax*adx + bx*ady + cx
  *    y_screen = ay*adx + by*ady + cy
  *  参数（6 个 float）+ magic + CRC16 存 AT24C02 @0x20
  ******************************************************************************
  */
#include "bsp_touch.h"
#include "bsp_i2c_at24c02.h"
#include "bsp_gpio.h"
#include "bsp_lcd.h"
#include "bsp_log.h"
#include "FreeRTOS.h"
#include "task.h"
#include <math.h>
#include <string.h>

/* --------------------------- 软件 SPI 底层 ------------------------------- */
#define TP_CLK_LOW()     HAL_GPIO_WritePin(T_CLK_GPIO_Port, T_CLK_Pin, GPIO_PIN_RESET)
#define TP_CLK_HIGH()    HAL_GPIO_WritePin(T_CLK_GPIO_Port, T_CLK_Pin, GPIO_PIN_SET)
#define TP_MOSI(v)       HAL_GPIO_WritePin(T_MOSI_GPIO_Port, T_MOSI_Pin, \
                                           (v) ? GPIO_PIN_SET : GPIO_PIN_RESET)
#define TP_MISO_HIGH()   (HAL_GPIO_ReadPin(T_MISO_GPIO_Port, T_MISO_Pin) == GPIO_PIN_SET)
#define TP_CS_LOW()      HAL_GPIO_WritePin(T_CS_GPIO_Port, T_CS_Pin, GPIO_PIN_RESET)
#define TP_CS_HIGH()     HAL_GPIO_WritePin(T_CS_GPIO_Port, T_CS_Pin, GPIO_PIN_SET)

static void tp_delay(void)
{
    /* 数百 kHz 软件时钟：HAL 调用开销 + 短空转，对 XPT2046（max 2.5MHz）足够 */
    for (volatile int i = 0; i < 6; i++)
    {
        __NOP();
    }
}

static void tp_write_byte(uint8_t cmd)
{
    for (int8_t i = 7; i >= 0; i--)
    {
        TP_CLK_LOW();
        TP_MOSI((cmd & (uint8_t)(1u << i)) != 0u);
        tp_delay();
        TP_CLK_HIGH();          /* 上升沿锁存命令位 */
        tp_delay();
    }
}

/* 与裸机板验驱动一致：发送 8bit 命令后完整读 16bit，不额外插入 BUSY 周期。
 * DOUT 在下降沿更新，主机在下降沿之后采样；12bit 结果左对齐在 raw16 中。 */
static uint16_t tp_read_data(uint8_t cmd)
{
    uint16_t raw = 0;

    TP_CS_LOW();
    tp_delay();                 /* CS 建立 */
    tp_write_byte(cmd);

    for (int8_t i = 15; i >= 0; i--)
    {
        TP_CLK_LOW();
        tp_delay();
        raw = (uint16_t)((raw << 1) | (TP_MISO_HIGH() ? 1u : 0u));
        TP_CLK_HIGH();
        tp_delay();
    }

    TP_CS_HIGH();
    tp_delay();
    return raw;
}

/* ------------------------------ 滤波 ------------------------------------- */
#define TP_SAMPLE_N     8u
#define TP_ADC_MIN      80u
#define TP_ADC_MAX      4000u

/* 不依赖 PENIRQ：无接触时本板典型值为 X=2047、Y=0，Y=0 必须判为释放。 */
static uint8_t tp_contact_valid(uint16_t x, uint16_t y)
{
    return (x > TP_ADC_MIN && x < TP_ADC_MAX &&
            y > TP_ADC_MIN && y < TP_ADC_MAX) ? 1u : 0u;
}

uint8_t touch_is_pressed(void)
{
    int16_t x, y;
    return (touch_read_fast(&x, &y) == 0) ? TOUCH_PRESSED : TOUCH_RELEASED;
}

/* raw16 的 bit15~4 为左对齐的 12bit 转换结果。 */
static uint16_t tp_read_channel(uint8_t cmd)
{
    return (uint16_t)(tp_read_data(cmd) >> 4);
}

uint8_t touch_read_fast(int16_t *adx, int16_t *ady)
{
    uint16_t x = tp_read_channel(0x90u);
    uint16_t y = tp_read_channel(0xD0u);

    /* 裸机 T2 已验证 dummy=0 可读，不再丢弃转换或读取上一帧。 */
    if (!tp_contact_valid(x, y))
    {
        return 1;
    }
    *adx = (int16_t)x;
    *ady = (int16_t)y;
    return 0;
}

uint8_t touch_read_raw(int16_t *adx, int16_t *ady)
{
    uint16_t kept = 0;
    uint32_t sumx = 0, sumy = 0;
    uint16_t minx = 0xFFFF, maxx = 0, miny = 0xFFFF, maxy = 0;
    uint16_t x = tp_read_channel(0x90u);
    uint16_t y = tp_read_channel(0xD0u);

    /* 先用一对 ADC 值判断接触，轻按时 PENIRQ 仍为高也不能在这里丢点。 */
    if (!tp_contact_valid(x, y))
    {
        return 1;
    }

    /* 多采几个候选：抬手/浮空读数丢弃重采；连续有效采样同时起到按下消抖作用。 */
    for (uint16_t n = 0; n < (TP_SAMPLE_N + 4u) && kept < TP_SAMPLE_N; n++)
    {
        x = tp_read_channel(0x90u);
        y = tp_read_channel(0xD0u);

        if (!tp_contact_valid(x, y))
        {
            continue;
        }
        if (x < minx) { minx = x; }
        if (x > maxx) { maxx = x; }
        if (y < miny) { miny = y; }
        if (y > maxy) { maxy = y; }
        sumx += x;
        sumy += y;
        kept++;
        vTaskDelay(1);
    }

    /* 有效样本不足 / 抖动过大（滚动、斜划、半途抬手）整批丢弃 */
    if (kept < TP_SAMPLE_N || (maxx - minx) > 120u || (maxy - miny) > 120u)
    {
        return 1;
    }

    /* 剔除 min/max 各一个后取平均，抗单点毛刺 */
    *adx = (int16_t)((sumx - minx - maxx) / (kept - 2u));
    *ady = (int16_t)((sumy - miny - maxy) / (kept - 2u));
    return 0;
}

/* --------------------------- 校准参数存取 -------------------------------- */
#define CAL_EE_ADDR     0x20u      /* AT24C02: 0x00~0x07 为自检区，避开 */
#define CAL_MAGIC_BASE  0xCA1BF010u   /* v4：16bit 读帧修正，作废旧时序生成的校准参数 */
/* magic 混入显示方向：MADCTL 改动后旧参数自动失效，开机自动重校准，
 * 无需按键触发 */
#define CAL_MAGIC       (CAL_MAGIC_BASE ^ (uint32_t)LCD_MADCTL_LANDSCAPE)
#define CAL_SIZE        (4u + 6u * 4u + 2u)   /* magic + 6*float + crc16 = 30B */

typedef struct
{
    uint32_t magic;
    float    ax, bx, cx;       /* x_screen = ax*adx + bx*ady + cx */
    float    ay, by, cy;       /* y_screen = ay*adx + by*ady + cy */
    uint16_t crc;
} touch_calib_t;

static touch_calib_t s_cal;
static uint8_t       s_cal_valid = 0;

static uint16_t cal_crc16(const uint8_t *p, uint32_t len)
{
    uint16_t crc = 0xFFFF;
    while (len--)
    {
        crc ^= (uint16_t)(*p++);
        for (uint8_t i = 0; i < 8; i++)
        {
            crc = (crc & 1u) ? (crc >> 1) ^ 0xA001u : crc >> 1;
        }
    }
    return crc;
}

static void cal_save(void)
{
    uint8_t buf[CAL_SIZE];
    buf[0] = (uint8_t)(CAL_MAGIC >> 24);
    buf[1] = (uint8_t)(CAL_MAGIC >> 16);
    buf[2] = (uint8_t)(CAL_MAGIC >> 8);
    buf[3] = (uint8_t)(CAL_MAGIC);
    (void)memcpy(&buf[4], &s_cal.ax, 6u * 4u);
    s_cal.crc = cal_crc16(buf, 4u + 6u * 4u);
    buf[28]  = (uint8_t)(s_cal.crc >> 8);
    buf[29]  = (uint8_t)(s_cal.crc);

    if (at24c02_write(CAL_EE_ADDR, buf, CAL_SIZE) != AT24C02_OK)
    {
        LOG_ERROR("[TOUCH] cal save FAIL: eeprom write error\r\n");
        return;
    }
    if (at24c02_read(CAL_EE_ADDR, buf, CAL_SIZE) != AT24C02_OK)
    {
        LOG_ERROR("[TOUCH] cal save FAIL: eeprom read error\r\n");
        return;
    }
    /* 读回再校验一次，确认 EEPROM 真的存住了 */
    uint16_t crc = (uint16_t)((buf[28] << 8) | buf[29]);
    s_cal_valid = (crc == cal_crc16(buf, 4u + 6u * 4u)) ? 1u : 0u;
    if (s_cal_valid == 0u)
    {
        LOG_ERROR("[TOUCH] cal save FAIL: verify mismatch\r\n");
    }
}

static uint8_t cal_load(void)
{
    uint8_t buf[CAL_SIZE];
    if (at24c02_read(CAL_EE_ADDR, buf, CAL_SIZE) != AT24C02_OK)
    {
        return 1;
    }
    uint32_t magic = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
                     ((uint32_t)buf[2] << 8)  | (uint32_t)buf[3];
    uint16_t crc = (uint16_t)((buf[28] << 8) | buf[29]);
    if (magic != CAL_MAGIC || crc != cal_crc16(buf, 4u + 6u * 4u))
    {
        return 1;
    }
    (void)memcpy(&s_cal.ax, &buf[4], 6u * 4u);
    s_cal_valid = 1;
    return 0;
}

/* ------------------------ 五点最小二乘校准 ------------------------------- */
/* 3x3 正规方程高斯消元，eps 防奇异 */
static int cal_solve3(float m[3][4], float v[3])
{
    for (uint8_t i = 0; i < 3; i++)
    {
        uint8_t p = i;
        for (uint8_t r = i + 1; r < 3; r++)
        {
            if (fabsf(m[r][i]) > fabsf(m[p][i])) { p = r; }
        }
        if (fabsf(m[p][i]) < 1e-6f) { return 1; }
        if (p != i)
        {
            for (uint8_t k = 0; k < 4; k++)
            {
                float t = m[i][k]; m[i][k] = m[p][k]; m[p][k] = t;
            }
        }
        for (uint8_t r = 0; r < 3; r++)
        {
            if (r != i)
            {
                float f = m[r][i] / m[i][i];
                for (uint8_t k = i; k < 4; k++)
                {
                    m[r][k] -= f * m[i][k];
                }
            }
        }
    }
    v[0] = m[0][3] / m[0][0];
    v[1] = m[1][3] / m[1][1];
    v[2] = m[2][3] / m[2][2];
    return 0;
}

/* 最小二乘拟合 x = a*adx + b*ady + c（y 方向同理），s 为屏幕坐标目标值数组，
 * n 为样本数（≥3，过定解） */
static int cal_fit(const int16_t adx[], const int16_t ady[],
                   const int16_t s[], uint8_t n, float *a, float *b, float *c)
{
    float m[3][4] = {0};
    /* 正规方程 (M^T M) v = M^T s，M 行 = [adx, ady, 1] */
    for (uint8_t i = 0; i < n; i++)
    {
        float x = (float)adx[i], y = (float)ady[i], s1 = (float)s[i];
        m[0][0] += x * x;  m[0][1] += x * y;  m[0][2] += x;     m[0][3] += x * s1;
        m[1][1] += y * y;  m[1][2] += y;      m[1][3] += y * s1;
        m[2][2] += 1.0f;   m[2][3] += s1;
    }
    m[1][0] = m[0][1];
    m[2][0] = m[0][2];
    m[2][1] = m[1][2];
    float v[3];
    if (cal_solve3(m, v) != 0) { return 1; }
    *a = v[0]; *b = v[1]; *c = v[2];
    return 0;
}

static void cal_draw_cross(int16_t cx, int16_t cy)
{
    for (int16_t d = -8; d <= 8; d++)
    {
        int16_t x = cx + d, y = cy + d;
        if (x >= 0 && x < (int16_t)LCD_WIDTH)  { lcd_draw_point((uint16_t)x, (uint16_t)cy, LCD_YELLOW); }
        if (y >= 0 && y < (int16_t)LCD_HEIGHT) { lcd_draw_point((uint16_t)cx, (uint16_t)y, LCD_YELLOW); }
    }
}

static void cal_clear_cross(int16_t cx, int16_t cy)
{
    for (int16_t d = -8; d <= 8; d++)
    {
        int16_t x = cx + d, y = cy + d;
        if (x >= 0 && x < (int16_t)LCD_WIDTH)  { lcd_draw_point((uint16_t)x, (uint16_t)cy, LCD_BLACK); }
        if (y >= 0 && y < (int16_t)LCD_HEIGHT) { lcd_draw_point((uint16_t)cx, (uint16_t)y, LCD_BLACK); }
    }
}

static void (*s_progress)(void);

void touch_set_progress_callback(void (*callback)(void))
{
    s_progress = callback;
}

static uint8_t cal_wait_release(void)
{
    uint8_t released = 0;

    /* PENIRQ 轻按时可能一直为高，释放检测同样只使用 ADC 有效范围。 */
    for (uint16_t t = 0; t < 1000u; t++)                     /* ≤3s 等释放 */
    {
        int16_t x, y;
        if (touch_read_fast(&x, &y) != 0)
        {
            released = 1;
            break;
        }
        if (s_progress && t % 100u == 0u) s_progress();
        vTaskDelay(pdMS_TO_TICKS(3));
    }
    return released ? 0u : 1u;
}

/* 校准点几何一致性检查：线性映射下 ADC 空间的相对关系必须与屏幕空间一致
 * （屏 y 大 → adc y 小，反向）。违反说明该点是垃圾样本，要求重按。
 * 布局：0 左上 1 右上 2 右下 3 左下 */
static uint8_t cal_point_sane(uint8_t idx, const int16_t *ax, const int16_t *ay)
{
    switch (idx)
    {
    case 1:
        return (ax[1] > ax[0]) ? 1u : 0u;                       /* 右上在左上之右 */
    case 2:
        return ((ax[2] > ax[1]) && (ay[2] < ay[1])) ? 1u : 0u;  /* 右下：x 增 y 减 */
    case 3:
        return ((ax[3] < ax[2]) && (ay[3] < ay[0])) ? 1u : 0u;  /* 左下：x 减 y 减 */
    default:
        return 1u;
    }
}

uint8_t touch_calibrate(void)
{
    /* 四点仿射校准：25 点裸机复测已确认全屏线性，中心点不再作为异常点排除。 */
    static const int16_t sx[4] = {20, 300, 300, 20};
    static const int16_t sy[4] = {20, 20, 220, 220};
    static const char *const name[4] =
        {"top-left", "top-right", "bottom-right", "bottom-left"};
    int16_t adx[4], ady[4];

    lcd_clear(LCD_BLACK);

    for (uint8_t i = 0; i < 4; i++)
    {
        uint8_t accepted = 0;
        while (!accepted)
        {
            cal_draw_cross(sx[i], sy[i]);   /* 先画当前十字（每轮重按都重画） */

            uint8_t got = 0;
            for (uint16_t t = 0; t < 10000u && !got; t++)      /* ≤30s 等按下 */
            {
                int16_t rx, ry;
                if (touch_read_raw(&rx, &ry) == 0)
                {
                    adx[i] = rx; ady[i] = ry;
                    got = 1;
                }
                if (s_progress && t % 100u == 0u) s_progress();
                vTaskDelay(pdMS_TO_TICKS(3));
            }
            if (!got)
            {
                LOG_WARN("[TOUCH] cal aborted (press timeout)\r\n");
                return 1;
            }

            if (cal_wait_release() != 0u)                      /* ≤3s 等释放 */
            {
                LOG_WARN("[TOUCH] cal aborted (release timeout, release within 3s)\r\n");
                return 1;
            }

            if (!cal_point_sane(i, adx, ady))
            {
                LOG_WARN("[TOUCH] point %u bad sample adc=(%d,%d), press the cross again\r\n",
                           (unsigned)(i + 1), adx[i], ady[i]);
                continue;                                      /* 松手后重画十字重按 */
            }
            accepted = 1;
        }
        cal_clear_cross(sx[i], sy[i]);
        LOG_DEBUG("[TOUCH] cal point %u/4 (%s): ok adc=(%d,%d)\r\n",
                   (unsigned)(i + 1), name[i], adx[i], ady[i]);
    }

    float ax, bx, cx, ay, by, cy;
    if (cal_fit(adx, ady, sx, 4, &ax, &bx, &cx) != 0 ||
        cal_fit(adx, ady, sy, 4, &ay, &by, &cy) != 0)
    {
        return 1;
    }

    /* 拟合自检：用参数反算各校准点屏幕坐标，任一点误差过大即判定存在
     * 离群样本（按压不稳/抬手污染），拒绝保存并要求重校准 */
    for (uint8_t i = 0; i < 4; i++)
    {
        float ex = ax * adx[i] + bx * ady[i] + cx - (float)sx[i];
        float ey = ay * adx[i] + by * ady[i] + cy - (float)sy[i];
        float err = sqrtf(ex * ex + ey * ey);
        if (err > 40.0f)
        {
            LOG_WARN("[TOUCH] cal quality poor @point %u (err=%upx), redo calibration\r\n",
                     (unsigned)(i + 1), (unsigned)(err + 0.5f));
            return 1;
        }
    }

    s_cal.ax = ax; s_cal.bx = bx; s_cal.cx = cx;
    s_cal.ay = ay; s_cal.by = by; s_cal.cy = cy;
    s_cal.magic = CAL_MAGIC;
    cal_save();

    LOG_INFO("[TOUCH] calibration saved to EEPROM\r\n");
    lcd_clear(LCD_BLACK);
    return s_cal_valid ? 0u : 1u;
}

/* ------------------------------ 对外接口 --------------------------------- */
uint8_t touch_init(void)
{
    TP_CS_HIGH();
    TP_CLK_LOW();

    /* 开机按住 KEY0 强制重校准（参数丢失时也会自动进） */
    if (KEY0_DOWN())
    {
        LOG_INFO("[TOUCH] KEY0 held, force recalibration\r\n");
        return touch_calibrate();
    }

    if (cal_load() != 0u)
    {
        LOG_INFO("[TOUCH] no valid calib data, start 4-point calibration\r\n");
        return touch_calibrate();
    }
    LOG_INFO("[TOUCH] calib loaded from EEPROM\r\n");
    return 0;
}

uint8_t touch_read(int16_t *x, int16_t *y)
{
    int16_t adx, ady;
    if (touch_read_raw(&adx, &ady) != 0u)
    {
        return 1;
    }

    if (!s_cal_valid)
    {
        *x = adx; *y = ady;   /* 未校准：直接给 ADC 原始值 */
        return 0;
    }

    *x = (int16_t)(s_cal.ax * adx + s_cal.bx * ady + s_cal.cx);
    *y = (int16_t)(s_cal.ay * adx + s_cal.by * ady + s_cal.cy);
    return 0;
}
