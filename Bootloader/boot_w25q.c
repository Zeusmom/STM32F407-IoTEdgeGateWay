/**
  ******************************************************************************
  * @file    boot_w25q.c
  * @brief   引导阶段通过 SPI1 寄存器访问 W25Q128
  *
  *  SPI1: PB3(SCK)/PB4(MISO)/PB5(MOSI), CS=PG8
  *  HSI 16MHz -> SPI1 /4 = 4MHz
  ******************************************************************************
  */
#include "boot_w25q.h"
#include "stm32f4xx.h"

#define W25_TOTAL_SIZE       (16u * 1024u * 1024u)
#define W25_PAGE_SIZE        256u
#define W25_SECTOR_SIZE      4096u

#define CMD_WRITE_ENABLE     0x06u
#define CMD_READ_STATUS1     0x05u
#define CMD_READ_DATA        0x03u
#define CMD_PAGE_PROGRAM     0x02u
#define CMD_SECTOR_ERASE     0x20u

#define CS_LOW()    (GPIOG->BSRR = (1u << (8u + 16u)))
#define CS_HIGH()   (GPIOG->BSRR = (1u << 8u))

static void boot_wait_short(void)
{
    volatile uint32_t i;
    for (i = 0u; i < 2000u; i++)
    {
        __NOP();
    }
}

static int spi_failed;
static uint8_t spi_xfer(uint8_t b)
{
    if (spi_failed) return 0xFFu;
    uint32_t guard = 0u;

    while ((SPI1->SR & SPI_SR_TXE) == 0u)
    {
        if (++guard > 1000000u)
        {
            spi_failed = 1;
            return 0xFFu;
        }
    }
    SPI1->DR = b;

    guard = 0u;
    while ((SPI1->SR & SPI_SR_RXNE) == 0u)
    {
        if (++guard > 1000000u)
        {
            spi_failed = 1;
            return 0xFFu;
        }
    }
    return (uint8_t)SPI1->DR;
}

static void send_addr(uint32_t addr)
{
    (void)spi_xfer((uint8_t)(addr >> 16));
    (void)spi_xfer((uint8_t)(addr >> 8));
    (void)spi_xfer((uint8_t)addr);
}

static void write_enable(void)
{
    CS_LOW();
    (void)spi_xfer(CMD_WRITE_ENABLE);
    CS_HIGH();
}

static int wait_busy(void)
{
    uint32_t guard = 0u;

    for (;;)
    {
        uint8_t sr;
        CS_LOW();
        (void)spi_xfer(CMD_READ_STATUS1);
        sr = spi_xfer(0xFFu);
        CS_HIGH();
        if (spi_failed) return -1;

        if ((sr & 0x01u) == 0u)
        {
            return 0;
        }

        IWDG->KR = 0xAAAAu;
        boot_wait_short();
        guard++;
        if (guard > 2000000u)
        {
            return -1;
        }
    }
}

void boot_w25q_init(void)
{
    /* 将 PB3、PB4、PB5 配置为 SPI1 的第五复用功能。 */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN | RCC_AHB1ENR_GPIOGEN;
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;

    GPIOB->MODER = (GPIOB->MODER & ~((3u << 6) | (3u << 8) | (3u << 10)))
                 | (2u << 6) | (2u << 8) | (2u << 10);
    GPIOB->OSPEEDR |= (3u << 6) | (3u << 8) | (3u << 10);
    GPIOB->AFR[0] = (GPIOB->AFR[0] & ~((0xFu << 12) | (0xFu << 16) | (0xFu << 20)))
                  | (5u << 12) | (5u << 16) | (5u << 20);

    /* PG8 = CS 输出，默认高 */
    GPIOG->MODER = (GPIOG->MODER & ~(3u << 16)) | (1u << 16);
    CS_HIGH();

    /* 主机、软件 NSS、/4 = 4MHz */
    SPI1->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_BR_0;
    SPI1->CR2 = 0u;
    SPI1->CR1 |= SPI_CR1_SPE;
}

int boot_w25q_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint32_t i;

    if ((buf == 0) || (len == 0u) || (addr + len > W25_TOTAL_SIZE))
    {
        return -1;
    }

    if (wait_busy()) return -1;
    CS_LOW();
    (void)spi_xfer(CMD_READ_DATA);
    send_addr(addr);
    for (i = 0u; i < len; i++)
    {
        buf[i] = spi_xfer(0xFFu);
    }
    CS_HIGH();
    return spi_failed ? -1 : 0;
}

/* 页编程不能跨越页边界，每段按本页剩余空间拆分，写入期间无需任务调度器。 */
int boot_w25q_write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    uint32_t done = 0u;

    if ((buf == 0) || (len == 0u) || (addr + len > W25_TOTAL_SIZE))
    {
        return -1;
    }

    while (done < len)
    {
        uint32_t page_left = W25_PAGE_SIZE - ((addr + done) % W25_PAGE_SIZE);
        uint32_t n = len - done;
        uint32_t i;

        if (n > page_left)
        {
            n = page_left;
        }

        write_enable();
        CS_LOW();
        (void)spi_xfer(CMD_PAGE_PROGRAM);
        send_addr(addr + done);
        for (i = 0u; i < n; i++)
        {
            (void)spi_xfer(buf[done + i]);
        }
        CS_HIGH();

        if (wait_busy() != 0)
        {
            return -1;
        }
        done += n;
    }
    return 0;
}

int boot_w25q_erase_sector(uint32_t addr)
{
    if (addr + W25_SECTOR_SIZE > W25_TOTAL_SIZE)
    {
        return -1;
    }

    write_enable();
    CS_LOW();
    (void)spi_xfer(CMD_SECTOR_ERASE);
    send_addr(addr);
    CS_HIGH();

    return wait_busy();
}
