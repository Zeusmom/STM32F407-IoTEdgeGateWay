/**
  ******************************************************************************
  * @file    boot_flash.c
  * @brief   Bootloader 内部 Flash 操作：擦除应用区 S4~S11，按 32 位编程
  ******************************************************************************
  */
#include "boot_flash.h"
#include "stm32f4xx.h"

#define APP_FIRST_SECTOR    4u
#define APP_LAST_SECTOR     11u

static int flash_wait(void)
{
    uint32_t guard = 0u;

    while ((FLASH->SR & FLASH_SR_BSY) != 0u)
    {
        IWDG->KR = 0xAAAAu;
        guard++;
        if (guard > 20000000u)
        {
            return -1;
        }
    }
    return 0;
}

static void flash_clear_flags(void)
{
    FLASH->SR = FLASH_SR_EOP | FLASH_SR_OPERR | FLASH_SR_WRPERR |
                FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR;
}

static int flash_has_error(void)
{
    uint32_t sr = FLASH->SR;
    return ((sr & (FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR |
                   FLASH_SR_PGPERR | FLASH_SR_PGSERR)) != 0u) ? 1 : 0;
}

static void flash_unlock(void)
{
    if ((FLASH->CR & FLASH_CR_LOCK) != 0u)
    {
        FLASH->KEYR = 0x45670123u;
        FLASH->KEYR = 0xCDEF89ABu;
    }
}

static void flash_lock(void)
{
    FLASH->CR |= FLASH_CR_LOCK;
}

int boot_flash_erase_app(void)
{
    uint32_t snb;

    flash_unlock();
    flash_clear_flags();

    for (snb = APP_FIRST_SECTOR; snb <= APP_LAST_SECTOR; snb++)
    {
        FLASH->CR = FLASH_CR_SER |
                    ((uint32_t)snb << FLASH_CR_SNB_Pos) |
                    FLASH_CR_PSIZE_1;
        FLASH->CR |= FLASH_CR_STRT;

        if (flash_wait() != 0)
        {
            flash_lock();
            return -1;
        }
        FLASH->CR &= ~FLASH_CR_SER;

        if (flash_has_error())
        {
            flash_clear_flags();
            flash_lock();
            return -1;
        }
        IWDG->KR = 0xAAAAu;
    }

    flash_clear_flags();
    flash_lock();
    return 0;
}

int boot_flash_write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    uint32_t i;

    if ((buf == 0) || ((addr & 3u) != 0u))
    {
        return -1;
    }

    flash_unlock();
    flash_clear_flags();
    FLASH->CR = FLASH_CR_PG | FLASH_CR_PSIZE_1;

    for (i = 0u; i < len; i += 4u)
    {
        uint32_t word = 0xFFFFFFFFu;
        uint32_t j;

        for (j = 0u; j < 4u; j++)
        {
            if ((i + j) < len)
            {
                word &= ~(0xFFu << (8u * j));
                word |= ((uint32_t)buf[i + j]) << (8u * j);
            }
        }

        *(volatile uint32_t *)(addr + i) = word;
        if (flash_wait() != 0)
        {
            FLASH->CR &= ~FLASH_CR_PG;
            flash_lock();
            return -1;
        }
        if (*(volatile uint32_t *)(addr + i) != word)
        {
            FLASH->CR &= ~FLASH_CR_PG;
            flash_lock();
            return -1;
        }
        if (flash_has_error())
        {
            flash_clear_flags();
            FLASH->CR &= ~FLASH_CR_PG;
            flash_lock();
            return -1;
        }
        IWDG->KR = 0xAAAAu;
    }

    FLASH->CR &= ~FLASH_CR_PG;
    flash_lock();
    return 0;
}

int boot_flash_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    if (!buf || addr < 0x08010000u || addr >= 0x08100000u || len > 0x08100000u - addr) return -1;
    for (i = 0u; i < len; ++i) buf[i] = *(volatile uint8_t *)(addr + i);
    return 0;
}
