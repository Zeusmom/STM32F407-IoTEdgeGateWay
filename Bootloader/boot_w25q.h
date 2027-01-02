/**
  ******************************************************************************
  * @file    boot_w25q.h
  * @brief   引导阶段读取和更新外部闪存的最小接口
  *
  *  - 在访问升级元数据、暂存镜像和回滚备份前先初始化 SPI1 和片选引脚。
  *  - 擦除以扇区为单位，写入接口负责拆分跨页数据。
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
