/**
  ******************************************************************************
  * @file    boot_main.c
  * @brief   网关引导入口：检查升级状态、校验应用向量表并跳转
  *
  * 运行在 HSI 16MHz，不依赖 HAL/FreeRTOS/LVGL。
  * 使用 SPI1 访问升级存储区，USART1 输出日志，PE3 指示错误。
  ******************************************************************************
  */

#include "stm32f4xx.h"
#include "boot_ota.h"
#include "boot_w25q.h"
#include <stdint.h>

#define APP_ADDR        0x08010000U
#define APP_END         0x08100000U
#define BOOT_SRAM_BASE  0x20000000U
#define BOOT_SRAM_END   0x20020000U

/* startup_stm32f407zgtx.s 会调用 SystemInit；Bootloader 保持 HSI 16MHz，无需配置 */
void SystemInit(void)
{
}

/* 启动文件的向量表沿用应用工程，带 FreeRTOS 的三个异常入口；
 * Bootloader 不启动调度器，这里给空实现满足链接。 */
void vPortSVCHandler(void)
{
}

void xPortPendSVHandler(void)
{
}

void xPortSysTickHandler(void)
{
}

static void boot_uart_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;

    /* PA9、PA10 使用第七复用功能，分别对应串口发送和接收。 */
    GPIOA->MODER = (GPIOA->MODER & ~((3U << 18) | (3U << 20)))
                 | (2U << 18) | (2U << 20);
    GPIOA->AFR[1] = (GPIOA->AFR[1] & ~((0xFU << 4) | (0xFU << 8)))
                  | (7U << 4) | (7U << 8);

    /* HSI 16MHz / 115200，16 倍过采样：USARTDIV = 8.6806 -> BRR = 0x8B */
    USART1->BRR = 0x8BU;
    USART1->CR1 = USART_CR1_TE | USART_CR1_UE;
}

static void boot_putc(char c)
{
    while ((USART1->SR & USART_SR_TXE) == 0U)
    {
    }
    USART1->DR = (uint32_t)(uint8_t)c;
}

void boot_puts(const char *s)
{
    while (*s != '\0')
    {
        boot_putc(*s++);
    }
}

void boot_puthex(uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    int i;
    for (i = 28; i >= 0; i -= 4)
    {
        boot_putc(hex[(v >> (uint32_t)i) & 0xFU]);
    }
}

static void boot_led_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOEEN;
    GPIOE->MODER = (GPIOE->MODER & ~(3U << 6)) | (1U << 6); /* PE3 输出 */
    GPIOE->BSRR = (1U << 3);                               /* 默认熄灭（低有效） */
}

static void boot_led(int on)
{
    if (on)
    {
        GPIOE->BSRR = (1U << (3U + 16U)); /* 低电平点亮 */
    }
    else
    {
        GPIOE->BSRR = (1U << 3);
    }
}

static void boot_delay(volatile uint32_t n)
{
    while (n-- != 0U)
    {
        __NOP();
    }
}

/* 切换前清理引导阶段的中断状态，应用从自身向量表取得初始栈顶和复位入口。 */
static void boot_jump(uint32_t addr)
{
    uint32_t sp = *(volatile uint32_t *)addr;
    uint32_t pc = *(volatile uint32_t *)(addr + 4U);
    uint32_t i;

    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;

    for (i = 0U; i < 8U; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    SCB->VTOR = addr;
    IWDG->KR = 0xAAAAU; /* 若应用已开看门狗，跳转前先喂一次 */

    __set_MSP(sp);
    __enable_irq();
    ((void (*)(void))pc)();
}

int main(void)
{
    uint32_t sp;
    uint32_t pc;

    boot_led_init();
    boot_uart_init();

    boot_puts("\r\n[BOOT] IoTEdgeGateway bootloader v0.1\r\n");

    /* 先初始化 W25Q，再检查 OTA 元数据；失败时停在 Bootloader，等待复位重试 */
    boot_w25q_init();
    if (boot_ota_try_update() != 0)
    {
        boot_puts("[BOOT] ota failed, stay in bootloader\r\n");
        while (1)
        {
            boot_led(1);
            boot_delay(4000000U);
            boot_led(0);
            boot_delay(4000000U);
        }
    }

    sp = *(volatile uint32_t *)APP_ADDR;
    pc = *(volatile uint32_t *)(APP_ADDR + 4U);

    boot_puts("[BOOT] app sp=0x");
    boot_puthex(sp);
    boot_puts(" pc=0x");
    boot_puthex(pc);
    boot_puts("\r\n");

    /* 栈顶必须在主 SRAM，复位入口必须在应用区且为 Thumb 地址 */
    if ((sp < BOOT_SRAM_BASE) || (sp > BOOT_SRAM_END) ||
        ((pc & 1U) == 0U) ||
        ((pc & ~1U) < APP_ADDR) || ((pc & ~1U) >= APP_END))
    {
        boot_puts("[BOOT] invalid app, stay in bootloader\r\n");
        while (1)
        {
            boot_led(1);
            boot_delay(4000000U);
            boot_led(0);
            boot_delay(4000000U);
        }
    }

    boot_puts("[BOOT] jump to app\r\n");
    while ((USART1->SR & USART_SR_TC) == 0U)
    {
    }
    USART1->CR1 = 0U;

    boot_jump(APP_ADDR);

    while (1)
    {
    }
}
