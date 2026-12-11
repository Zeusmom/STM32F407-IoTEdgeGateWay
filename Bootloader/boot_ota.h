/**
  ******************************************************************************
  * @file    boot_ota.h
  * @brief   Bootloader OTA 搬运：W25Q 暂存固件 -> 内部 Flash 应用区
  ******************************************************************************
  */
#ifndef BOOT_OTA_H
#define BOOT_OTA_H

/* 返回值：0=可以跳转应用；1=升级失败，停在 Bootloader 等待复位重试 */
int boot_ota_try_update(void);

#endif /* BOOT_OTA_H */
