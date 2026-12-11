/**
  ******************************************************************************
  * @file    ota_crc32.h
  * @brief   OTA 固件 CRC32（应用与 Bootloader 共用）
  ******************************************************************************
  */
#ifndef OTA_CRC32_H
#define OTA_CRC32_H

#include <stdint.h>

/* 增量计算：初值传 0xFFFFFFFF，最后一次调用后取反 */
uint32_t ota_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len);

/* 一次性计算：内部完成初值和最终取反 */
uint32_t ota_crc32_calc(const uint8_t *data, uint32_t len);

#endif /* OTA_CRC32_H */
