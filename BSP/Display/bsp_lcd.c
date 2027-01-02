/**
  ******************************************************************************
  * @file    bsp_lcd.c
  * @brief   2.8" TFTLCD 驱动实现（ILI9341，FSMC Bank1 NE4，16bit 8080）
  *
  *  - 命令/数据地址照开发板手册第 5 章，RS=A12(PG2)
  *  - 读 ID 时临时放慢 FSMC DATAST（CubeMX 单组时序读写共用，10 对读偏紧），读完恢复
  *  - 初始化延时用 HAL_Delay（TIM6 时基），仅在任务启动时执行一次
  ******************************************************************************
  */
#include "bsp_lcd.h"

/* FSMC Bank1.sector4：A12=0 命令 / A12=1 数据（内部地址右移一位） */
#define LCD_CMD_REG     (*(volatile uint16_t *)0x6C001FFEu)
#define LCD_DAT_REG     (*(volatile uint16_t *)0x6C002000u)

/* FSMC_Bank1->BTCR[7] = Bank4 BTR；DATAST 位域 = bit8~15 */
#define LCD_BTR4        (FSMC_Bank1->BTCR[7])
#define LCD_DATAST_MASK 0x0000FF00u
#define LCD_READ_DATAST 0x3Cu          /* 60 HCLK ≈ 360ns，满足 ILI9341 读周期 */

static void lcd_wr_cmd(uint16_t cmd)
{
    LCD_CMD_REG = cmd;
}

static void lcd_wr_dat(uint16_t dat)
{
    LCD_DAT_REG = dat;
}

static uint16_t lcd_rd_dat(void)
{
    return LCD_DAT_REG;
}

/* --------------------------- 初始化序列（表驱动） ------------------------- */
typedef struct
{
    uint8_t         cmd;
    uint8_t         nargs;
    uint8_t         delay_ms;
    const uint8_t  *args;
} lcd_init_item_t;

static const uint8_t s_seq_0xCF[] = {0x00, 0xC1, 0x30};
static const uint8_t s_seq_0xED[] = {0x64, 0x03, 0x12, 0x81};
static const uint8_t s_seq_0xE8[] = {0x85, 0x10, 0x7A};
static const uint8_t s_seq_0xCB[] = {0x39, 0x2C, 0x00, 0x34, 0x02};
static const uint8_t s_seq_0xF7[] = {0x20};
static const uint8_t s_seq_0xEA[] = {0x00, 0x00};
static const uint8_t s_seq_0xC0[] = {0x1B};
static const uint8_t s_seq_0xC1[] = {0x01};
static const uint8_t s_seq_0xC5[] = {0x30, 0x30};
static const uint8_t s_seq_0xC7[] = {0xB7};
static const uint8_t s_seq_0x36[] = {LCD_MADCTL_LANDSCAPE};   /* MADCTL：MV=1 横屏 320x240，BGR 顺序 */
static const uint8_t s_seq_0x3A[] = {0x55};   /* 每个像素按 RGB565 编码，占 16 位 */
static const uint8_t s_seq_0xB1[] = {0x00, 0x1A};
static const uint8_t s_seq_0xB6[] = {0x0A, 0xA2};
static const uint8_t s_seq_0xF2[] = {0x00};
static const uint8_t s_seq_0x26[] = {0x01};
static const uint8_t s_seq_0xE0[] = {0x0F, 0x2A, 0x28, 0x08, 0x0E, 0x08, 0x54, 0xA9,
                                     0x43, 0x0A, 0x0F, 0x00, 0x00, 0x00, 0x00};
static const uint8_t s_seq_0xE1[] = {0x00, 0x15, 0x17, 0x07, 0x11, 0x06, 0x2B, 0x56,
                                     0x3C, 0x05, 0x10, 0x0F, 0x3F, 0x3F, 0x0F};

static const lcd_init_item_t s_init_table[] =
{
    {0xCF, 3,  0, s_seq_0xCF},
    {0xED, 4,  0, s_seq_0xED},
    {0xE8, 3,  0, s_seq_0xE8},
    {0xCB, 5,  0, s_seq_0xCB},
    {0xF7, 1,  0, s_seq_0xF7},
    {0xEA, 2,  0, s_seq_0xEA},
    {0xC0, 1,  0, s_seq_0xC0},
    {0xC1, 1,  0, s_seq_0xC1},
    {0xC5, 2,  0, s_seq_0xC5},
    {0xC7, 1,  0, s_seq_0xC7},
    {0x36, 1,  0, s_seq_0x36},
    {0x3A, 1,  0, s_seq_0x3A},
    {0xB1, 2,  0, s_seq_0xB1},
    {0xB6, 2,  0, s_seq_0xB6},
    {0xF2, 1,  0, s_seq_0xF2},
    {0x26, 1,  0, s_seq_0x26},
    {0xE0, 15, 0, s_seq_0xE0},
    {0xE1, 15, 0, s_seq_0xE1},
    {0x11, 0,  120, NULL},     /* 退出休眠后必须等待 120 毫秒 */
    {0x29, 0,  20,  NULL},     /* 开启显示 */
};

/* ------------------------------ 基础接口 ---------------------------------- */
void lcd_backlight(uint8_t on)
{
    HAL_GPIO_WritePin(LCD_BL_GPIO_Port, LCD_BL_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

uint32_t lcd_read_id(uint8_t raw[5])
{
    /* CubeMX 单组 FSMC 时序读写共用，DATAST=10 对读偏紧 → 临时调慢 */
    uint32_t saved = LCD_BTR4;
    LCD_BTR4 = (saved & ~LCD_DATAST_MASK) | (LCD_READ_DATAST << 8);
    __DSB();

    lcd_wr_cmd(0xD3);                 /* 读取控制器标识 */
    for (uint8_t i = 0; i < 5; i++)
    {
        raw[i] = (uint8_t)lcd_rd_dat();
    }

    LCD_BTR4 = saved;                 /* 恢复快速写时序 */
    __DSB();

    /* ILI9341 典型返回：首字节无效，随后为 0x00, 0x93, 0x41, 0x00 */
    return ((uint32_t)raw[2] << 8) | (uint32_t)raw[3];
}

void lcd_init(void)
{
    lcd_backlight(0);
    HAL_Delay(50);                    /* 等屏上电稳定（RESET 与 NRST 共用，已随 MCU 复位） */

    for (uint32_t i = 0; i < sizeof(s_init_table) / sizeof(s_init_table[0]); i++)
    {
        const lcd_init_item_t *it = &s_init_table[i];
        lcd_wr_cmd(it->cmd);
        for (uint8_t j = 0; j < it->nargs; j++)
        {
            lcd_wr_dat(it->args[j]);
        }
        if (it->delay_ms != 0)
        {
            HAL_Delay(it->delay_ms);
        }
    }

    lcd_backlight(1);
    lcd_clear(LCD_BLACK);
}

void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    lcd_wr_cmd(0x2A);                 /* 设置起始列和结束列 */
    lcd_wr_dat(x0 >> 8); lcd_wr_dat(x0 & 0xFFu);
    lcd_wr_dat(x1 >> 8); lcd_wr_dat(x1 & 0xFFu);

    lcd_wr_cmd(0x2B);                 /* 设置起始行和结束行 */
    lcd_wr_dat(y0 >> 8); lcd_wr_dat(y0 & 0xFFu);
    lcd_wr_dat(y1 >> 8); lcd_wr_dat(y1 & 0xFFu);

    lcd_wr_cmd(0x2C);                 /* 开始向指定窗口写入像素 */
}

void lcd_draw_point(uint16_t x, uint16_t y, uint16_t color)
{
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT)
    {
        return;
    }
    lcd_set_window(x, y, x, y);
    lcd_wr_dat(color);
}

/* 窗口两端均包含在绘制范围内，调用方按行连续提供像素，写完后才可复用缓冲区。 */
void lcd_blit(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, const uint16_t *pixels)
{
    if (pixels == NULL || x0 > x1 || y0 > y1 || x1 >= LCD_WIDTH || y1 >= LCD_HEIGHT)
    {
        return;
    }

    uint32_t total = (uint32_t)(x1 - x0 + 1u) * (uint32_t)(y1 - y0 + 1u);
    lcd_set_window(x0, y0, x1, y1);
    for (uint32_t i = 0; i < total; i++)
    {
        LCD_DAT_REG = pixels[i];
    }
}

void lcd_fill(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
    if (x0 > x1 || y0 > y1 || x1 >= LCD_WIDTH || y1 >= LCD_HEIGHT)
    {
        return;
    }

    uint32_t total = (uint32_t)(x1 - x0 + 1u) * (uint32_t)(y1 - y0 + 1u);
    lcd_set_window(x0, y0, x1, y1);
    for (uint32_t i = 0; i < total; i++)
    {
        lcd_wr_dat(color);
    }
}

void lcd_clear(uint16_t color)
{
    lcd_fill(0, 0, LCD_WIDTH - 1u, LCD_HEIGHT - 1u, color);
}
