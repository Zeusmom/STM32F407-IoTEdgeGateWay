/**
  ******************************************************************************
  * @file    ota_meta.h
  * @brief   OTA 分区与元数据定义（应用与 Bootloader 共用）
  ******************************************************************************
  */
#ifndef OTA_META_H
#define OTA_META_H

#include <stdint.h>

/* W25Q128 布局 */
#define OTA_META_A_ADDR     0x00100000u
#define OTA_META_B_ADDR     0x00101000u
#define OTA_STAGE_ADDR      0x00200000u
#define OTA_STAGE_MAX       (2u * 1024u * 1024u)

/* 应用区（内部 Flash） */
#define OTA_APP_ADDR        0x08010000u
#define OTA_APP_MAX         (960u * 1024u)

#define OTA_META_MAGIC      0x4F544131u   /* 'OTA1' */

typedef enum
{
    OTA_ST_EMPTY = 0,
    OTA_ST_READY = 1,
    OTA_ST_DONE  = 2,
    OTA_ST_ERROR = 3,
} ota_state_t;

typedef struct
{
    uint32_t magic;
    uint32_t seq;
    uint32_t state;
    uint32_t fw_size;
    uint32_t fw_crc;
    uint32_t hdr_crc;     /* 前 5 个字段的 CRC32 */
} ota_meta_t;

#endif /* OTA_META_H */
