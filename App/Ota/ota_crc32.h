/**
  ******************************************************************************
  * @file    ota_crc32.h
  * @brief   应用与引导程序共用的 CRC32 校验接口
  *
  *  - 大镜像分块读取时传递上次的累计值，避免为整包分配内存。
  *  - 元数据等连续缓冲区可直接使用一次性计算接口。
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
