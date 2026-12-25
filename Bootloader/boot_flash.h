/**
  ******************************************************************************
  * @file    boot_flash.h
  * @brief   Bootloader 内部 Flash 擦除/编程（应用区 S4~S11）
  ******************************************************************************
  */
#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H

#include <stdint.h>

int boot_flash_erase_app(void);
int boot_flash_write(uint32_t addr, const uint8_t *buf, uint32_t len);
int boot_flash_read(uint32_t addr, uint8_t *buf, uint32_t len);

#endif /* BOOT_FLASH_H */
