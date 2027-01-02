/**
  ******************************************************************************
  * @file    bsp_spi1_w25q.h
  * @brief   应用升级测试使用的外部闪存接口声明
  *
  *  - 保留扇区大小、操作结果和读写擦除接口，由测试程序提供内存实现。
  *  - 测试可在指定写入阶段注入错误，检查升级状态是否被提前提交。
  ******************************************************************************
  */
#ifndef OTA_HOST_W25Q_H
#define OTA_HOST_W25Q_H

#include <stdint.h>

#define W25_OK 0u
#define W25_SECTOR_SIZE 4096u

uint8_t w25_read(uint32_t addr, uint8_t *buf, uint32_t len);
uint8_t w25_write(uint32_t addr, const uint8_t *buf, uint32_t len);
uint8_t w25_erase_sector(uint32_t addr);

#endif
