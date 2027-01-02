/**
  ******************************************************************************
  * @file    ota_meta.h
  * @brief   应用与引导程序共用的升级分区和持久化记录格式
  *
  *  - 外部闪存分别保存两份元数据、待安装镜像和回滚备份；片内应用区从 0x08010000 开始。
  *  - 记录序号用于选择新副本，镜像校验、备份校验和记录头校验各自独立。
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
#define OTA_BACKUP_ADDR     0x00400000u
#define OTA_BACKUP_MAX      OTA_APP_MAX

#define OTA_META_MAGIC      0x4F544132u   /* 第二版标识，与旧版 24 字节记录不兼容。 */

typedef enum
{
    OTA_ST_EMPTY = 0,
    OTA_ST_READY = 1,
    OTA_ST_DONE  = 2,
    OTA_ST_ERROR = 3,
    OTA_ST_TESTING = 4,
    OTA_ST_CONFIRMED = 5,
    OTA_ST_ROLLED_BACK = 6,
} ota_state_t;

typedef struct
{
    uint32_t magic;
    uint32_t seq;
    uint32_t state;
    uint32_t fw_size;
    uint32_t fw_crc;
    uint32_t backup_size;
    uint32_t backup_crc;
    uint32_t hdr_crc;     /* 前 7 个字段的 CRC32 */
} ota_meta_t;

#endif /* OTA_META_H */
