/**
  ******************************************************************************
  * @file    boot_flash.h
  * @brief   引导程序操作片内应用区的擦除、编程和读取接口
  *
  *  - 应用区占用第 4 至 11 扇区，前四个扇区保留给引导程序。
  *  - 安装和回滚共用这些操作，写入后由上层重新读取并核对整包校验值。
  ******************************************************************************
  */
#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H

#include <stdint.h>

int boot_flash_erase_app(void);
int boot_flash_write(uint32_t addr, const uint8_t *buf, uint32_t len);
int boot_flash_read(uint32_t addr, uint8_t *buf, uint32_t len);

#endif /* BOOT_FLASH_H */
