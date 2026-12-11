/**
  ******************************************************************************
  * @file    boot_w25q.h
  * @brief   Bootloader 用 W25Q128 最小驱动（SPI1 寄存器版）
  ******************************************************************************
  */
#ifndef BOOT_W25Q_H
#define BOOT_W25Q_H

#include <stdint.h>

void boot_w25q_init(void);
int  boot_w25q_read(uint32_t addr, uint8_t *buf, uint32_t len);
int  boot_w25q_write(uint32_t addr, const uint8_t *buf, uint32_t len);
int  boot_w25q_erase_sector(uint32_t addr);

#endif /* BOOT_W25Q_H */
